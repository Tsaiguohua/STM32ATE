# 架构与有效源码入口

## 1. 两板职责

A是工具主机：调度、屏幕/触摸、SWD、TF文件和报告。B是被测目标：运行固定测试固件，发布SWD合同和前台运行计数。当前跨板主要协议是SWD，B串口用于独立观察，不是已经存在通用A/B串口测试协议。

## 2. 任务与数据流

- `ATE_JOB`作业任务：独占目标访问和文件后端，处理队列、串口和作业状态。
- `ATE_UI`界面任务：LVGL、触摸和LCD完成处理；不直接调用目标读写或文件API。
- 两任务使用静态2048word栈，作业请求单槽队列，发送日志有任务态Mutex。短临界区只保护状态与绑定，不在其中进行文件/SWD慢操作。
- DMA/外设ISR只更新完成/错误状态；LCD的SPI尾部确认、超时与LVGL缓冲归还在任务上下文完成。

```mermaid
sequenceDiagram
    participant U as 触摸/串口
    participant UI as UI任务
    participant Q as 队列/JobGuard
    participant J as 作业任务
    participant IO as SWD或FatFs后端
    U->>UI: 请求/确认
    UI->>Q: 绑定来源/编号并提交
    Q->>J: 取出一个作业
    J->>IO: 执行并更新进度
    UI->>Q: 读取状态快照
    J->>Q: 发布当前作业结果
    Q-->>UI: 摘要/分项/完成状态
```

## 3. 最新RLIST目标的源码索引

| 文件 | 职责 |
|---|---|
| `Core/Src/main.c` | HAL、时钟、板级、角色与运行时启动 |
| `App/Src/app_baseline_report_list_const64.c` | 最新A入口/命令和串口结果 |
| `App/Src/app_host_runtime_report_list_const64.c` | 队列、门禁、来源/报告绑定、任务归属、快照 |
| `App/Src/app_panel_report_list_const64.c` | 页面、确认/取消、报告目录/详情/Back |
| `Components/Src/job_guard_report_list.c` | 作业状态和接受/拒绝规则 |
| `App/Src/app_checks.c` | `App_ChecksRun`，先TF再B的组合检查 |
| `App/Src/app_image_verify.c` | 目标身份、完整镜像、CRC/运行进度检查 |
| `App/Src/app_deploy.c` | 固定内容部署、校验、恢复、启动检查 |
| `App/Src/app_tf_verify_selected_const64.c` | 当前受控TF来源的读取、核对与部署衔接 |
| `App/Src/app_tf_catalog.c` | BIN目录和元数据 |
| `App/Src/app_tf_prepare.c` | 固定镜像新建与读回，不覆盖未知文件 |
| `App/Src/app_report_list_save.c` | 报告临时写入、读回、无覆盖发布 |
| `App/Src/app_report_list_read.c` | 目录、指定报告完整读取与V1解析 |
| `BSP/Src/bsp_swd_port_const64.c` | PC0/PC1/PC2和固定64循环SWD时序 |
| `Components/Src/swd_host.c`、`swd_core.c` | SWD事务、ACK/奇偶/重试与DP/AP/核心访问 |
| `BSP/Src/bsp_panel.c`、`bsp_touch.c` | ST7789/CST816 |
| `BSP/Src/bsp_tf.c`、`bsp_tf_diskio.c` | SDIO收发、FatFs磁盘接口与写入门禁 |

最近已验收A使用`*_report_save_ui_const64.c`、`job_guard_report_view.c`及对应报告读写单元。目录中有为历史对照保留的派生实现，不能根据文件名新旧猜有效性；实际编译单元与控制宏由三个明确Keil工程决定。

## 4. 关键边界

### SWD与部署

固定64循环是当前可重复基线，实际SWCLK频率未标定。核心访问支持暂停、访问和恢复；部署检查身份、镜像及允许范围，校验恢复状态与运行进度。固定B合同和参考镜像不是一个通用FLM烧录数据库，也不应从已成功F407推断支持其他芯片。

### 文件与报告

FatFs共享后端只由作业任务使用。受控写入使用默认关闭的写门禁、CREATE_NEW临时文件、同步关闭/重新挂载读回、无覆盖发布TXT和再次完整读回。失败可能留下本次临时文件，不自动删除未知用户文件，也不承诺任意FAT损坏和写中断电事务恢复。

目录先扫描元数据，点选时绑定view/catalog/job/slot/length，再重新stat与完整解析。目录正常不表示所有报告正文都正常。历史读取不会自动生成当前检查或让SAVE可用。

### LCD/触摸

RGB565、LVGL字节交换与直接字节DMA相配套；单缓冲由完成/尾部确认后归还。`panel=1`和`LCD_INIT_SENT`是软件状态，不是屏幕像素回读。触摸失败时界面不能暗中提交目标操作。

## 5. 如何阅读和修改

先选择目标并核对profile头，再沿入口→运行时→业务→BSP/组件追踪。新报告功能需同时核对归属编号、队列竞争、只读/写入边界、Back和错误清理；增加DUT测试则需明确B端动作、A端观测和超时恢复，而不是只增加一个PASS标签。
