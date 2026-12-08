#ifndef ATE_CONFIG_H
#define ATE_CONFIG_H

#define ATE_ROLE_HOST_A       1
#define ATE_ROLE_TARGET_B     2

/* 由 Keil 的构建目标定义，防止未选角色时生成不明确的固件。 */
#ifndef ATE_BOARD_ROLE
#error "Define ATE_BOARD_ROLE in the build target."
#endif

#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
#define ATE_ROLE_NAME         "HOST_A"
#define ATE_FIRMWARE_VERSION  "0.12.1"
#elif ATE_BOARD_ROLE == ATE_ROLE_TARGET_B
#define ATE_ROLE_NAME         "TARGET_B"
#define ATE_FIRMWARE_VERSION  "0.6.0"
#else
#error "Unsupported ATE_BOARD_ROLE."
#endif

#define ATE_UART_BAUDRATE     115200U
#define ATE_LED_INTERVAL_MS   500U
#define ATE_LOG_INTERVAL_MS   1000U
#define ATE_UART_TIMEOUT_MS   100U
#define ATE_LOG_BUFFER_SIZE   192U
#define ATE_UART_RX_CAPACITY  128U
#define ATE_UART_IRQ_PRIORITY 6U

#if (ATE_UART_RX_CAPACITY < 1U) || (ATE_UART_RX_CAPACITY > 65535U)
#error "UART RX capacity must fit a nonzero uint16_t."
#endif

#define ATE_FLASH_PROBE_READS       3U
#define ATE_FLASH_SETTLE_DELAY_MS   5U
#define ATE_FLASH_SAMPLE_DELAY_MS   1U
#define ATE_FLASH_TRANSFER_MS       20U

#define ATE_EEPROM_CLOCK_HZ         100000U
#define ATE_EEPROM_PROBE_READS      3U
#define ATE_EEPROM_READY_TRIALS     2U
#define ATE_EEPROM_READY_MS         10U
#define ATE_EEPROM_READ_MS          100U
#define ATE_EEPROM_WRITE_MS         100U
#define ATE_EEPROM_ACK_WINDOW_MS    25U
#define ATE_EEPROM_ACK_PROBE_MS     2U
#define ATE_EEPROM_ACK_DELAY_MS     1U
#define ATE_EEPROM_RESTORE_ATTEMPTS 2U
#define ATE_EEPROM_MAX_TEST_RUNS    3U

#define ATE_EXEC_INPUT_SEED         0x12345678U
#define ATE_EXEC_DATA_OFFSET        64U

#define ATE_IMAGE_CHUNK_WORDS       64U
#define ATE_IMAGE_PROGRESS_BYTES    4096U
#define ATE_IMAGE_BUDGET_MS         45000U

#define ATE_SWD_DELAY_LOOPS        64U
#define ATE_SWD_SLOW_DELAY_LOOPS  128U
/* Diagnostic delivery defaults to read-only; native regression may opt out. */
#ifndef ATE_HOST_SWD_DIAGNOSTIC_ONLY
#if ATE_BOARD_ROLE == ATE_ROLE_HOST_A
#define ATE_HOST_SWD_DIAGNOSTIC_ONLY 1
#else
#define ATE_HOST_SWD_DIAGNOSTIC_ONLY 0
#endif
#endif
#define ATE_SWD_WAIT_ATTEMPTS      16U
#define ATE_SWD_CONNECT_ATTEMPTS   3U
#define ATE_SWD_POLL_ATTEMPTS      64U
#define ATE_SWD_POLL_MS            100U
#define ATE_SWD_RESTORE_ATTEMPTS   2U
#define ATE_SWD_TEST_BUDGET_MS      15000U

#endif
