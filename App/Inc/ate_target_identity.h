#ifndef ATE_TARGET_IDENTITY_H
#define ATE_TARGET_IDENTITY_H
#include "ate_config.h"
/* 主机按当前物理B绑定；B的EEPROM基线身份不能随A/B角色迁移。 */
#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
#define ATE_FIXTURE_UID0 0x0048003AU
#define ATE_FIXTURE_UID1 0x31335118U
#define ATE_FIXTURE_UID2 0x36343937U
#else
/* 保留原EEPROM备份所属板身份；不自动授权另一块板使用旧基线。 */
#define ATE_FIXTURE_UID0 0x00420058U
#define ATE_FIXTURE_UID1 0x33335110U
#define ATE_FIXTURE_UID2 0x32343731U
#endif
#endif
