/**
 * @file    uart_console.h
 * @brief   USART1 ST-Link VCP DMA-TX + IT-RX diagnostic & command console.
 */

#ifndef __UART_CONSOLE_H
#define __UART_CONSOLE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

void UartConsole_Init(void);
void UartConsole_Write(const char *str);
void UartConsole_Printf(const char *fmt, ...);
void UartConsole_Poll(void);

/* HAL UART Callback Hooks */
void UartConsole_OnTxCplt(UART_HandleTypeDef *huart);
void UartConsole_OnRxCplt(UART_HandleTypeDef *huart);
void UartConsole_OnError(UART_HandleTypeDef *huart);

#ifdef __cplusplus
}
#endif

#endif /* __UART_CONSOLE_H */
