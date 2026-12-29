# ESP32 天气时钟 V2

一台带本地管理网页的桌面天气时钟。ESP32 驱动 480 × 320 横屏，显示时间、天气预报和室内环境数据。手机与时钟连到同一网络后，就能在浏览器里调外观、看历史曲线、设置闹钟和升级固件。网页随固件一起发布，不需要另部署后台；在线天气和网络校时仍需联网。

**没有硬件也能开发。** 只想改网页，从下面的模拟预览开始。想编译固件，直接跳到「完整构建与测试」。这两条路径都不会烧录设备。

## 支持的设备

**本项目目前仅支持下图所示的 ESP32 天气时钟。其他型号和主板版本均未测试，不保证兼容。**

请先对照背面照片左上角的主板丝印 `ESPWC35_14_8B`。固件按经典 ESP32、16 MiB Flash 和 480 × 320 的 ILI9486 兼容 8 位并口屏配置。即使外观相同，也请在烧录前核对[引脚定义](firmware/include/hardware/board_pins.h)和[分区布局](firmware/partitions_16mb.csv)。

| 正面：天气时钟运行界面 | 背面：主板丝印与接口 |
| --- | --- |
| ![天气时钟正面，显示时间、天气预报和室内读数](docs/images/clock-front.jpg) | ![天气时钟背面，左上角可见主板丝印](docs/images/clock-back.jpg) |

## 管理后台

手机或电脑与时钟连到同一局域网后，在浏览器中打开时钟屏幕上显示的 IP 地址，即可进入管理后台。下图已遮盖设备地址和城市名称。

### 总览

查看 CPU 负载估算、堆内存占用和 Wi-Fi 信号，也能看到室内温湿度、气压和天气同步状态。右侧预览时钟屏幕，左下方可快速切换自动定时、固定浅色或固定深色。

![管理后台总览：设备运行状态、室内环境、快捷外观和时钟屏幕预览](docs/images/admin-overview.jpg)

### 外观设置

可以分别设置白天和夜间的切换时间与背光亮度，也可以选择 12 或 24 小时制、是否显示秒数。先在右侧查看效果，或点击「真机试看浅色」「真机试看深色」在时钟上对比，再保存设置。

![管理后台外观设置：深浅色定时切换、分时背光亮度、时间显示选项和实时预览](docs/images/admin-appearance.jpg)

### 历史数据

按日期查看室内外温湿度和室内气压的变化趋势，在下方核对每次采样的读数。点击「导出 CSV」可下载所选时段的明细。格式未识别的旧文件不参与统计，可单独下载原文件。

![管理后台历史数据：实时环境、日期筛选、温湿度和气压趋势及采样明细](docs/images/admin-history.jpg)

## 环境准备

以下命令从包含 `firmware/`、`web/` 和 `scripts/` 的项目根目录运行，示例使用 PowerShell。保留完整目录结构，Vite 也要读取固件版本。

| 目标 | 需要准备 | 本项目使用的版本 |
| --- | --- | --- |
| 仅开发网页 | Node.js、pnpm | Node.js 22.23.4、pnpm 12.18.0 |
| 构建固件、运行全部测试 | 再安装带 `venv` 和 `pip` 的 Python | Python 3.12.10，Windows 10 |
| 实机操作 | 另需匹配的硬件、数据线和相应的串口驱动 | 未完成真机烧录验收 |

这些是验证环境，不是最低版本承诺。Linux 和 macOS 尚未实测。首次构建需联网下载依赖和工具链，并预留足够的磁盘空间。天气根证书从 [requirements.txt](requirements.txt) 锁定的 `certifi==2026.11.20` 提取；升级证书库时须重新构建并核对第三方声明。无需全局安装 PlatformIO 或 Arduino IDE。

## 无硬件预览

```powershell
pnpm --dir web install --frozen-lockfile
pnpm --dir web dev
```

打开终端给出的本机地址，默认是 `http://127.0.0.1:5173/`。未配置代理时使用模拟数据，可预览深浅主题、天气和屏幕布局。按 Ctrl+C 停止开发服务器，或另开终端继续。只检查前端类型和生产包时运行：

```powershell
pnpm --dir web typecheck
pnpm --dir web build
```

需要联调时，参照 [web/.env.example](web/.env.example) 创建 `web/.env.local`，将 `VITE_DEVICE_HOST` 设为自己设备的 HTTP 地址后重启开发服务器。**这会把 `/api` 的读写请求都转发到设备**，失败不会自动变成模拟成功。只看演示可在地址末尾加 `?preview=1` 或 `?mock=1`。不要把密码或 API Key 填进代理地址。

预览中的 `Demo-*` 网络、`192.0.2.100` 和 `WeatherClock-000000` 均为演示数据，不是设备连接参数。配网热点的默认访问地址仍为 `192.168.4.1`。

在天气设置中选择「腾讯天气」，填写省、市（必填）和区县（选填），例如 `四川`、`成都`、`成华区`。每项最多 63 个 UTF-8 字节，清空区县后保存即可查询市级天气。设备直接请求实况与日预报，按北京时间显示今天、明天、后天，无需填写链接或密钥。若提示检查地区，请核对地名后刷新。

原来使用墨迹天气的设备升级后需先填写腾讯天气省市，不会自动猜测所在地。首次成功保存任意天气源配置后会清理旧地址；回滚到旧版时需要重新填写原地址。

## 完整构建与测试

按顺序运行，每一步成功再继续。第一次构建会先准备 `.venv/`，安装 [Python 依赖](requirements.txt)，生成主题、字库索引及天气根证书，构建网页，再用 PlatformIO 编译固件。已有前端依赖时不会重新安装；锁文件变化后应先重新执行上面的安装命令。

```powershell
python -X utf8 scripts/build.py
python -X utf8 scripts/test.py
python -X utf8 scripts/flash.py --dry-run
```

排查响应超时时，将第一条换成 `python -X utf8 scripts/build.py --diagnostic`，其余两步不变。两种构建都会更新 `dist/firmware.bin`。诊断版在管理地址后加 `/diag` 可查看只读快照，手动刷新，重启清零。保留最近 16 条不低于 100 ms 的事件，仅记录固定类别。先复现，再对照服务间隔和相近结束时间的读写、等锁、绘制及请求；查看诊断页本身也计入下一次快照。无需诊断时用普通命令重新构建。

首字节等待从接入算到首次读到数据或连接被释放；连接占用还包含解析与发送。对照首字节超时和提前断开次数，区分等待客户端与处理请求。两种固件都通过 `firmware/tools/http_receive.py` 在构建目录适配 Arduino WebServer：请求行、头和 multipart 分片从开始解析起共用 10 秒上限，连续 1.5 秒无数据则退出。本片不完整时不推进写入位置，仍按原流程查询续传。

| 步骤 | 成功标志 | 检查范围 |
| --- | --- | --- |
| 构建 | PlatformIO 显示 `SUCCESS`，最后还有 `PASS:` | 16 MiB DIO 引导头、分区、应用镜像、屏幕补丁、引脚、字库及网页资源 |
| 测试 | 当前为 `15 项测试通过` | 后台总览、闹钟管理与状态同步、蜂鸣器、烧录保护、历史数据、室内传感器、多 Wi-Fi、天气配置与刷新、OTA、界面布局和显示逻辑、屏幕命令表及许可；烧录使用内存模拟器 |
| 预检 | `四镜像预检通过，未访问串口` | 校验本地四个镜像及报告；不能判断实际硬件是否匹配 |

测试依赖构建生成的 `dist/` 和 Xtensa 编译器。工具链默认放在 `.pio-core/`；若设置了 `PLATFORMIO_CORE_DIR`，构建和测试要使用同一目录。只构建 `web/dist/` 不会更新设备固件。

### 如何选择产物

根目录 `dist/build_report.json` 记录镜像摘要及资源占用。以下地址只适用于[当前分区方案](firmware/partitions_16mb.csv)，由脚本管理，不需要手填。

| `dist/` 文件 | 首次串口写入地址 | 用途 |
| --- | --- | --- |
| `bootloader.bin` | `0x1000` | 引导程序 |
| `partitions.bin` | `0x8000` | 分区表 |
| `boot_app0.bin` | `0xE000` | 初始化 OTA 槽位选择信息 |
| `firmware.bin` | `0x10000` | 应用、网页和字库；也是唯一的网页 OTA 上传文件 |

## 安全烧录与升级

首次从旧版升级仍由旧网页整包发送，建议使用稳定网络。装入本版后重新打开管理页，后续升级按 16 KiB 分片发送，进度以设备确认的字节为准。断线会先查询断点，每片最多自动重试 5 次；如果仍未恢复，保持时钟供电，重新选择同一个文件并点「上传并升级」。设备按文件大小和 MD5 匹配，不会把不同固件拼接起来。

断点只保留在当前开机期间，设备空闲 3 分钟后释放会话，超时、断电或重启后需要从头开始。会话期间天气、历史采样和闹钟任务暂停。只有完整镜像校验通过后才切换启动槽；中途退出不会切换，但备用槽的旧镜像可能已被覆盖。如果最后校验时连接中断，请先检查运行分区和试运行状态，不要直接重复上传。

**先区分升级和首次安装。** 已运行兼容双槽固件的设备，优先从管理页「设备 → 固件升级与回滚」上传可信的 `firmware.bin`。保持供电，不刷新页面；重启后检查版本、屏幕和网络，按页面提示确认试运行。网页 OTA 不迁移分区表，不要上传其他三个文件。

### 首次串口安装：仅供核对流程，不属于构建或测试

1. **确认硬件。** 目标是经典 ESP32、16 MiB Flash、ILI9486 兼容 8 位并口屏，不是任意 ESP32 开发板。对照 [GPIO 定义](firmware/include/hardware/board_pins.h) 和原机分区，确认现有数据可迁移。芯片容量相同不代表接线相同。分区不明、没有恢复方案或来源不可信时停止。
2. **先完成上面的离线预检。** 构建报告用于检查一致性，不能证明固件发布者身份。准备好目标设备的本地串口和基础 MAC（六组十六进制数，以冒号分隔），不能用热点名称后缀代替 MAC。
3. **仅在明确决定写入时操作。** 使用项目 `.venv` 的 Python 运行 [scripts/flash.py](scripts/flash.py)，同时提供 `--write`、`--port` 和 `--expected-mac`。脚本无默认串口，省略写入开关时不会写入。默认 `--reset-mode no-reset`，须先按对应硬件说明进入下载模式。仅当板子支持自动复位时才考虑 `default-reset`。此处不提供可误粘贴执行的实写命令。
4. **不要中断备份或写入。** 脚本核对芯片、MAC、安全状态及容量，拒绝安全启动或 Flash 加密设备。写入前将完整 16 MiB 内容保存到 `backups/preflash-*/flash_16MB.bin` 并与设备核对。四段写入避开 NVS `[0x9000, 0xE000)`，但会替换引导程序、分区表、OTA 选择信息和应用，不能保证其他布局的原数据仍可用。
5. **核对结果再复位。** 查看同目录 `flash_result.json`，确认 `verified` 和 `nvs_preserved` 均为 `true`。中断或校验失败时不要启动或盲目重刷，保留备份和记录。整片备份可能包含网络凭据，不能公开。

未配置网络时，设备会开启 `WeatherClock-XXXXXX` 开放热点。请在可信环境下按屏幕提示配网，联网后通过设备显示的局域网地址访问管理页。管理服务使用 HTTP，不要映射到公网。

## 从哪里开始修改

| 想修改 | 入口 |
| --- | --- |
| 屏幕布局与网页预览 | [固件渲染](firmware/src/ui/clock_renderer.cpp)、[Vue 预览](web/src/components/preview/ClockScreenPreview.vue) |
| 两端主题色 | [共享设计配置](design/ui_tokens.json)，改完重新完整构建 |
| 天气、配网与校时 | [网络模块](firmware/src/net/)，支持 Open-Meteo、高德和腾讯天气 |
| 历史记录、闹钟与升级 | [存储](firmware/src/storage/)、[闹钟](firmware/src/alarm/)、[OTA](firmware/src/ota/) |
| 管理页与接口 | [页面](web/src/components/views/)、[请求层](web/src/services/)、[固件路由](firmware/src/web_server.cpp) |

更多开发约束见 [AGENTS.md](AGENTS.md)。

## 许可证与发布范围

本项目有权授权的原创代码和文档采用 [MIT 许可证](LICENSE)，版权署名为 `Copyright (c) 2026 吃鸡小分队`。可以修改、商用和再分发；分发副本或实质性部分时须保留版权和许可声明。

**固件静态链接 Arduino-ESP32，库及其使用受 [GNU LGPL 2.1 或后续版本](licenses/Arduino-ESP32.txt) 约束。** 参阅[第三方版权及许可声明](THIRD_PARTY_NOTICES.md)与[源码、固件分发清单](ARDUINO_LGPL.md)。源码包须保留随附许可；当前不含 Arduino 完整对应源码及重链接材料，不应只发布 BIN 或旧版归档。

本副本的 `font_80.vlw`、`font_40.vlw` 是 Barlow Medium 76/38px 的裁剪转换版，`ui_zh.vlw` 是 Noto Sans SC Regular 18px 的裁剪转换版，包含配网页所需的「闭」。文件名沿用固件接口，字号以文件头为准。两类字体分别遵循 [Barlow OFL 1.1](firmware/generated_fonts/Barlow-OFL.txt) 和 [Noto Sans SC OFL 1.1](firmware/generated_fonts/NotoSansSC-OFL.txt)，分发时须附相应版权及许可声明。构建时请勿设置 `CLOCK_FONT_SOURCE_DIR`，该旧入口会用外部 VLW 覆盖预生成字库。

[ILI9486 初始化](firmware/include/hardware/ili9486_init.h)移植自 [LovyanGFX 的 Panel_ILI9486](https://github.com/lovyan03/LovyanGFX/blob/6b09d5c3bec906ad1b4b736ef5bb0060f097cdf9/src/lgfx/v1/panel/Panel_ILI948x.hpp)，由 TFT_eSPI 的 commandList 执行，开屏前另设 8 位并口 RGB565。该部分适用 [FreeBSD 许可及原始声明](firmware/licenses/LovyanGFX.txt)，不改授 MIT。源码须保留版权、条件及免责声明，分发固件时须在随附文档或其他材料中一并提供这些声明。

**源码打包。** 仅从已审核的 Git 版本导出源码，保留许可、字库及 `web/.env.example`。不要直接压缩工作目录：`.gitignore` 不会过滤手工打包的备份、设备报告、私钥、本地配置或 `dist/` 旧归档，也不会清除已经提交的内容。

**验证范围。** 离线测试不等于真机验收。新电源参数和 VCOM 尚未完成目标屏幕验收；发布前应检查冷启动、色彩、方向和稳定性，并另行完成其他依赖的许可核查。
