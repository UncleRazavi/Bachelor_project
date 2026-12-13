/**
 * @file    bsp_i2c.c
 * @brief   Thread-safe I2C3 wrapper for STM32F746G-DISCO shared bus.
 */

#include "bsp_i2c.h"
#include "cmsis_os.h"

extern I2C_HandleTypeDef hi2c3;

static osMutexId s_i2c3_mutex = NULL;
static osMutexDef(i2c3_mutex);

void BSP_I2C3_InitMutex(void)
{
    if (s_i2c3_mutex == NULL) {
        s_i2c3_mutex = osMutexCreate(osMutex(i2c3_mutex));
    }
}

bool BSP_I2C3_Lock(uint32_t timeout_ms)
{
    if (s_i2c3_mutex == NULL || !osKernelRunning()) {
        return true;
    }
    return (osMutexWait(s_i2c3_mutex, timeout_ms) == osOK);
}

void BSP_I2C3_Unlock(void)
{
    if (s_i2c3_mutex != NULL && osKernelRunning()) {
        (void)osMutexRelease(s_i2c3_mutex);
    }
}

HAL_StatusTypeDef BSP_I2C3_MemWrite(uint16_t dev_addr, uint16_t mem_addr, uint16_t mem_size,
                                    const uint8_t *data, uint16_t len)
{
    HAL_StatusTypeDef st;
    if (!BSP_I2C3_Lock(100U)) {
        return HAL_TIMEOUT;
    }
    st = HAL_I2C_Mem_Write(&hi2c3, dev_addr, mem_addr, mem_size, (uint8_t *)data, len, 100U);
    BSP_I2C3_Unlock();
    return st;
}

HAL_StatusTypeDef BSP_I2C3_MemRead(uint16_t dev_addr, uint16_t mem_addr, uint16_t mem_size,
                                   uint8_t *data, uint16_t len)
{
    HAL_StatusTypeDef st;
    if (!BSP_I2C3_Lock(100U)) {
        return HAL_TIMEOUT;
    }
    st = HAL_I2C_Mem_Read(&hi2c3, dev_addr, mem_addr, mem_size, data, len, 100U);
    BSP_I2C3_Unlock();
    return st;
}
