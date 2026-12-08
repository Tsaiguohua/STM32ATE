# STM32ATE

基于双 STM32F407 的触摸式离线烧录、固件检查与结果留档原型。

A 板作为工具主机，运行 FreeRTOS、LVGL、FatFs，通过 GPIO 模拟 SWD 访问 B 板；B 板运行配套测试固件。主机支持从 TF 卡选择**受支持的固定参考镜像**，确认后烧录、读回校验并检查启动，也能执行只读组合检查，将正常或失败结果保存为报告。

> 当前是固定 F407 板型、固定参考固件的工程原型。选择一个 `.BIN` 文件不代表支持任意固件；`Run checks` 的 `2/2` 是“TF 文件检查＋B 固件检查”，不是整板所有外设通过。

## 当前版本与验证范围

| 入口 | 版本 | 状态 |
|---|---|---|
| 最新功能版 A | `0.12.2-RLIST-C64` | 报告列表、分页、指定读取已实现；已构建和软件回归，**该新增功能实物待验** |
| 最近已验收版 A | `0.12.1-RSAVE-C64` | 正常/失败报告保存、读取、断电保留及通信恢复已有实物记录 |
| 目标板 B | `0.6.0` | 配套固定镜像，21692 字节，CRC32 `EDF71F2F` |

此前版本已有的实物通过范围包括：屏幕和触摸操作、TF 文件读取/核对、TF 来源的 B 固件部署与启动检查、正常和失败报告保存、重新上电后读回、恢复通信后保留旧失败记录。不能将这些历史结果直接记作最新功能版的整体验收。

完整边界见 [功能与验证状态](docs/FEATURES.md)、[验证记录](docs/VALIDATION.md)。

## 已实现功能

- **目标访问**：SWD DP/AP、芯片信息、Flash 容量和 UID 读取，SRAM 图样验证、原值恢复和运行进度检查。
- **固定固件部署**：从允许的内置/TF 来源擦除、编程、读回校验 B 的应用，检查相邻区域及资源恢复，再检查复位启动；写入需明确确认。
- **TF 文件管理**：FAT16/FAT32、固定镜像生成与读回、BIN 目录/详情、受控来源选择。
- **只读组合检查**：先 TF 文件、后 B 镜像，分项与总体结果独立，失败不会被保存动作改成 PASS。
- **报告留档**：新建临时文件、同步关闭、完整读回验证、无覆盖发布最终文件、再次读回；断电后的历史与当前检查结果分开。
- **报告浏览**：最多 128 个报告槽位，两行分页、指定报告读取、详情 Back；目录元数据有效不等于报告正文已经校验通过。
- **触摸与任务编排**：自动开屏、确认/取消、进度、Help/Back；UI 只提交作业，作业任务独占目标和文件后端。

## 硬件

| 部件 | 当前原型 |
|---|---|
| 主机 A、目标 B | 两块正点原子 STM32F407ZGT6 最小系统板，1 MB Flash、192 KB 片上 SRAM |
| 显示/触摸 | 原手表同款 ST7789、240×280 LCD，CST816 系列触摸，配原转接板 |
| 存储 | A 板载 TF 卡座；FAT16/FAT32 microSD 卡 |
| 下载与观察 | 正点原子 Mini HSDAP/CMSIS-DAP；板载 CH340C USB_UART，115200 8N1 |
| 连接 | 3.3 V 逻辑杜邦线、A/B 直接共地、屏幕转接板与 A 直接共地 |

跨板四根线：**A PC0→B PA14/SWCLK，A PC1→B PA13/SWDIO，A PC2→B RESET/NRST，A GND→B GND**。

屏幕、触摸、TF、供电、下载器与跳帽的完整表格见 [硬件型号与接线](hardware/README.md)。当前仓库没有自行设计的 PCB/原理图，也没有目标电源隔离或自动限流硬件。

```mermaid
flowchart LR
    UI[触摸界面 LVGL] --> Q[作业队列与状态快照]
    Q --> JOB[A板作业任务 FreeRTOS]
    TF[TF固定固件文件] --> JOB
    JOB -->|GPIO SWD| B[B板 STM32F407]
    B -->|身份 / 镜像 / 运行计数| JOB
    JOB --> RESULT[分项与总体结果]
    RESULT --> UI
    RESULT -->|明确保存| RPT[TF报告文件]
    RPT -->|历史读取| UI
```

## 开始使用

1. 阅读 [硬件接线](hardware/README.md)，先配置/核对目标身份与固定参考镜像。
2. 依据 [构建与固件](docs/BUILD.md)选择最新 A、已验收 A 或 B 的独立 Keil 工程。
3. 初次搭建先给 B 下载配套 `0.6.0`，再给 A 下载所选版本；B 的 SWD 口随后交给 A，不能同时连接两个主动调试器。
4. 按 [操作说明](docs/USAGE.md)从只读检查开始，再做明确确认的烧录或保存。

```powershell
# Windows，安装 Keil MDK / ARM Compiler 5 后，在仓库根目录执行
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target HOST_A -KeilRoot "C:/Keil_v5"
```

工程入口：

- 最新 A：[STM32ATE_REPORT_LIST_CONST64.uvprojx](MDK-ARM/STM32ATE_REPORT_LIST_CONST64.uvprojx)，目标 `HOST_A_REPORT_LIST_CONST64`。
- 已验收 A：[STM32ATE_REPORT_SAVE_UI_CONST64.uvprojx](MDK-ARM/STM32ATE_REPORT_SAVE_UI_CONST64.uvprojx)，目标 `HOST_A_REPORT_SAVE_UI_CONST64`。
- B：[STM32ATE_TARGET_B.uvprojx](MDK-ARM/STM32ATE_TARGET_B.uvprojx)，目标 `TARGET_B`。

发布固件见 [firmware](firmware/README.md)，其哈希见 [manifest.json](firmware/manifest.json)。直接使用示例 A 固件会保留原型目标 UID 约束；其他板卡应先配置并重新构建。

## 源码与测试

| 目录 | 内容 |
|---|---|
| `Core/` | 启动、时钟、中断、HAL/FreeRTOS 配置 |
| `BSP/` | SWD GPIO、LCD/触摸、UART、SDIO、目标板存储接口 |
| `Components/` | SWD 事务/核心访问、CRC32、环形缓冲、作业门禁 |
| `App/` | 部署、镜像与 TF 检查、来源选择、报告读写、UI 和任务编排 |
| `Drivers/`、`ThirdParty/` | ST HAL、CMSIS、FreeRTOS 9、LVGL 8.3.6、FatFs R0.14b |
| `tests/`、`tools/` | 当前报告功能的原生模型回归和构建工具 |

当前入口及调用链见 [架构与源码索引](docs/ARCHITECTURE.md)。部分历史派生单元保留以支持回归和来源核对；是否参与构建以对应 `.uvprojx` 为准。生产源码保留原文件编码，个别历史中文注释需用 GB18030 打开。

```bash
# Python 3.11+、GCC；也可设置 CC 为编译器路径
python tools/test-report-list-133.py routing
python tools/test-report-list-133.py io
python tools/test-report-list-133.py ui
python tools/verify-package.py
```

这些测试执行实际 C/界面/FatFs 代码，但内核、设备和磁盘由模型提供，不代替实物 SDIO、调度时序、触摸或断电验收。生成文件仅放在忽略的测试构建目录。

## 后续方向与许可

下一步优先验收报告列表，再增加有明确刺激、观测、超时和恢复判据的 GPIO/UART/I²C/SPI 等实际 DUT 功能项，并完成同版端到端回归；见 [后续路线](docs/ROADMAP.md)。

第三方库保留各自许可，尤其 FreeRTOS 9 是 **GPLv2＋FreeRTOS 例外**，不是 MIT。项目原创部分目前未另行指定统一开源许可证，公开代码不等同于整个仓库均获 MIT 授权。详见 [第三方与授权说明](THIRD_PARTY_NOTICES.md)。
