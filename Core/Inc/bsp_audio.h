/**
 * @file    bsp_audio.h
 * @brief   WM8994 Audio Codec + SAI2 Full-Duplex 4-slot TDM DMA driver
 *          with 16 kHz <-> 8 kHz resampling for the LoRa Vocoder.
 */

#ifndef __BSP_AUDIO_H
#define __BSP_AUDIO_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "app_config.h"

#define AUDIO_EVT_RX_HALF   (1UL << 0)
#define AUDIO_EVT_RX_FULL   (1UL << 1)
#define AUDIO_EVT_TX_HALF   (1UL << 2)
#define AUDIO_EVT_TX_FULL   (1UL << 3)

bool BSP_Audio_Init(AudioMicSource_t mic_src, uint8_t volume_pct);
bool BSP_Audio_SetMicSource(AudioMicSource_t mic_src);
void BSP_Audio_SetVolume(uint8_t volume_pct);
void BSP_Audio_RegisterTask(void *freertos_task_handle);

/**
 * @brief Read the latest captured 20 ms DMA half-buffer (16 kHz stereo)
 *        and decimate to 8 kHz mono (160 int16_t samples).
 * @return Peak amplitude percentage (0..100) for UI meter.
 */
uint8_t BSP_Audio_ReadMicFrame8k(bool second_half, int16_t *out_8k_mono);

/**
 * @brief Upsample 8 kHz mono (160 int16_t samples, or NULL for silence)
 *        to 16 kHz stereo (320 pairs) into the active SAI2 TX DMA half-buffer.
 * @return Peak amplitude percentage (0..100) for UI meter.
 */
uint8_t BSP_Audio_WriteSpkFrame8k(bool second_half, const int16_t *in_8k_mono);

/* Called from HAL SAI DMA callbacks */
void BSP_Audio_OnRxHalfCplt(SAI_HandleTypeDef *hsai);
void BSP_Audio_OnRxCplt(SAI_HandleTypeDef *hsai);
void BSP_Audio_OnTxHalfCplt(SAI_HandleTypeDef *hsai);
void BSP_Audio_OnTxCplt(SAI_HandleTypeDef *hsai);
void BSP_Audio_OnError(SAI_HandleTypeDef *hsai);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_AUDIO_H */
