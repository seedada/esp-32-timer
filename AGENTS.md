# ESP32 天气时钟 V2 开发指南

本项目在经典 ESP32 上运行 Arduino 固件，由设备直接提供 HTTP API 和内嵌的 Vue 3 管理页。修改前先读 [README.md](README.md)，确认任务涉及网页、固件还是两端协议。不要为本地管理页引入独立业务服务器。

## 操作边界

- 默认只做本地构建、模拟和离线预检。未经明确授权，不枚举或打开串口，不读写设备，不发起 OTA、回滚、复位或擦除。构建成功不代表获准烧录。
- 启动开发服务器前检查 `VITE_DEVICE_HOST` 和本地环境配置。代理会转发 `/api` 的读写请求；未配置时使用模拟数据。纯预览使用 `?preview=1`，不要用真实凭据测试。
- 网页 OTA 只接收兼容的 `dist/firmware.bin`。旧版首次升级仍走旧页面；新页面按 `start → chunk → finish` 串行提交，设备声明 `adaptive: true` 时分片在 512 B 至 16 KiB 间按二倍档调整，否则固定 16 KiB。断网先用 `resume` 查设备确认偏移，每片最多重发 5 次，原会话离线探测不算重发。相同大小及 MD5 在同次开机、会话空闲未满 180 秒时可续传，最终确认丢失不能自动重刷。离线模拟运行 `python -X utf8 tests/test_ota.py`。首次串口安装涉及四个镜像，必须另行确认设备、串口和基础 MAC。遵循 README 的备份与校验流程，不绕过 `scripts/flash.py` 的保护。
- 不输出或提交 Wi-Fi 密码、天气密钥、本地环境文件、整片备份及设备标识。未经授权不提交、推送或发布。
- [MIT 许可证](LICENSE) 只覆盖项目有权授权的原创代码与文档。本副本使用 Barlow Medium 76/38px 和 Noto Sans SC Regular 18px，保留字库目录中的两份 OFL 许可。`firmware/include/hardware/ili9486_init.h` 移植自 LovyanGFX，源码和二进制分发都须随附 `firmware/licenses/LovyanGFX.txt`。旧版归档含来源授权未核实的初始化，不得混入新包。
- 依赖、预编译 SDK、内嵌资源或发布镜像变化时，按链接映射复核 [第三方声明](THIRD_PARTY_NOTICES.md) 和 `licenses/`。源码及固件分开验收，按 [Arduino LGPL 清单](ARDUINO_LGPL.md) 准备对应源码和重新链接材料；不得仅凭测试成功宣称可发布。

## 从根目录运行

使用 Node.js、pnpm 和带 `venv`、`pip` 的 Python，实测版本见 README。不要在 `web/` 内运行以下命令。

```powershell
pnpm --dir web install --frozen-lockfile
pnpm --dir web dev
```

`dev` 常驻，按 Ctrl+C 停止后再继续。仅改网页时先检查类型和生产包：

```powershell
pnpm --dir web typecheck
pnpm --dir web build
```

涉及固件、共享资源、设备接口或交付镜像时按顺序运行，任一步失败都应先查明原因：

```powershell
python -X utf8 scripts/build.py
python -X utf8 scripts/test.py
python -X utf8 scripts/flash.py --dry-run
```

- 仅诊断版将构建命令换为 `python -X utf8 scripts/build.py --diagnostic`，随后照常测试及预检。确认 `dist/firmware.bin` 包含 `/diag` 和“响应诊断”，普通版不得包含。只读页面按需刷新，固定类别，不保存 URI、参数或请求体。首字节等待、连接占用跨轮询统计，空轮询不能计为请求。
- 两种构建均用 `firmware/tools/http_receive.py` 在构建目录适配锁定的 WebServer 解析器。升级框架须复核源摘要、首字节状态和中止回调，运行 `tests/test_http_wait.py` 检查链接及接收时限（普通请求空闲 1.5 秒、总计 10 秒；仅 OTA 分片正文空闲 4.5 秒、总计 13–24 秒），不直接修改共享 SDK。
- 完整构建准备 `.venv/`、生成资源、编译并校验 `dist/`。仅生成 `web/dist/` 不会更新固件。依赖锁文件变化后重新安装前端依赖。
- `scripts/test.py` 自动发现 `tests/test_*.py`，依赖完整构建的工具链和产物。若自定义 `PLATFORMIO_CORE_DIR`，构建和测试须指向同一位置。烧录测试使用内存模拟器。
- `--dry-run` 只检查本地镜像和报告，不能验证接线、芯片、实际显示或写入结果。汇报时区分模拟通过、构建通过和真机实测。

## 修改入口与联动

- `firmware/src/main.cpp` 负责初始化和主循环。OTA 忙时暂停闹钟、天气和历史任务，避免竞争 Flash 与堆；保留网络、OTA、网页和界面的轮询，不引入阻塞等待。
- 接口以 `firmware/src/web_server.cpp` 为路由入口。字段、错误语义或请求方式变化时，同步核对 `web/src/services/`、`web/src/types/`、模拟数据和 `web/src/components/views/`。代理失败不能伪装成模拟成功。
- 历史数据仅使用 `/hist3/YYYYMM/DD.bin`，不兼容旧 CSV，也不清卡。`GET /api/history/range` 按北京时间查最多 31 天，用 cursor 续读、version 增量刷新。16 字节记录协议改动须同步 `history_logic.h`、`historyCodec.ts` 和 `tests/test_history*.py`；写卡必须经过自检和受控写窗口，读卡不得修盘，释放锁后才发包。
- 改显示布局时对照 `firmware/src/ui/clock_renderer.cpp` 和 `web/src/components/preview/ClockScreenPreview.vue`。持久化配置见 `firmware/src/ui/ui_config_store.cpp`，新增字段需兼容旧配置。
- 配网、天气在 `firmware/src/net/`，历史、闹钟、升级分别在 `firmware/src/storage/`、`alarm/`、`ota/`，对应头文件在 `firmware/include/`。
- 版本以 `firmware/platformio.ini` 中的 `CLOCK_V2_VERSION` 为准，同步更新 `web/package.json`。不要批量替换用于回滚预览的旧版本号。

## 资源与硬件约束

- 改主题只编辑 `design/ui_tokens.json`，重新完整构建生成 `ui_theme_generated.h` 和 `web/src/generated/uiTokens.ts`。天气根证书由 `firmware/tools/generate_root_cas.py` 从 certifi 生成，不手改证书头文件。
- `firmware/generated_fonts/` 中的 `.vlw` 是默认构建输入，不能当缓存清理。本副本构建时保持 `CLOCK_FONT_SOURCE_DIR` 未设置，避免外部原厂字库覆盖 OFL 文件。扩字须从相应开源字体重新生成并核对字符集。不要直接编辑 `ui_fonts_table.cpp`、`web_assets_table.cpp` 或 `firmware/generated_web/`。
- 实际接线见 `firmware/include/hardware/board_pins.h`。GPIO4 是屏幕 RD，不是 RST；GPIO0 控制背光。TF 卡使用软件 SPI，不要切换到与屏幕冲突的默认 HSPI。未确认的按键保持禁用。
- 屏幕初始化由 `firmware/tools/ili9486_display.py` 校验并应用。不要手改 `.pio/` 中的依赖。升级时须核对上游提交、许可、TFT_eSPI 原始摘要及复位流程，运行 `tests/test_panel_init.py` 检查固件中的实际命令表。`ili9486_init_verified` 不代表 LCD 实测。
- 保持 `firmware/partitions_16mb.csv` 的 16 MiB 布局和 NVS 区间 `[0x9000, 0xE000)`。每个应用槽为 4 MiB，网页 Gzip 总预算为 75 KiB。超限时检查 `dist/build_report.json`，不要放宽 `scripts/verify_build.py` 的限制来通过检查。

## 变更与交付

使用 UTF-8 无 BOM，保留原换行风格。中文注释说明关键约束、参数和用法，不逐行复述代码。单文件超过 1000 行时按职责拆分。TypeScript 保持严格检查。行为变化需补充对应测试，命令或流程变化同步更新两份根目录文档。

仅在用户要求时提交。标题采用中文 Conventional Commits，例如 `fix(天气): 修正跨日预报日期`；多处变更须在正文说明原因、做法和影响。
