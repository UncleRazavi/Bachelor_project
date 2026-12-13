/**
 * @file    bsp_sdram.c
 * @brief   MT48LC4M32B2B5 SDRAM initialization, MPU setup, and self-test
 *          for STM32F746G-DISCO.
 */

#include "bsp_sdram.h"

extern SDRAM_HandleTypeDef hsdram1;

/* Mode Register definition for MT48LC4M32B2B5-6A (CAS Latency = 3) */
#define SDRAM_MODEREG_BURST_LENGTH_1             ((uint16_t)0x0000U)
#define SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL      ((uint16_t)0x0000U)
#define SDRAM_MODEREG_CAS_LATENCY_3              ((uint16_t)0x0030U)
#define SDRAM_MODEREG_OPERATING_MODE_STANDARD    ((uint16_t)0x0000U)
#define SDRAM_MODEREG_WRITEBURST_MODE_SINGLE     ((uint16_t)0x0200U)

/* Refresh count for ~108 MHz FMC clock: (64ms / 4096) * 108MHz - 20 = 1667.
   Using ST BSP 0x0603 (1539) refreshes slightly faster and is safe at 100-108 MHz. */
#define SDRAM_REFRESH_COUNT                      ((uint32_t)0x0603U)
#define SDRAM_TIMEOUT                            ((uint32_t)0xFFFFU)

void BSP_SDRAM_ConfigureMPU(void)
{
    MPU_Region_InitTypeDef MPU_InitStruct = {0};

    SCB_CleanInvalidateDCache();
    HAL_MPU_Disable();

    /* Region 1: External SDRAM 0xC0000000, 8 MB, Normal Non-cacheable */
    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER1;
    MPU_InitStruct.BaseAddress      = SDRAM_DEVICE_ADDR;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_8MB;
    MPU_InitStruct.SubRegionDisable = 0x00U;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL1;
    MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
    __DSB();
    __ISB();
}

bool BSP_SDRAM_InitSequence(void)
{
    FMC_SDRAM_CommandTypeDef cmd = {0};

    /* 1. Enable clock to SDRAM */
    cmd.CommandMode            = FMC_SDRAM_CMD_CLK_ENABLE;
    cmd.CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK1;
    cmd.AutoRefreshNumber      = 1U;
    cmd.ModeRegisterDefinition = 0U;
    if (HAL_SDRAM_SendCommand(&hsdram1, &cmd, SDRAM_TIMEOUT) != HAL_OK) {
        return false;
    }

    /* Minimum 100 us delay required by SDRAM datasheet */
    HAL_Delay(1U);

    /* 2. Precharge All banks */
    cmd.CommandMode            = FMC_SDRAM_CMD_PALL;
    cmd.CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK1;
    cmd.AutoRefreshNumber      = 1U;
    cmd.ModeRegisterDefinition = 0U;
    if (HAL_SDRAM_SendCommand(&hsdram1, &cmd, SDRAM_TIMEOUT) != HAL_OK) {
        return false;
    }

    /* 3. Issue 8 Auto-Refresh cycles */
    cmd.CommandMode            = FMC_SDRAM_CMD_AUTOREFRESH_MODE;
    cmd.CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK1;
    cmd.AutoRefreshNumber      = 8U;
    cmd.ModeRegisterDefinition = 0U;
    if (HAL_SDRAM_SendCommand(&hsdram1, &cmd, SDRAM_TIMEOUT) != HAL_OK) {
        return false;
    }

    /* 4. Load Mode Register (CAS3, Burst=1, Single Write) */
    cmd.CommandMode            = FMC_SDRAM_CMD_LOAD_MODE;
    cmd.CommandTarget          = FMC_SDRAM_CMD_TARGET_BANK1;
    cmd.AutoRefreshNumber      = 1U;
    cmd.ModeRegisterDefinition = (uint32_t)(
        SDRAM_MODEREG_BURST_LENGTH_1          |
        SDRAM_MODEREG_BURST_TYPE_SEQUENTIAL   |
        SDRAM_MODEREG_CAS_LATENCY_3           |
        SDRAM_MODEREG_OPERATING_MODE_STANDARD |
        SDRAM_MODEREG_WRITEBURST_MODE_SINGLE);
    if (HAL_SDRAM_SendCommand(&hsdram1, &cmd, SDRAM_TIMEOUT) != HAL_OK) {
        return false;
    }

    /* 5. Program refresh timer */
    if (HAL_SDRAM_ProgramRefreshRate(&hsdram1, SDRAM_REFRESH_COUNT) != HAL_OK) {
        return false;
    }

    return true;
}

bool BSP_SDRAM_SelfTest(void)
{
    volatile uint32_t *test32 = (volatile uint32_t *)(SDRAM_DEVICE_ADDR + SDRAM_DEVICE_SIZE - 256U);
    volatile uint16_t *test16 = (volatile uint16_t *)(SDRAM_DEVICE_ADDR + SDRAM_DEVICE_SIZE - 128U);
    static const uint32_t patterns[4] = {
        0xA55A1234UL, 0x5AA5FEDCUL, 0x0000FFFFUL, 0xDEADCAFEUL
    };

    for (uint32_t i = 0; i < 4U; i++) {
        test32[i] = patterns[i];
    }
    __DSB();

    for (uint32_t i = 0; i < 4U; i++) {
        if (test32[i] != patterns[i]) {
            return false;
        }
    }

    for (uint16_t i = 0; i < 8U; i++) {
        test16[i] = (uint16_t)(0x1230U + i);
    }
    __DSB();

    for (uint16_t i = 0; i < 8U; i++) {
        if (test16[i] != (uint16_t)(0x1230U + i)) {
            return false;
        }
    }

    return true;
}
