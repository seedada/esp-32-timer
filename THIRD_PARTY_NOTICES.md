# 第三方版权与许可声明

**本固件使用 Arduino-ESP32。该库及本项目对它的使用受 GNU LGPL 2.1 或后续版本约束。** 参见 [LGPL 2.1 全文](licenses/Arduino-ESP32.txt)、[相关文件版权声明](licenses/Arduino-headers.txt)及[分发与重新链接说明](ARDUINO_LGPL.md)。本文不能代替源码或重新链接材料。2026-12-29 在构建副本中修改了 WebServer `Parsing.cpp` 的 HTTP 与分片接收时限及中止处理，修改版继续使用 LGPL-2.1-or-later，详见上述分发说明。

本次核对对象：ESP32 天气时钟 V2 2.0.0-rc.1 本地构建，`firmware.bin` SHA-256 `bf61303b35f47a173633b5cf16d1fa0dc57e4682b8057ff06f50bdf0bb57bfa6`。已与构建报告及链接映射核对；该摘要仅标识本次镜像，不代表二进制分发许可已全部核清。

仅项目有权授权的原创部分适用 [MIT](LICENSE)，Copyright (c) 2026 吃鸡小分队。各项权利仍属于原作者。请保持本文件与所链接的许可、版权、免责和例外条款一起分发。单独发一个 BIN 不包含这些材料。

## 源码包已经附带的第三方资源

| 资源 | 作者、来源及修改 | 分发要求 |
| --- | --- | --- |
| Barlow Medium 76/38px | The Barlow Project Authors，2017；[来源](https://github.com/google/fonts/tree/main/ofl/barlow)，裁剪转换为 ClockDigits76/38 | [OFL 1.1](firmware/generated_fonts/Barlow-OFL.txt) |
| Noto Sans SC Regular 18px | [Google Fonts](https://github.com/google/fonts/tree/main/ofl/notosanssc)，字重 400，裁剪转换为 ClockUI18 | [原始版权及 OFL 1.1](firmware/generated_fonts/NotoSansSC-OFL.txt) |
| ILI9486 初始化 | Copyright (c) 2020 lovyan03；[Panel_ILI9486 6b09d5c3](https://github.com/lovyan03/LovyanGFX/blob/6b09d5c3bec906ad1b4b736ef5bb0060f097cdf9/src/lgfx/v1/panel/Panel_ILI948x.hpp)，适配 TFT_eSPI 命令格式，增设并口 RGB565；当前横屏初始化将 B6 第二参数由 `0x22` 调整为 `0x02` | [FreeBSD 及上游声明](firmware/licenses/LovyanGFX.txt)；保留署名、条件和免责条款 |
| 天气源信任根 | Mozilla 根库经 certifi 2026.11.20，提取 5 张 PEM 并转换为 C++ 头；不是对单张证书另行主张版权 | [certifi 声明](licenses/certifi.txt)、[MPL 2.0](licenses/MPL-2.0.txt)；按覆盖文件提供[生成头](firmware/include/net/weather_root_cas_generated.h)及[转换脚本](firmware/tools/generate_root_cas.py) |

地名用字清单 `firmware/generated_fonts/place_chars.txt` 取自 [province-city-china 9.0.0](https://www.npmjs.com/package/province-city-china/v/9.0.0) 的省、市、区县及港澳表与 [@vant/area-data 2.2.0](https://www.npmjs.com/package/@vant/area-data/v/2.2.0) 的三级区划名称（含台湾），只保留去重排序后的字符，不嵌入区划表或包代码。新增位图仍取自上表的 Noto Sans SC。

两套衍生字库继续按 OFL 分发，不单卖字体，不使用受保留的主字体名。源码和固件都应随附两份 OFL。对证书集合及其覆盖部分保留 MPL 通知，告知接收者可在同版本源码包上述路径取得可修改形式，按 MPL 2.0 提供，不把 MPL 扩展至无关文件。[requirements.txt](requirements.txt) 已锁定 `certifi==2026.11.20`。升级时须重新生成证书头，复核所选根证书、来源版本及许可声明。

## 固件和内嵌网页

按 [PlatformIO 配置](firmware/platformio.ini)、实际 `.d`、[链接映射摘录](licenses/linked-archives.txt)及网页生产包核对。摘录只列链接映射 Memory Map 中匹配非零段的 76 个归档名；可能含调试段，不能推断每个功能均启用，也不包含纯头文件库。实际分发以对应版本产物为准。

| 依赖 | 版权及适用许可 |
| --- | --- |
| Arduino-ESP32 2.0.17，PlatformIO 3.20017.241212+sha.dcc1105b | Arduino Team、Espressif Systems、Ivan Grokhotkov 等；[LGPL-2.1-or-later](licenses/Arduino-ESP32.txt)，另保留 [MIT、Apache 等文件头](licenses/Arduino-headers.txt)和 [libb64 声明](licenses/libb64.txt) |
| ArduinoJson 6.21.5，头文件 | Benoit Blanchon，2014–2023；[MIT](licenses/ArduinoJson.txt) |
| TFT_eSPI 2.5.43 | Bodmer、Adafruit Industries、Limor Fried 等；[MIT、BSD、FreeBSD 及原始署名](licenses/TFT_eSPI.txt)。仅替换 ILI9486 初始化，来源见上表 |
| TJpg_Decoder 1.1.0 | Bodmer、ChaN，2019；[FreeBSD 和 Tiny JPEG Decompressor 独立条款](licenses/TJpg_Decoder.txt) |
| Adafruit BME280 2.2.4、AHTX0 2.0.5 | Limor Fried、Kevin Townsend 等；[BME280 BSD](licenses/Adafruit-BME280-Library.txt)、[AHTX0 BSD](licenses/Adafruit-AHTX0.txt)，不得用作者名义背书 |
| Adafruit BMP280 2.6.8 | K.Townsend / Adafruit Industries；包内无独立 LICENSE，按 [头文件与实现的两份声明](licenses/Adafruit-BMP280.txt)完整保留 BSD 署名，不推定具体 BSD 变体 |
| Adafruit BusIO 1.17.4、Unified Sensor 1.1.15 | Adafruit Industries，2017，[MIT](licenses/Adafruit-BusIO.txt)；Copyright (C) 2008 The Android Open Source Project，K. Townsend 修改，[Apache 2.0](licenses/Adafruit-Unified-Sensor.txt)。传感器驱动 `.d` 指向 1.1.15，不以缓存中另一个 1.2.0 替代 |
| Vue 3.5.47 | (c) 2018-present Yuxi (Evan) You and Vue contributors；生产 JS 标注 @vue/shared、reactivity、runtime-core、runtime-dom；[MIT](licenses/Vue.txt) |
| Vite 6.4.6 | VoidZero Inc. and Vite contributors；保留 [Vite 核心 MIT](licenses/Vite.txt)，覆盖可能随包注入的 modulepreload 辅助代码，不表示分发整个 Vite 工具链 |

## SDK 和工具链运行库

[ESP-IDF v4.4.7](https://github.com/espressif/esp-idf/tree/v4.4.7/components) 为核对基线。Espressif Systems (Shanghai) PTE LTD 及贡献者；[Apache 2.0](licenses/ESP-IDF.txt)。诊断组件头标注 Copyright 2021 Espressif Systems (Shanghai) PTE LTD，Apache 2.0。库内出现 `v4.4.7-dirty`，不能把整个预编译 SDK 等同于未经修改的标签。下面列出对应基线的主要组件及保守附带的声明，不等同于完整二进制溯源证明。

- ESP32 预编译无线库：按 IDF 子模块版本比对本地归档。[Wi-Fi f2aae4d4](https://github.com/espressif/esp32-wifi-lib/tree/f2aae4d44ec7908013066e69d29b9948846c335c/esp32) 的 8 个同名 `.a` Git 对象摘要一致；[PHY dcfdccf6](https://github.com/espressif/esp-phy-lib/tree/dcfdccf6cc2fc02d0886624b7998c890d1a19b28/esp32) 的 libphy、librtc 和 [BT e43c9b12](https://github.com/espressif/esp32-bt-lib/tree/e43c9b121f7fac89b73c56077ede5901f64643cd/esp32) 的 libbtdm_app 字节一致。分别附 [Wi-Fi](licenses/wifi.txt)、[PHY](licenses/phy.txt)、[BT](licenses/bt.txt) 仓库 Apache 2.0 文本；不意味着已取得这些库的可修改源码。
- FreeRTOS Kernel V10.4.3，Copyright (C) 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved. [MIT](licenses/FreeRTOS.txt)。[lwIP a45be9e4](licenses/lwip.txt) 为 Swedish Institute of Computer Science 等的 BSD 声明；[WPA 说明](licenses/wpa_supplicant.txt)及 [BSD 条款](licenses/wpa-terms.txt)来自 Jouni Malinen 等。
- [Mbed TLS 2b8e772f](licenses/mbedtls.txt) 许可提供 Apache-2.0 或 GPL-2.0-or-later 选项，本项目对双许可部分选择 Apache-2.0；[cJSON 87d8f096](licenses/cJSON.txt) MIT；[protobuf-c abc67a11](licenses/protobuf-c.txt) BSD。
- [FatFs R0.13c](licenses/FatFs.txt) ChaN 自有条款；[SPIFFS 0dbb3f71](licenses/spiffs.txt) MIT。另附 [esp_littlefs](licenses/esp_littlefs.txt)（[Brian Pugh，MIT](https://github.com/joltwallet/esp_littlefs/blob/master/LICENSE)）和 [littlefs](licenses/littlefs.txt)（[v2.9.0 参考声明](https://github.com/littlefs-project/littlefs/blob/v2.9.0/LICENSE.md)，BSD）；后两者为参考文本，尚未从 `libesp_littlefs.a` 确定实际提交。
- Xtensa GCC 8.4.0+2021r2-patch5：保留 [GPL 3](licenses/GPL-3.0.txt) 与 [GCC 运行库例外 3.1](licenses/GCC-Runtime-Exception.txt)，例外仅适用于符合条件的运行库文件与编译过程，不把整个应用改授 GPL。另附 [工具链 Newlib](licenses/Newlib.txt) 与 [IDF Newlib](licenses/IDF-newlib.txt) 分文件版权及条款。

## 本地开发工具及审查边界

`pnpm --dir web licenses list --json` 本次统计 50 条：MIT 45、ISC 2、BSD-2-Clause 1、BSD-3-Clause 1、Apache-2.0 1。它不是生产包清单。TypeScript 5.9.3 (Apache-2.0)、vue-tsc 2.2.12 与 @vitejs/plugin-vue 5.2.4 (MIT)、PlatformIO 6.1.18 (Apache-2.0)、esptool 4.8.1 (GPL-2.0-or-later) 仅在开发机使用；本包不附这些工具或依赖目录。Adafruit GFX、SH110X 仅凭缓存存在不能认定已链接；TFT_eSPI 自带的 GFX 声明仍保留。若分发环境、工具或额外镜像，另查其许可。

**公开固件前仍须完成**：确认实际 SDK 构建修订、LittleFS 及其他预编译对象的逐文件许可与 NOTICE，检查所用镜像、附加资源、SDK 链接输入的再分发条件；补齐 [LGPL 交付材料](ARDUINO_LGPL.md)并做替换库重链接演练。`bootloader.bin`、`boot_app0.bin` 等不在本次应用镜像核查结论内。未对无署名的项目代码作独立权属鉴定。旧归档不能继承本版核查结论。
