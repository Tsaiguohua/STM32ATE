#include "bsp_tf.h"
#include "app_host_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static FILE *disk;
static uint32_t blocks,reads;
static uint8_t ready,allowed;
void MockTfOpen(const char *path)
{
    long bytes;disk=fopen(path,"rb");assert(disk);assert(!fseek(disk,0,SEEK_END));bytes=ftell(disk);
    assert(bytes>0 && bytes%512==0);blocks=(uint32_t)(bytes/512);reads=0U;
}
void MockTfFinish(void) {assert(!ready && !allowed && reads);fclose(disk);}
HAL_StatusTypeDef BSP_TfInit(void) {ready=1U;allowed=0U;return HAL_OK;}
void BSP_TfClose(void) {ready=allowed=0U;}
uint8_t BSP_TfReady(void) {return ready;}
uint32_t BSP_TfBlocks(void) {return blocks;}
uint32_t BSP_TfCardType(void) {return 1U;}
uint32_t BSP_TfError(void) {return 0U;}
void BSP_TfAllowWrite(uint8_t allow) {assert(!allow);allowed=0U;}
uint8_t BSP_TfWriteAllowed(void) {return allowed;}
HAL_StatusTypeDef BSP_TfRead(uint8_t *data,uint32_t lba,uint32_t count)
{
    assert(ready && !allowed && data && count && lba<blocks && count<=blocks-lba);++reads;
    assert(!fseek(disk,(long)(lba*512U),SEEK_SET));assert(fread(data,512U,count,disk)==count);return HAL_OK;
}
HAL_StatusTypeDef BSP_TfWrite(const uint8_t *data,uint32_t lba,uint32_t count)
{(void)data;(void)lba;(void)count;assert(!"TF deployment must never write card");return HAL_ERROR;}
void BSP_TfGetTrace(BspTfRxTrace *trace) {memset(trace,0,sizeof(*trace));}
void App_RuntimeProgress(const char *phase,uint32_t done,uint32_t total)
{assert(phase && done<=total);}
void MockTfAssertClosed(void) {assert(!ready && !allowed);}
