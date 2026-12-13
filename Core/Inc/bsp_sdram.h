/**
 * @file    bsp_sdram.h
 * @brief   MT48LC4M32B2B5 SDRAM initialization, MPU setup, and self-test.
 */

#ifndef __BSP_SDRAM_H
#define __BSP_SDRAM_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "app_config.h"

/**
 * @brief Configure MPU Region 1 for 8 MB external SDRAM (0xC0000000) as
 *        Normal Non-Cacheable memory so CPU, LTDC, and DMA2D share framebuffers
 *        coherently without unaligned-access faults.
 */
void BSP_SDRAM_ConfigureMPU(void);

/**
 * @brief Execute the JEDEC power-up, precharge, auto-refresh, mode-register,
 *        and refresh-rate programming sequence on hsdram1.
 * @return true if all FMC SDRAM commands succeeded.
 */
bool BSP_SDRAM_InitSequence(void);

/**
 * @brief Non-destructive word/halfword/byte test at the top of SDRAM.
 * @return true if readback matches written patterns.
 */
bool BSP_SDRAM_SelfTest(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_SDRAM_H */
