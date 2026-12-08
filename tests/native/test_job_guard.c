#include "job_guard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    JobGuard j;uint32_t id;
    JobGuard_Init(&j);assert(!JobGuard_Busy(&j) && !strcmp(j.result,"NOT_RUN"));
    assert(JobGuard_Request(&j,'v',1U) && j.state==JOB_QUEUED);id=j.id;
    assert(!JobGuard_Request(&j,'b',2U) && !JobGuard_Start(&j,'v',0U,2U) && j.id==id);
    assert(!JobGuard_Start(&j,'b',1U,2U));assert(JobGuard_Start(&j,'v',1U,3U));
    assert(!JobGuard_Request(&j,'b',4U));
    JobGuard_Progress(&j,"IMAGE_VERIFY",123U,100U);assert(j.completed==100U);
    JobGuard_Finish(&j,"PASS",0U,13U);assert(j.state==JOB_DONE && j.elapsed_ms==10U);
    assert(!JobGuard_Request(&j,'q',14U) && !JobGuard_Request(&j,'r',14U));
    assert(!JobGuard_Request(&j,'w',14U));
    j.blocks=JOB_BLOCK_FILE;assert(!JobGuard_Request(&j,'b',15U));
    j.blocks=JOB_BLOCK_DEPLOY;assert(!JobGuard_Request(&j,'v',15U) && !JobGuard_Request(&j,'r',15U));
    assert(JobGuard_Request(&j,'q',16U));assert(JobGuard_Start(&j,'q',1U,17U));JobGuard_Finish(&j,"RECOVERY_REQUIRED",JOB_BLOCK_DEPLOY,20U);
    assert(j.blocks==JOB_BLOCK_DEPLOY && !strcmp(j.result,"RECOVERY_REQUIRED"));
    assert(JobGuard_Request(&j,'q',21U));JobGuard_CancelQueue(&j);assert(j.state==JOB_DONE && j.blocks==JOB_BLOCK_DEPLOY);
    j.blocks=JOB_BLOCK_LEGACY;assert(JobGuard_Request(&j,'r',22U));assert(JobGuard_Start(&j,'r',1U,23U));JobGuard_Finish(&j,"RECOVERED",0U,24U);
    assert(JobGuard_Start(&j,'b',0U,0xFFFFFFF0U));JobGuard_Finish(&j,"PASS",0U,0x10U);assert(j.elapsed_ms==32U);
    id=j.id;JobGuard_CancelQueue(&j);assert(j.id==id && !strcmp(j.result,"PASS"));
    JobGuard_Progress(&j,"STALE",1U,1U);assert(strcmp(j.phase,"STALE"));
    assert(JobGuard_Start(&j,'v',0U,30U));JobGuard_Progress(&j,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789",0U,0U);
    assert(j.phase[23]==0 && j.completed==0U && j.total==0U);
    puts("Job guard: queue/serial interleavings, repeated requests, pending/file gates, cancel, bounds and tick wrap PASS (software model).");
    return 0;
}
