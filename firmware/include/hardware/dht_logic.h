#pragma once
#include <stdint.h>

namespace dht {
// 温湿度以十分之一为单位，type=0 表示本帧不能发布，避免把断线当作 0%RH。
struct Frame { int type, temp, rh; };
enum class Source { Bme, Dht, Aht, Bmp };

// 参数依次为各路有效性。例如 source(false,false,true) 在 DHT 故障时改用 AHT，气压另取。
constexpr Source source(bool bme, bool dhtOk, bool aht) {
  return bme ? Source::Bme : dhtOk ? Source::Dht : aht ? Source::Aht : Source::Bmp;
}

// type 为上一次通过校验的型号，retryLong 为短脉冲未获响应。首次 startMs(0,false) 先试 DHT22。
constexpr int startMs(int type, bool retryLong) { return type == 11 || retryLong ? 18 : 2; }

// b 为高位在前的五字节响应。例如 decode(b).temp == -55 代表 -5.5°C。
// DHT11 使用整数与小数字节；DHT22 湿度高字节最大为 3，负温由独立符号位表示。
constexpr bool checksum(const uint8_t* b) {
  return uint8_t(b[0] + b[1] + b[2] + b[3]) == b[4];
}
constexpr Frame decode(const uint8_t* b) {
  return !checksum(b) || !(b[0] | b[1] | b[2] | b[3]) ? Frame{} :
    b[0] > 3 ? (b[0] <= 100 && b[1] <= 9 && b[0]*10+b[1] <= 1000 && b[2] <= 50 && b[3] <= 9
      ? Frame{11, b[2]*10+b[3], b[0]*10+b[1]} : Frame{}) :
    (b[0]*256+b[1] <= 1000 && (b[2]&127)*256+b[3] <= (b[2]&128 ? 400 : 800)
      ? Frame{22, ((b[2]&127)*256+b[3]) * (b[2]&128 ? -1 : 1), b[0]*256+b[1]} : Frame{});
}
}  // namespace dht
