#ifndef APP_FILE_TRANSFER_H
#define APP_FILE_TRANSFER_H
#include <stdint.h>
#define ATE_FILE_MAX_BYTES 16384U
#define ATE_FILE_PACKET_BYTES 32U
#define ATE_FILE_LINE_BYTES 80U
#define ATE_FILE_BYTE_TIMEOUT_MS 2000U
#define ATE_FILE_SESSION_TIMEOUT_MS 30000U
uint8_t App_FileTransferActive(void);
void App_FileTransferStart(void);
void App_FileTransferPoll(void);
#endif
