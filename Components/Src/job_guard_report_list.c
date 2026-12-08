#include "job_guard.h"
#include <string.h>
static void copy(char *out,uint32_t size,const char *text)
{
    uint32_t n=0U;if (text==0) {text="?";}
    while (n+1U<size && text[n]!=0) {out[n]=text[n];++n;}out[n]=0;
}
uint8_t JobGuard_Busy(const JobGuard *job) { return job->state==JOB_QUEUED || job->state==JOB_RUNNING; }
uint8_t JobGuard_ReadOnlyCommand(uint8_t c) {return c=='v'||c=='a'||c=='t'||c=='n'||c=='z'||c=='e'||c=='y';}
void JobGuard_Init(JobGuard *job) {memset(job,0,sizeof(*job));copy(job->phase,sizeof(job->phase),"READY");copy(job->result,sizeof(job->result),"NOT_RUN");}
static uint8_t allowed(const JobGuard *job,uint8_t c)
{
    if (JobGuard_Busy(job) || (job->blocks&JOB_BLOCK_FILE)!=0U) {return 0U;}
    if ((job->blocks&JOB_BLOCK_DEPLOY)!=0U) {return c=='q';}
    if ((job->blocks&JOB_BLOCK_LEGACY)!=0U) {return c=='r';}
    return 1U;
}
static void begin(JobGuard *job,uint8_t c,uint32_t now)
{
    ++job->id;job->command=c;job->started_ms=now;job->elapsed_ms=job->completed=job->total=0U;
    copy(job->result,sizeof(job->result),"RUNNING");
}
uint8_t JobGuard_Request(JobGuard *job,uint8_t c,uint32_t now)
{
    if ((c!='b' && c!='v' && c!='q' && c!='r' && c!='t' && c!='g' && c!='f' && c!='a' && c!='n' && c!='z' && c!='o' && c!='e' && c!='y') || !allowed(job,c)) {return 0U;}
    if ((c=='q' && (job->blocks&JOB_BLOCK_DEPLOY)==0U) || (c=='r' && (job->blocks&JOB_BLOCK_LEGACY)==0U)) {return 0U;}
    begin(job,c,now);job->state=JOB_QUEUED;copy(job->phase,sizeof(job->phase),"QUEUED");return 1U;
}
uint8_t JobGuard_Start(JobGuard *job,uint8_t c,uint8_t queued,uint32_t now)
{
    if (queued!=0U)
    {
        if (job->state!=JOB_QUEUED || job->command!=c) {return 0U;}
    }
    else {if (!allowed(job,c)) {return 0U;}begin(job,c,now);}
    job->state=JOB_RUNNING;job->started_ms=now;copy(job->phase,sizeof(job->phase),"START");return 1U;
}
void JobGuard_Progress(JobGuard *job,const char *phase,uint32_t completed,uint32_t total)
{
    if (job->state!=JOB_RUNNING) {return;}
    copy(job->phase,sizeof(job->phase),phase);job->total=total;job->completed=completed>total ? total : completed;
}
void JobGuard_Finish(JobGuard *job,const char *result,uint32_t blocks,uint32_t now)
{
    if (job->state!=JOB_RUNNING) {return;}
    job->elapsed_ms=now-job->started_ms;job->blocks=blocks;job->state=JOB_DONE;
    copy(job->result,sizeof(job->result),result);copy(job->phase,sizeof(job->phase),blocks ? "RECOVERY_REQUIRED" : "COMPLETE");
}
void JobGuard_CancelQueue(JobGuard *job)
{
    if (job->state==JOB_QUEUED) {job->state=JOB_DONE;copy(job->phase,sizeof(job->phase),"QUEUE_FAILED");copy(job->result,sizeof(job->result),"NOT_STARTED");}
}
