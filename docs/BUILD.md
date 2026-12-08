# 构建、版本选择与固件

## 工具链

- Windows + Keil MDK，**ARM Compiler 5.06 update 5 build 528**为当前验证工具链。
- 原工程设备包为Keil STM32F4xx_DFP 2.16.0；需要STM32F407ZGTx器件/Flash算法。
- PowerShell用于构建和fromelf导出BIN。`-KeilRoot`传MDK安装目录，不能指向单独ARMCC子目录。
- HAL/CMSIS/FreeRTOS/LVGL/FatFs源码均在仓库内，不依赖作者电脑上的其他工程。

没有直接切换ARM Compiler 6并验收，不能仅改下拉框就当作同一工具链结果。

## 三个明确入口

| 参数 | Keil工程 | 目标 | 输出目录 |
|---|---|---|---|
| HOST_A | `STM32ATE_REPORT_LIST_CONST64.uvprojx` | HOST_A_REPORT_LIST_CONST64 | Objects/REPORT_LIST_CONST64 |
| STABLE_A | `STM32ATE_REPORT_SAVE_UI_CONST64.uvprojx` | HOST_A_REPORT_SAVE_UI_CONST64 | Objects/REPORT_SAVE_UI_CONST64 |
| TARGET_B | `STM32ATE_TARGET_B.uvprojx` | TARGET_B | Objects/TARGET_B |

工程均位于`MDK-ARM/`。最新A为0.12.2-RLIST-C64；已验收A为0.12.1-RSAVE-C64；B为0.6.0。B入口由原双目标工程提取，保留原B选项和编译单元；发布副本的自动用户钩子关闭，脚本在构建后明确导出BIN，不自动下载板卡。

```powershell
# 示例路径应替换为实际MDK目录
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target HOST_A -KeilRoot "C:/Keil_v5"
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target STABLE_A -KeilRoot "C:/Keil_v5"
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target TARGET_B -KeilRoot "C:/Keil_v5"
# 依次构建三个目标
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target ALL -KeilRoot "C:/Keil_v5"
```

输出HEX/AXF/BIN在各自Objects目录；日志在BuildLogs，MAP在Listings。AXF调试路径会随机器变化，不用其整个文件哈希要求跨机器完全相同；本次发布重点核对HEX加载内容和BIN。

## 换成自己的B板前必读

1. 在`App/Inc/ate_target_identity.h`核对`ATE_FIXTURE_UID0/1/2`及生效profile。当前保留的是原型板身份，**另一块同型号MCU的UID也不同**。
2. 参考镜像配置在`App/Inc/ate_target_image.h`；部署镜像与算法还有对应头文件。当前B固定为21692B、CRC32 EDF71F2F，向量SP=20001600、RESET=0800019D。
3. 初次复现先给B下载仓库配套0.6.0，再更新A身份配置并构建。仅改UID不代表可以换成任意B程序；B的保留RAM合同、镜像内容、长度/CRC和允许范围必须配套。
4. 替换B固件时，要重新生成/核对A内置参考与TF允许内容，并重新做验收。不要为了让检查PASS而删掉身份/镜像/范围约束。

最新profile版本定义在`app_report_list_const64_profile.h`，不能只看通用`ate_config.h`的基础版本就判定实际启动版本。串口启动标识与所选目标应一致。

## 下载与首次启动

按[硬件说明](../hardware/README.md)断电接线；先B、后A。Keil Debug/Utilities选择实际CMSIS-DAP下载器和SWD模式，确认Flash算法覆盖STM32F407的1MB片内Flash。保留正常Flash启动的BOOT状态，USART跳帽正确。

A上电自动初始化显示/触摸；B串口应为TARGET_B0.6.0并有持续心跳。开始先使用只读检查，不把直接下载到B与A工具执行的目标部署混为同一次测试。

## 软件回归

Python3.11+与MinGW-w64 GCC，`CC`可指定编译器完整路径；未设置时从PATH寻找gcc。当前验收平台是Windows/MinGW的LLP64数据模型，本次本机GCC为14.2.0，CI采用Windows2025镜像的GCC。Ubuntu等LP64环境还存在格式化宽度等适配工作，未纳入当前测试通过范围。Windows示例：

```powershell
$env:CC = 'C:/mingw64/bin/gcc.exe'
python tools/test-report-list-133.py all
python tools/verify-package.py
```

也可分别运行routing/io/ui。测试使用实际C、LVGL与FatFs，但硬件/RTOS/磁盘由模型提供。生成的exe、磁盘镜像与截图在`tests/native/build/`，由.gitignore排除。Keil交叉构建和原生模型是两类证据，都不是新版本上板通过。
