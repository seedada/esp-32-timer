/** Arduino WebServer 一次只服务一个连接。等正文也收完再放行，避免慢分片和状态轮询抢连接。
 * path 是设备相对路径，init.signal 用于切页取消，例如 deviceRequest('/api/history/range?begin=20240101&end=20240101', { signal })。
 * OTA 分片自行确认偏移，不由这里重发；城市搜索也不占用设备连接。
 */
let tail = Promise.resolve();
export function deviceRequest(path: string, init: RequestInit = {}) {
  const request = tail.then(async () => {
    const read = !init.method && path !== '/api/network/scan';
    const { signal } = init;
    for (let attempt = 0; ; attempt++) {
      signal?.throwIfAborted();
      // 排队不消耗请求时限。自检可能要写入再读回 TF 文件，不能因未收到回执就重复执行。
      const controller = new AbortController();
      const cancel = () => controller.abort();
      signal?.addEventListener('abort', cancel);
      const timer = setTimeout(cancel, read ? 6000 : 15000);
      try {
        const res = await fetch(path, { cache: 'no-store', ...init, signal: controller.signal });
        const bytes = await res.arrayBuffer();
        if (!read || attempt || ![408, 429, 502, 503, 504].includes(res.status)) {
          return new Response(res.body === null ? null : bytes, { status: res.status, headers: res.headers });
        }
      } catch {
        signal?.throwIfAborted();
        if (!read || attempt || controller.signal.aborted) {
          throw new TypeError(read ? '设备暂未响应' : '未收到设备确认，请核对当前状态');
        }
      } finally {
        clearTimeout(timer);
        signal?.removeEventListener('abort', cancel);
      }
      await new Promise(resolve => setTimeout(resolve, 350));
    }
  });
  tail = request.then(() => {}, () => {});
  return request;
}
