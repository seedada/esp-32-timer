#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * 功能：描述一个以 Gzip 形式内嵌在固件 .rodata 中的网页静态资源。
 * 参数：route 访问路径（如 "/"、"/assets/app.js"）、mimeType 响应类型、etag 缓存标识。
 * 用法：const WebAssetEntry* entry = findWebAsset("/assets/app.js");
 */
struct WebAssetEntry {
  const char* route;
  const char* mimeType;
  const char* etag;
  const uint8_t* gzipData;
  size_t gzipLength;
};

/**
 * 功能：按请求路径查找内嵌网页资源。
 * 参数：route HTTP 请求路径。
 * 用法：const WebAssetEntry* asset = findWebAsset(server.uri().c_str());
 */
const WebAssetEntry* findWebAsset(const char* route);

/**
 * 功能：返回固件内嵌的网页资源总数与 Gzip 总字节数。
 * 参数：无。
 * 用法：size_t count = webAssetCount();
 */
size_t webAssetCount();
size_t webAssetTotalGzipBytes();
