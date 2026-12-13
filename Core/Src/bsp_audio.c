/**
 * @file    bsp_audio.c
 * @brief   WM8994 Audio Codec + SAI2 Full-Duplex DMA driver for STM32F746G-DISCO.
 */

#include "bsp_audio.h"
#include "bsp_i2c.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

extern SAI_HandleTypeDef hsai_BlockA2;
extern SAI_HandleTypeDef hsai_BlockB2;
extern DMA_HandleTypeDef hdma_sai2_a;
extern DMA_HandleTypeDef hdma_sai2_b;

#define WM8994_I2C_ADDR          ((uint16_t)0x34U)
#define WM8994_CHIP_ID           ((uint16_t)0x8994U)

/* 20 ms @ 16 kHz stereo = 320 pairs = 640 int16_t = 1280 bytes per half (40 * 32B) */
#define AUDIO_HALF_HALFWORDS     (AUDIO_DMA_FRAME_SAMPLES * 2U)
#define AUDIO_FULL_HALFWORDS     (AUDIO_HALF_HALFWORDS * 2U)
#define AUDIO_HALF_BYTES         (AUDIO_HALF_HALFWORDS * sizeof(int16_t))

static int16_t s_tx_dma_buf[AUDIO_FULL_HALFWORDS] __attribute__((aligned(32)));
static int16_t s_rx_dma_buf[AUDIO_FULL_HALFWORDS] __attribute__((aligned(32)));

static volatile TaskHandle_t s_audio_task = NULL;
static bool s_codec_ok = false;
static AudioMicSource_t s_mic_src = AUDIO_MIC_DMIC;
static int16_t s_decim_prev = 0;
static int16_t s_interp_prev = 0;

static HAL_StatusTypeDef wm8994_write(uint16_t reg, uint16_t val)
{
    uint8_t buf[2];
    buf[0] = (uint8_t)(val >> 8);
    buf[1] = (uint8_t)(val & 0xFFU);
    return BSP_I2C3_MemWrite(WM8994_I2C_ADDR, reg, I2C_MEMADD_SIZE_16BIT, buf, 2U);
}

static HAL_StatusTypeDef wm8994_read(uint16_t reg, uint16_t *val)
{
    uint8_t buf[2] = {0};
    HAL_StatusTypeDef st = BSP_I2C3_MemRead(WM8994_I2C_ADDR, reg, I2C_MEMADD_SIZE_16BIT, buf, 2U);
    if (st == HAL_OK && val != NULL) {
        *val = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
    }
    return st;
}

static void delay_rtos_or_hal(uint32_t ms)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    } else {
        HAL_Delay(ms);
    }
}

static bool configure_sai2_clocks_and_dma(AudioMicSource_t mic_src)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    /* Route SAI2 from PLLI2S (344 / 7 = 49.142857 MHz -> 15.997 kHz exact) */
    pclk.PeriphClockSelection = RCC_PERIPHCLK_SAI2 | RCC_PERIPHCLK_PLLI2S;
    pclk.Sai2ClockSelection   = RCC_SAI2CLKSOURCE_PLLI2S;
    pclk.PLLI2S.PLLI2SN       = 344U;
    pclk.PLLI2S.PLLI2SQ       = 7U;
    pclk.PLLI2S.PLLI2SP       = RCC_PLLP_DIV2;
    pclk.PLLI2S.PLLI2SR       = 2U;
    pclk.PLLI2SDivQ           = 1U;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) {
        return false;
    }

    /* Stop any ongoing SAI2 activity */
    (void)HAL_SAI_DMAStop(&hsai_BlockB2);
    (void)HAL_SAI_DMAStop(&hsai_BlockA2);
    __HAL_SAI_DISABLE(&hsai_BlockB2);
    __HAL_SAI_DISABLE(&hsai_BlockA2);

    /* Reconfigure DMA2 streams from WORD (CubeMX default) to HALFWORD for 16-bit audio */
    (void)HAL_DMA_DeInit(&hdma_sai2_a);
    hdma_sai2_a.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_sai2_a.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_sai2_a.Init.Mode                = DMA_CIRCULAR;
    hdma_sai2_a.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&hdma_sai2_a) != HAL_OK) {
        return false;
    }

    (void)HAL_DMA_DeInit(&hdma_sai2_b);
    hdma_sai2_b.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_sai2_b.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_sai2_b.Init.Mode                = DMA_CIRCULAR;
    hdma_sai2_b.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&hdma_sai2_b) != HAL_OK) {
        return false;
    }

    /* Configure SAI2_Block_A: Master TX, 64-bit 4-slot TDM (Slots 0 & 2 -> AIF1DAC1) */
    hsai_BlockA2.Init.AudioMode      = SAI_MODEMASTER_TX;
    hsai_BlockA2.Init.Synchro        = SAI_ASYNCHRONOUS;
    hsai_BlockA2.Init.SynchroExt     = SAI_SYNCEXT_DISABLE;
    hsai_BlockA2.Init.OutputDrive    = SAI_OUTPUTDRIVE_ENABLE;
    hsai_BlockA2.Init.NoDivider      = SAI_MASTERDIVIDER_ENABLE;
    hsai_BlockA2.Init.FIFOThreshold  = SAI_FIFOTHRESHOLD_1QF;
    hsai_BlockA2.Init.AudioFrequency = SAI_AUDIO_FREQUENCY_16K;
    hsai_BlockA2.Init.Protocol       = SAI_FREE_PROTOCOL;
    hsai_BlockA2.Init.DataSize       = SAI_DATASIZE_16;
    hsai_BlockA2.Init.FirstBit       = SAI_FIRSTBIT_MSB;
    hsai_BlockA2.Init.ClockStrobing  = SAI_CLOCKSTROBING_RISINGEDGE;
    hsai_BlockA2.Init.MonoStereoMode = SAI_STEREOMODE;
    hsai_BlockA2.Init.CompandingMode = SAI_NOCOMPANDING;
    hsai_BlockA2.Init.TriState       = SAI_OUTPUT_NOTRELEASED;

    hsai_BlockA2.FrameInit.FrameLength       = 64U;
    hsai_BlockA2.FrameInit.ActiveFrameLength = 32U;
    hsai_BlockA2.FrameInit.FSDefinition      = SAI_FS_CHANNEL_IDENTIFICATION;
    hsai_BlockA2.FrameInit.FSPolarity        = SAI_FS_ACTIVE_LOW;
    hsai_BlockA2.FrameInit.FSOffset          = SAI_FS_BEFOREFIRSTBIT;

    hsai_BlockA2.SlotInit.FirstBitOffset = 0U;
    hsai_BlockA2.SlotInit.SlotSize       = SAI_SLOTSIZE_DATASIZE;
    hsai_BlockA2.SlotInit.SlotNumber     = 4U;
    hsai_BlockA2.SlotInit.SlotActive     = SAI_SLOTACTIVE_0 | SAI_SLOTACTIVE_2;

    if (HAL_SAI_Init(&hsai_BlockA2) != HAL_OK) {
        return false;
    }

    /* Configure SAI2_Block_B: Synchronous Slave RX (Slots 1&3 for DMIC2, Slots 0&2 for LineIn) */
    hsai_BlockB2.Init.AudioMode      = SAI_MODESLAVE_RX;
    hsai_BlockB2.Init.Synchro        = SAI_SYNCHRONOUS;
    hsai_BlockB2.Init.SynchroExt     = SAI_SYNCEXT_DISABLE;
    hsai_BlockB2.Init.OutputDrive    = SAI_OUTPUTDRIVE_DISABLE;
    hsai_BlockB2.Init.NoDivider      = SAI_MASTERDIVIDER_ENABLE;
    hsai_BlockB2.Init.FIFOThreshold  = SAI_FIFOTHRESHOLD_1QF;
    hsai_BlockB2.Init.AudioFrequency = SAI_AUDIO_FREQUENCY_16K;
    hsai_BlockB2.Init.Protocol       = SAI_FREE_PROTOCOL;
    hsai_BlockB2.Init.DataSize       = SAI_DATASIZE_16;
    hsai_BlockB2.Init.FirstBit       = SAI_FIRSTBIT_MSB;
    hsai_BlockB2.Init.ClockStrobing  = SAI_CLOCKSTROBING_RISINGEDGE;
    hsai_BlockB2.Init.MonoStereoMode = SAI_STEREOMODE;
    hsai_BlockB2.Init.CompandingMode = SAI_NOCOMPANDING;
    hsai_BlockB2.Init.TriState       = SAI_OUTPUT_NOTRELEASED;

    hsai_BlockB2.FrameInit = hsai_BlockA2.FrameInit;
    hsai_BlockB2.SlotInit.FirstBitOffset = 0U;
    hsai_BlockB2.SlotInit.SlotSize       = SAI_SLOTSIZE_DATASIZE;
    hsai_BlockB2.SlotInit.SlotNumber     = 4U;
    hsai_BlockB2.SlotInit.SlotActive     = (mic_src == AUDIO_MIC_DMIC)
                                         ? (SAI_SLOTACTIVE_1 | SAI_SLOTACTIVE_3)
                                         : (SAI_SLOTACTIVE_0 | SAI_SLOTACTIVE_2);

    if (HAL_SAI_Init(&hsai_BlockB2) != HAL_OK) {
        return false;
    }

    return true;
}

static bool configure_wm8994(AudioMicSource_t mic_src, uint8_t volume_pct)
{
    uint16_t chip_id = 0U;
    if (wm8994_read(0x0000U, &chip_id) != HAL_OK || chip_id != WM8994_CHIP_ID) {
        return false;
    }

    /* 1. Software Reset & Silicon Errata */
    if (wm8994_write(0x0000U, 0x0000U) != HAL_OK) {
        return false;
    }
    delay_rtos_or_hal(5U);
    (void)wm8994_write(0x0102U, 0x0003U);
    (void)wm8994_write(0x0817U, 0x0000U);
    (void)wm8994_write(0x0102U, 0x0000U);

    /* 2. Soft VMID startup & Bias */
    (void)wm8994_write(0x0039U, 0x006CU);
    (void)wm8994_write(0x0001U, 0x0003U);
    delay_rtos_or_hal(50U);

    /* 3. Enable HPOUT1L/R, SPKOUTL/R, MICB1, VMID, BIAS */
    (void)wm8994_write(0x0001U, 0x3313U);

    /* 4. Clocking: MCLK1 -> AIF1CLK, 16 kHz, 256*Fs */
    (void)wm8994_write(0x0208U, 0x000AU); /* AIF1DSPCLK_ENA | SYSDSPCLK_ENA */
    (void)wm8994_write(0x0200U, 0x0001U); /* AIF1CLK_ENA from MCLK1       */
    (void)wm8994_write(0x0210U, 0x0033U); /* 16 kHz, 256*Fs                 */

    /* 5. AIF1 Audio Format: I2S 16-bit, Slave */
    (void)wm8994_write(0x0300U, 0x4010U);
    (void)wm8994_write(0x0302U, 0x0000U);

    /* 6. Output Path (DAC1 -> HPOUT1 & SPKOUT) */
    (void)wm8994_write(0x0005U, 0x0303U); /* AIF1DAC1L/R & DAC1L/R          */
    (void)wm8994_write(0x0601U, 0x0001U); /* AIF1DAC1L -> DAC1L             */
    (void)wm8994_write(0x0602U, 0x0001U); /* AIF1DAC1R -> DAC1R             */
    (void)wm8994_write(0x0420U, 0x0000U); /* Unmute AIF1 DAC1               */
    (void)wm8994_write(0x0610U, 0x01C0U); /* DAC1L Digital Vol 0dB          */
    (void)wm8994_write(0x0611U, 0x01C0U); /* DAC1R Digital Vol 0dB          */

    (void)wm8994_write(0x0003U, 0x03F0U); /* SPKVOL + MIXOUTVOL + MIXOUT    */
    (void)wm8994_write(0x002DU, 0x0100U); /* DAC1L -> MIXOUTL               */
    (void)wm8994_write(0x002EU, 0x0100U); /* DAC1R -> MIXOUTR               */
    (void)wm8994_write(0x0036U, 0x0303U); /* DAC1/2 -> SPKMIXL/R unmuted    */
    (void)wm8994_write(0x0022U, 0x0000U); /* SPKMIXL 0dB                    */
    (void)wm8994_write(0x0023U, 0x0000U); /* SPKMIXR 0dB                    */
    (void)wm8994_write(0x0024U, 0x001BU); /* SPKOUTL/R mixers               */
    (void)wm8994_write(0x0025U, 0x0150U); /* Class D SPKOUT enabled         */

    /* Class W Headphone Charge Pump & DC Servo */
    (void)wm8994_write(0x0060U, 0x0022U);
    (void)wm8994_write(0x004CU, 0x9F25U);
    delay_rtos_or_hal(15U);
    (void)wm8994_write(0x0054U, 0x0033U); /* DC Servo startup               */
    delay_rtos_or_hal(20U);
    (void)wm8994_write(0x0060U, 0x00EEU); /* HPOUT1 clamps removed          */

    /* 7. Input Path (DMIC2 MEMS Mics or Line-In IN1L/R) */
    if (mic_src == AUDIO_MIC_DMIC) {
        (void)wm8994_write(0x0002U, 0x0033U); /* Thermal shutdown, analog IN off */
        (void)wm8994_write(0x0004U, 0x0C30U); /* AIF1ADC2L/R + DMIC2L/R          */
        (void)wm8994_write(0x0700U, 0x000EU); /* GPIO1 DRC2 signal detect        */
        (void)wm8994_write(0x0450U, 0x00DBU); /* AIF1 DRC2 enable                */
        (void)wm8994_write(0x0608U, 0x0002U); /* DMIC2L -> AIF1ADC2L             */
        (void)wm8994_write(0x0609U, 0x0002U); /* DMIC2R -> AIF1ADC2R             */
        (void)wm8994_write(0x0620U, 0x0002U); /* DMIC2 ADC HPF                   */
        (void)wm8994_write(0x0410U, 0x01E0U); /* ADC2L +12 dB gain for speech    */
        (void)wm8994_write(0x0411U, 0x01E0U); /* ADC2R +12 dB gain               */
    } else {
        (void)wm8994_write(0x0002U, 0x6330U); /* IN1L/R + MIXINL/R enabled       */
        (void)wm8994_write(0x0004U, 0x0303U); /* AIF1ADC1L/R + ADCL/R            */
        (void)wm8994_write(0x0028U, 0x0011U); /* IN1LN->IN1L, IN1RN->IN1R        */
        (void)wm8994_write(0x0029U, 0x0035U); /* IN1L->MIXINL unmuted +0dB       */
        (void)wm8994_write(0x002AU, 0x0035U); /* IN1R->MIXINR unmuted +0dB       */
        (void)wm8994_write(0x0018U, 0x010BU); /* IN1L PGA Vol                    */
        (void)wm8994_write(0x001AU, 0x010BU); /* IN1R PGA Vol                    */
        (void)wm8994_write(0x0606U, 0x0001U); /* ADC1L -> AIF1ADC1L              */
        (void)wm8994_write(0x0607U, 0x0001U); /* ADC1R -> AIF1ADC1R              */
        (void)wm8994_write(0x0400U, 0x01C0U); /* ADC1L 0dB                       */
        (void)wm8994_write(0x0401U, 0x01C0U); /* ADC1R 0dB                       */
    }

    BSP_Audio_SetVolume(volume_pct);
    return true;
}

static bool start_sai2_dma(void)
{
    memset(s_tx_dma_buf, 0, sizeof(s_tx_dma_buf));
    memset(s_rx_dma_buf, 0, sizeof(s_rx_dma_buf));
    SCB_CleanDCache_by_Addr((uint32_t *)s_tx_dma_buf, (int32_t)sizeof(s_tx_dma_buf));
    SCB_InvalidateDCache_by_Addr((uint32_t *)s_rx_dma_buf, (int32_t)sizeof(s_rx_dma_buf));

    /* Arm Synchronous Slave RX first, then start Master TX clocks */
    if (HAL_SAI_Receive_DMA(&hsai_BlockB2, (uint8_t *)s_rx_dma_buf, AUDIO_FULL_HALFWORDS) != HAL_OK) {
        return false;
    }
    if (HAL_SAI_Transmit_DMA(&hsai_BlockA2, (uint8_t *)s_tx_dma_buf, AUDIO_FULL_HALFWORDS) != HAL_OK) {
        (void)HAL_SAI_DMAStop(&hsai_BlockB2);
        return false;
    }
    return true;
}

bool BSP_Audio_Init(AudioMicSource_t mic_src, uint8_t volume_pct)
{
    s_mic_src = mic_src;
    s_decim_prev = 0;
    s_interp_prev = 0;

    if (!configure_sai2_clocks_and_dma(mic_src)) {
        s_codec_ok = false;
        return false;
    }

    s_codec_ok = configure_wm8994(mic_src, volume_pct);
    if (!s_codec_ok) {
        return false;
    }

    if (!start_sai2_dma()) {
        s_codec_ok = false;
        return false;
    }
    return true;
}

bool BSP_Audio_SetMicSource(AudioMicSource_t mic_src)
{
    s_mic_src = mic_src;
    if (!s_codec_ok) {
        return false;
    }
    if (!configure_sai2_clocks_and_dma(mic_src)) {
        return false;
    }
    if (!configure_wm8994(mic_src, 75U)) {
        return false;
    }
    return start_sai2_dma();
}

void BSP_Audio_SetVolume(uint8_t volume_pct)
{
    if (!s_codec_ok) {
        return;
    }
    if (volume_pct > 100U) {
        volume_pct = 100U;
    }

    if (volume_pct == 0U) {
        (void)wm8994_write(0x001CU, 0x0100U); /* HPOUT1L mute */
        (void)wm8994_write(0x001DU, 0x0100U);
        (void)wm8994_write(0x0026U, 0x0100U); /* SPKOUTL mute */
        (void)wm8994_write(0x0027U, 0x0100U);
    } else {
        /* WM8994 analog volume: 0..63 (0x3F = +6dB, 0x39 = 0dB, 0x20..0x3F usable) */
        uint16_t vol_code = (uint16_t)(0x18U + ((uint32_t)volume_pct * 39U) / 100U);
        if (vol_code > 0x3FU) {
            vol_code = 0x3FU;
        }
        uint16_t reg_val = (uint16_t)(0x0140U | vol_code); /* VU + unmute + vol */
        (void)wm8994_write(0x001CU, reg_val);
        (void)wm8994_write(0x001DU, reg_val);
        (void)wm8994_write(0x0026U, reg_val);
        (void)wm8994_write(0x0027U, reg_val);
    }
}

void BSP_Audio_RegisterTask(void *freertos_task_handle)
{
    s_audio_task = (TaskHandle_t)freertos_task_handle;
}

uint8_t BSP_Audio_ReadMicFrame8k(bool second_half, int16_t *out_8k_mono)
{
    int16_t *src = second_half ? &s_rx_dma_buf[AUDIO_HALF_HALFWORDS] : &s_rx_dma_buf[0];
    SCB_InvalidateDCache_by_Addr((uint32_t *)src, (int32_t)AUDIO_HALF_BYTES);

    int32_t peak = 0;
    /* 16 kHz stereo -> average L+R to mono, then simple 2-tap anti-alias decimate to 8 kHz */
    for (uint32_t i = 0; i < VOCODER_FRAME_SAMPLES; i++) {
        uint32_t idx0 = (i * 2U) * 2U;
        uint32_t idx1 = (i * 2U + 1U) * 2U;
        int32_t m0 = ((int32_t)src[idx0] + (int32_t)src[idx0 + 1U]) >> 1;
        int32_t m1 = ((int32_t)src[idx1] + (int32_t)src[idx1 + 1U]) >> 1;
        int32_t dec = (s_decim_prev + 2 * m0 + m1) >> 2;
        s_decim_prev = (int16_t)m1;

        if (dec > 32767)  { dec = 32767; }
        if (dec < -32768) { dec = -32768; }
        if (out_8k_mono != NULL) {
            out_8k_mono[i] = (int16_t)dec;
        }
        int32_t abs_v = (dec < 0) ? -dec : dec;
        if (abs_v > peak) {
            peak = abs_v;
        }
    }

    uint32_t pct = (uint32_t)((peak * 100L) / 24000L);
    return (pct > 100U) ? 100U : (uint8_t)pct;
}

uint8_t BSP_Audio_WriteSpkFrame8k(bool second_half, const int16_t *in_8k_mono)
{
    int16_t *dst = second_half ? &s_tx_dma_buf[AUDIO_HALF_HALFWORDS] : &s_tx_dma_buf[0];

    if (in_8k_mono == NULL) {
        memset(dst, 0, AUDIO_HALF_BYTES);
        SCB_CleanDCache_by_Addr((uint32_t *)dst, (int32_t)AUDIO_HALF_BYTES);
        return 0U;
    }

    int32_t peak = 0;
    for (uint32_t i = 0; i < VOCODER_FRAME_SAMPLES; i++) {
        int16_t cur = in_8k_mono[i];
        int16_t mid = (int16_t)(((int32_t)s_interp_prev + (int32_t)cur) >> 1);
        s_interp_prev = cur;

        uint32_t idx0 = (i * 2U) * 2U;
        uint32_t idx1 = (i * 2U + 1U) * 2U;
        dst[idx0]      = mid;
        dst[idx0 + 1U] = mid;
        dst[idx1]      = cur;
        dst[idx1 + 1U] = cur;

        int32_t abs_v = (cur < 0) ? -cur : cur;
        if (abs_v > peak) {
            peak = abs_v;
        }
    }

    SCB_CleanDCache_by_Addr((uint32_t *)dst, (int32_t)AUDIO_HALF_BYTES);
    uint32_t pct = (uint32_t)((peak * 100L) / 24000L);
    return (pct > 100U) ? 100U : (uint8_t)pct;
}

void BSP_Audio_OnRxHalfCplt(SAI_HandleTypeDef *hsai)
{
    if (hsai->Instance == SAI2_Block_B && s_audio_task != NULL) {
        BaseType_t woken = pdFALSE;
        xTaskNotifyFromISR(s_audio_task, AUDIO_EVT_RX_HALF, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void BSP_Audio_OnRxCplt(SAI_HandleTypeDef *hsai)
{
    if (hsai->Instance == SAI2_Block_B && s_audio_task != NULL) {
        BaseType_t woken = pdFALSE;
        xTaskNotifyFromISR(s_audio_task, AUDIO_EVT_RX_FULL, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void BSP_Audio_OnTxHalfCplt(SAI_HandleTypeDef *hsai)
{
    if (hsai->Instance == SAI2_Block_A && s_audio_task != NULL) {
        BaseType_t woken = pdFALSE;
        xTaskNotifyFromISR(s_audio_task, AUDIO_EVT_TX_HALF, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void BSP_Audio_OnTxCplt(SAI_HandleTypeDef *hsai)
{
    if (hsai->Instance == SAI2_Block_A && s_audio_task != NULL) {
        BaseType_t woken = pdFALSE;
        xTaskNotifyFromISR(s_audio_task, AUDIO_EVT_TX_FULL, eSetBits, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

void BSP_Audio_OnError(SAI_HandleTypeDef *hsai)
{
    (void)hsai;
}
