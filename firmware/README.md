# 发布固件

| 文件前缀 | 角色/版本 | 验收范围 |
|---|---|---|
| host_a-v0.12.2-RLIST-C64 | 最新A | 报告目录/分页/指定读取，软件已验证，新增实体功能待验 |
| host_a-v0.12.1-RSAVE-C64 | 已验收A | 正常/失败保存、历史、断电保留及通信恢复有历史实物记录 |
| target_b-v0.6.0 | 配套B | 固定参考21692B、CRC32 EDF71F2F |

HEX为下载格式，BIN为原始Flash内容。逐文件大小/SHA-256见[manifest.json](manifest.json)。AXF包含调试路径、体积较大，仓库不作为发布固件提交；构建可自行生成。

示例A保留原型目标UID与固定镜像约束。另一块同型号F407也须按[BUILD](../docs/BUILD.md)配置`ate_target_identity.h`，不能把拒绝未知目标当作下载失败后直接删掉保护。不要把报告文本、EEPROM数据或A主机固件误下载给B。
