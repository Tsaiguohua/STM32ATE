# 第三方组件与授权

本仓库保留各源文件的版权和许可说明。编译器、Keil设备包和厂商完整手册不随仓库重新分发。

| 组件 | 使用版本 | 许可/位置 |
|---|---|---|
| STM32F4 HAL | 1.7.6 | ST三条款许可，[LICENSE.md](Drivers/STM32F4xx_HAL_Driver/LICENSE.md) |
| CMSIS/器件支持 | 配套STM32F407副本 | 按各ST/Arm源文件头说明，见`Drivers/CMSIS/`；不将所有文件统一改授MIT |
| FreeRTOS | V9.0.0 | GPLv2加FreeRTOS例外，[完整V9许可](ThirdParty/FreeRTOS/LICENSE.txt)，原源文件头保留 |
| LVGL | 8.3.6 | MIT，[LICENCE.txt](ThirdParty/LVGL/LICENCE.txt) |
| FatFs | R0.14b | ChaN许可，见[ff.c文件头](ThirdParty/FatFs/ff.c)与ff.h |
| 启动文件/链接配置 | STM32F407 ARMCC入口 | 启动文件保留原ST/Arm声明；链接布局为本项目配置 |

FreeRTOS许可文件从[官方V9.0.0标签](https://github.com/FreeRTOS/FreeRTOS/blob/V9.0.0/FreeRTOS/License/license.txt)补齐，不能用现代其他版本的MIT许可替换此V9副本的原许可。项目使用静态任务/队列/Mutex，没有把原业务工程配置当作FreeRTOS上游文件。

HAL/CMSIS及LVGL最初来自作者已有STM32项目中的对应第三方副本；FatFs来自已有示例中的通用核心，不包含该平台的MCU驱动。当前BSP/RTOS/LVGL/FatFs配置及适配属于本项目侧，相关旧源文件版权不因此消失。

项目原创部分目前未另行指定统一开源许可证；GitHub公开可读不等同于将整个项目额外授权为MIT、BSD或其他许可证。若作者今后决定另授许可，应明确原创与第三方的范围。本说明不替换每个第三方文件的许可条款。
