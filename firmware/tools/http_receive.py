"""构建时替换锁定版本的 WebServer 解析单元，避免改动共享 Arduino 包。用法见 platformio.ini。"""
from hashlib import sha256
from pathlib import Path
import re

Import('env')

# Arduino WebServer 只有一个活动连接；从请求行到表单尾共用同一时限。
# 这里不使用 Stream::readStringUntil，逐字节重新开始的超时无法限制慢速滴流。
SUPPORT = r'''
// Modified 2026-12-29 by ESP32 Weather Clock V2 contributors (LGPL-2.1-or-later):
// bound HTTP line and multipart reads; reject incomplete uploads before dispatch.
#include "http_receive.h"
extern "C" void clockBoundedParser() {}
namespace {
struct ReceiveClock {
  uint32_t now() const { return millis(); }
  void pause() const { delay(2); }
} receiveClock;
clock_http::Deadline receiveDeadline(0);

// 例如 readUntil(client, '\r', line) 只在确实读到分隔符时成功，避免把截断的尾行当作结束。
bool readUntil(WiFiClient& client, char delimiter, String& line) {
  line = "";
  for (;;) {
    int ch = clock_http::readByte(client, receiveDeadline, receiveClock);
    if (ch < 0) return false;
    if (ch == delimiter) return true;
    if (line.length() >= 4096 || !line.concat(static_cast<char>(ch))) return false;
  }
}
bool skipUntil(WiFiClient& client, char delimiter) {
  String ignored;
  return readUntil(client, delimiter, ignored);
}
}
'''


def bounded_parser(source):
    """source 是 LF 规范化的 Parsing.cpp；版本变化时必须重新核对所有等待和 abort 分支。"""
    if sha256(source.encode()).hexdigest() != '122de5397729899ac8600d545f7ed4b8a02298351a4f1b0fa5c7fa73f87a14d0':
        raise RuntimeError('Arduino Parsing.cpp 已变化，须复核接收超时适配')
    entry = 'bool WebServer::_parseRequest(WiFiClient& client) {'
    source = source.replace(entry, SUPPORT + entry + '\n  receiveDeadline = clock_http::Deadline(millis());')
    start = source.index('int WebServer::_uploadReadByte(')
    end = source.index('bool WebServer::_parseForm(', start)
    source = source[:start] + '''int WebServer::_uploadReadByte(WiFiClient& client) {
  return clock_http::readByte(client, receiveDeadline, receiveClock);
}

''' + source[end:]
    source = source.replace('  (void) len;', '''  if (!boundary.length() || boundary.length() > 128 || len > 20 * 1024) return false;''')
    source = source.replace('argValue += line;', 'if (argValue.length() + line.length() > 4096) return false;\n              argValue += line;')
    source = source.replace('    if (!isForm && _currentHandler', '''    if (!isForm && _currentUri == "/api/ota/chunk") return false;
    if (!isForm && _currentHandler''')

    # 只在请求头和 multipart 类型已解析后放宽正文等待，普通表单不受影响。
    form = 'if (!_parseForm(client, boundaryStr, _clientContentLength)) {'
    if source.count(form) != 1:
        raise RuntimeError('未找到唯一的 multipart 入口')
    source = source.replace(form, 'if (_currentUri == "/api/ota/chunk") receiveDeadline.otaBody(_clientContentLength);\n      ' + form)

    def line_read(match):
        # 文件对象建立之前不能调用 SDK 的 _parseFormUploadAborted，它直接解引用 _currentUpload。
        declaration, name, delimiter = match.groups()
        call = f'readUntil(client, {delimiter}, {name})' if name else f'skipUntil(client, {delimiter})'
        prefix = 'String req;\n  ' if declaration else ''
        failure = '_currentUpload ? _parseFormUploadAborted() : false' if match.start() > source.index('bool WebServer::_parseForm(') else 'false'
        return f'{prefix}if (!{call}) return {failure};'

    source = re.sub(r"(?:(String )?(req|line) = )?client\.readStringUntil\(('\\[rn]')\);", line_read, source)
    if 'client.readStringUntil' in source or 'while(!client.available() && client.connected())' in source:
        raise RuntimeError('仍存在无期限接收路径')
    return source


def replace_parser(build, node):
    """仅替换 SDK 的 Parsing.cpp 节点；生成文件和对象均在本次环境的构建目录。"""
    path = Path(node.srcnode().get_abspath())
    if path.parts[-4:] != ('libraries', 'WebServer', 'src', 'Parsing.cpp'):
        return node
    target = Path(build.subst('$BUILD_DIR')) / 'ClockParsing.cpp'
    target.parent.mkdir(parents=True, exist_ok=True)
    data = bounded_parser(path.read_text(encoding='utf-8')).encode()
    if not target.exists() or target.read_bytes() != data:
        target.write_bytes(data)
    build.AppendUnique(CPPPATH=[str(path.parent), build.subst('$PROJECT_INCLUDE_DIR')])
    return build.File(str(target))


env.AddBuildMiddleware(replace_parser, '*Parsing.cpp')
