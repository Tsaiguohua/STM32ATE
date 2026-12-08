#include "stm32f4xx_it.h"
#include "bsp_board.h"
#include "bsp_uart.h"
#if defined(ATE_HOST_RTOS)
#include "FreeRTOS.h"
#include "task.h"
#include "bsp_panel.h"
#include "bsp_touch.h"
#include "bsp_tf.h"
extern void xPortSysTickHandler(void);
#endif

void NMI_Handler(void)
{
    BSP_BoardFatal(ATE_FAULT_NMI);
}

void HardFault_Handler(void)
{
    BSP_BoardFatal(ATE_FAULT_HARD);
}

void MemManage_Handler(void)
{
    BSP_BoardFatal(ATE_FAULT_MEMORY);
}

void BusFault_Handler(void)
{
    BSP_BoardFatal(ATE_FAULT_BUS);
}

void UsageFault_Handler(void)
{
    BSP_BoardFatal(ATE_FAULT_USAGE);
}

#if !defined(ATE_HOST_RTOS)
void SVC_Handler(void) {}
#endif
void DebugMon_Handler(void) {}
#if !defined(ATE_HOST_RTOS)
void PendSV_Handler(void) {}
#endif

void SysTick_Handler(void)
{
    HAL_IncTick();
#if defined(ATE_HOST_RTOS)
    if (xTaskGetSchedulerState()!=taskSCHEDULER_NOT_STARTED) {xPortSysTickHandler();}
#endif
}

void USART1_IRQHandler(void)
{
    BSP_UartRxIRQHandler();
}

#if defined(ATE_HOST_RTOS)
void DMA2_Stream3_IRQHandler(void) {BSP_PanelDmaIRQ();}
void DMA2_Stream6_IRQHandler(void) {BSP_TfDmaIRQ();}
void SDIO_IRQHandler(void) {BSP_TfSdioIRQ();}
void EXTI1_IRQHandler(void) {BSP_TouchIRQ();}
#endif
