#ifndef MOCK_FREERTOS_H
#define MOCK_FREERTOS_H
#include <stddef.h>
#include <stdint.h>
typedef int BaseType_t;
typedef uint32_t TickType_t,StackType_t;
typedef struct {uint32_t words[32];} StaticTask_t;
typedef struct {uint32_t words[32];} StaticQueue_t;
typedef struct {uint32_t words[16];} StaticSemaphore_t;
typedef void *TaskHandle_t;
typedef void *QueueHandle_t;
typedef void *SemaphoreHandle_t;
#define configMINIMAL_STACK_SIZE 256U
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) (ms)
#define taskSCHEDULER_NOT_STARTED 0
#define taskSCHEDULER_RUNNING 2
#define configASSERT(x) do {if (!(x)) {App_RuntimeAssert(__FILE__,__LINE__);}}while(0)
#define taskENTER_CRITICAL() Mock_Enter()
#define taskEXIT_CRITICAL() Mock_Exit()
void Mock_Enter(void);
void Mock_Exit(void);
uint32_t __get_IPSR(void);
#define __NOP() ((void)0)
BaseType_t xTaskGetSchedulerState(void);
void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount(void);
uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t task);
TaskHandle_t xTaskCreateStatic(void (*entry)(void *),const char *name,uint32_t words,void *arg,uint32_t priority,StackType_t *stack,StaticTask_t *tcb);
void vTaskStartScheduler(void);
QueueHandle_t xQueueCreateStatic(uint32_t count,uint32_t item,uint8_t *data,StaticQueue_t *storage);
BaseType_t xQueueSend(QueueHandle_t q,const void *item,TickType_t ticks);
BaseType_t xQueueReceive(QueueHandle_t q,void *item,TickType_t ticks);
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage);
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex,TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex);
#endif
