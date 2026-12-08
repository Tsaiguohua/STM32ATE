#include "app_swd_target.h"
#include "ate_swd_contract.h"
#include "ate_config.h"
#include "stm32f4xx_hal.h"

#if ATE_BOARD_ROLE != ATE_ROLE_TARGET_B
#error "app_swd_target.c is only built for TARGET_B."
#endif

/* 由目标专用scatter固定到SRAM顶部；UNINIT不写入BIN，上电显式初始化。
 * 普通应用数据与栈不得进入本区域。不得将它改为任意绝对地址裸指针盲写。 */
volatile uint32_t g_ate_swd_mailbox[ATE_SWD_RESERVED_BYTES / 4U]
    __attribute__((section("ATE_SWD_RAM"), zero_init));

void App_SwdTargetInit(void)
{
    uint32_t n;
    for (n = 0U; n < ATE_SWD_RESERVED_BYTES / 4U; ++n)
    {
        g_ate_swd_mailbox[n] = 0xB6000000U ^ n;
    }
    g_ate_swd_mailbox[0] = 0U;
    g_ate_swd_mailbox[1] = ~ATE_SWD_MAGIC;
    g_ate_swd_mailbox[2] = ATE_SWD_CONTRACT_VERSION;
    g_ate_swd_mailbox[3] = ATE_SWD_TEST_BASE;
    g_ate_swd_mailbox[4] = ATE_SWD_TEST_BYTES;
    g_ate_swd_mailbox[5] = 0U;
    __DMB();
    g_ate_swd_mailbox[0] = ATE_SWD_MAGIC;
}

void App_SwdTargetPoll(void)
{
    /* 恢复运行证据：只由B前台递增；A不能仅凭S_HALT清零宣称应用恢复。 */
    ++g_ate_swd_mailbox[5];
}
