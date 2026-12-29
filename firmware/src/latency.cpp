#ifdef CLOCK_LATENCY
#include "latency.h"
#include "web_server.h"

namespace latency {
namespace {
Stats stats{};
portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
uint64_t pollUs;
const char* request;
const char* const names[] = {"主循环", "服务间隔", "HTTP 请求", "TF 读", "TF 写", "TF 等锁", "全屏绘制", "局部绘制", "首字节等待", "连接占用"};

// WebServer 在解析请求行后按注册顺序匹配，结束时会清空 URI。这里只标记类别，
// 不接管请求；例如 /api/history/chunk 的查询参数和文件名都不会进入事件记录。
class Observer : public RequestHandler {
  bool canHandle(HTTPMethod, String uri) override {
    if (uri == "/diag") request = "诊断";
    else if (uri.startsWith("/api/history/")) request = "历史";
    else if (uri.startsWith("/api/network/")) request = "网络";
    else if (uri.startsWith("/api/ota/")) request = "升级";
    else if (uri.startsWith("/api/ui/")) request = "显示";
    else if (uri.startsWith("/api/weather/")) request = "天气";
    else if (uri.startsWith("/api/system/")) request = "系统";
    else if (uri.startsWith("/api/")) request = "其他接口";
    else request = "网页";
    return false;
  }
};

// 诊断页由设备按需生成；小块发送，避免在堆中拼接整页或在临界区等待网络。
const char head[] = R"HTML(<!doctype html><html lang=zh-CN><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><link rel=icon href=data:,><title>响应诊断</title><style>
body{max-width:720px;margin:5vh auto;padding:0 3%;background:#eff4f8;color:#173047;font:15px system-ui}a{float:right;background:#095c74;color:white;text-decoration:none;padding:10px 16px;border-radius:9px}h1{font-size:26px}h2{font-size:18px;margin-top:30px}table{width:100%;background:white;border-radius:14px;border-spacing:0;padding:10px;text-align:right;font-variant-numeric:tabular-nums}td,th{padding:8px 1%}th,p{color:#506579;font-weight:400}tr>:first-child{text-align:left}tr:nth-child(even){background:#f4f8fb}b{color:#b53c11}p{line-height:1.7}@media(max-width:540px){body{font-size:13px}table{padding:5px}td,th{padding:8px 2px;overflow-wrap:anywhere}}
</style><a href=/diag>刷新数据</a><h1>响应诊断</h1>)HTML";

void page(WebServer& server) {
  static Stats snapshot;
  portENTER_CRITICAL(&guard);
  snapshot = stats;
  portEXIT_CRITICAL(&guard);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html; charset=utf-8", "");
  server.sendContent_P(head);
  char line[256];
  snprintf(line, sizeof(line), "<p>已运行 %llu 秒 · 重启清零 · 单位 ms</p><table><tr><th>项目<th>次数<th>最近<th>平均<th>最大", esp_timer_get_time() / 1000000ULL);
  server.sendContent(line);
  for (unsigned i = 0; i < Count; ++i) {
    const auto& row = snapshot.rows[i];
    if (!row.count) snprintf(line, sizeof(line), "<tr><td>%s<td>0<td>—<td>—<td>—", names[i]);
    else snprintf(line, sizeof(line), "<tr><td>%s<td>%llu<td>%.2f<td>%.2f<td>%s%.2f%s", names[i], row.count,
                  row.last / 1000., row.average() / 1000., row.peak >= thresholdUs ? "<b>" : "",
                  row.peak / 1000., row.peak >= thresholdUs ? "</b>" : "");
    server.sendContent(line);
  }
  snprintf(line, sizeof(line), "</table><p>首字节超时 %llu 次 · 首字节前断开 %llu 次<br>连接占用从接入算到释放，包括首字节等待和请求处理。</p>", snapshot.timeouts, snapshot.disconnects);
  server.sendContent(line);
  server.sendContent("<h2>近期慢事件 · ≥ 100 ms</h2>");
  if (!snapshot.used) server.sendContent("<p>尚无慢事件</p>");
  else {
    server.sendContent("<table><tr><th>结束于开机后<th>项目<th>耗时 (ms)");
    for (unsigned i = 0; i < snapshot.used; ++i) {
      const auto& e = snapshot.recent(i);
      snprintf(line, sizeof(line), "<tr><td>%.3f 秒<td>%s %s<td><b>%.2f</b>", e.at / 1000., names[e.kind], e.category, e.duration / 1000.);
      server.sendContent(line);
    }
    server.sendContent("</table>");
  }
  server.sendContent("<p>服务间隔是两次 HTTP 轮询开始的时间差。请求含解析与发送，不代表浏览器往返。TF 按磁盘批次计时。各项可能重叠，请对照结束时间，不要相加。</p></html>");
  server.sendContent("");
}
}

void attach(WebServer& server) {
  server.addHandler(new Observer());
  server.on("/diag", HTTP_GET, [&server]() { page(server); });
}

void record(Kind kind, uint64_t start, const char* category) {
  const uint64_t now = esp_timer_get_time();
  portENTER_CRITICAL(&guard);
  stats.add(kind, now - start, now / 1000, category);
  portEXIT_CRITICAL(&guard);
}

// 例如一次空轮询只更新服务间隔；解析请求行后才把本次 handleClient 计入 HTTP。
void pollStart() {
  if (pollUs) record(Gap, pollUs);
  pollUs = esp_timer_get_time();
  request = nullptr;
}
void pollEnd() {
  if (request) record(Http, pollUs, request);
}
}

// tick() 每次只探测一次未就绪的连接。若直接在基类返回后计时，同轮完成的请求已被释放。
void DiagnosticServer::handleClient() {
  if (_currentStatus == HC_NONE) {
    _currentClient = _server.available();
    if (!_currentClient) return;
    _currentStatus = HC_WAIT_READ;
    _statusChange = millis();
    span_.accept(esp_timer_get_time());
  }
  const bool connected = _currentClient.connected();
  if (connected && _currentClient.available()) {
    const uint64_t now = esp_timer_get_time();
    span_.firstByte(now);
    portENTER_CRITICAL(&latency::guard);
    latency::stats.add(latency::Wait, span_.wait(now), now / 1000);
    portEXIT_CRITICAL(&latency::guard);
    WebServer::handleClient();
  } else {
    if (connected && millis() - _statusChange <= HTTP_MAX_DATA_WAIT) {
      yield();
      return;
    }
    _currentClient = WiFiClient();
    _currentStatus = HC_NONE;
  }
  const uint64_t end = esp_timer_get_time();
  const char* reason = span_.seen ? (latency::request ? latency::request : "解析") : (connected ? "超时" : "断开");
  portENTER_CRITICAL(&latency::guard);
  if (!span_.seen) {
    if (connected) ++latency::stats.timeouts;
    else ++latency::stats.disconnects;
    latency::stats.add(latency::Wait, span_.wait(end), end / 1000, reason);
  }
  latency::stats.add(latency::Occupied, span_.occupied(end), end / 1000, reason);
  portEXIT_CRITICAL(&latency::guard);
}
#endif
