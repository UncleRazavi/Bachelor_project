/**
 * @file    bsp_i2c.h
 * @brief   Thread-safe I2C3 access helpers shared between Touch (FT5336) and
 *          Audio Codec (WM8994) on STM32F746G-DISCO.
 */

#ifndef __BSP_I2C_H
#define __BSP_I2C_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

void BSP_I2C3_InitMutex(void);
bool BSP_I2C3_Lock(uint32_t timeout_ms);
void BSP_I2C3_Unlock(void);

HAL_StatusTypeDef BSP_I2C3_MemWrite(uint16_t dev_addr, uint16_t mem_addr, uint16_t mem_size,
                                    const uint8_t *data, uint16_t len);
HAL_StatusTypeDef BSP_I2C3_MemRead(uint16_t dev_addr, uint16_t mem_addr, uint16_t mem_size,
                                   uint8_t *data, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_I2C_H */
