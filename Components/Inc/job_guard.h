#ifndef JOB_GUARD_H
#define JOB_GUARD_H
#include <stdint.h>
#define JOB_BLOCK_DEPLOY 1U
#define JOB_BLOCK_LEGACY 2U
#define JOB_BLOCK_FILE 4U
typedef enum { JOB_IDLE=0,JOB_QUEUED,JOB_RUNNING,JOB_DONE } JobState;
typedef struct {
    JobState state;
    uint32_t id,started_ms,elapsed_ms,completed,total,blocks;
    uint8_t command;
    char phase[24],result[24];
} JobGuard;
void JobGuard_Init(JobGuard *job);
uint8_t JobGuard_Request(JobGuard *job,uint8_t command,uint32_t now);
uint8_t JobGuard_Start(JobGuard *job,uint8_t command,uint8_t queued,uint32_t now);
void JobGuard_Progress(JobGuard *job,const char *phase,uint32_t completed,uint32_t total);
void JobGuard_Finish(JobGuard *job,const char *result,uint32_t blocks,uint32_t now);
void JobGuard_CancelQueue(JobGuard *job);
uint8_t JobGuard_Busy(const JobGuard *job);
uint8_t JobGuard_ReadOnlyCommand(uint8_t command);
#endif
