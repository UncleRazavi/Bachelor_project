/**
 * @file    sx1278.c
 * @brief   Semtech SX1278 / Ra-02 LoRa Transceiver driver using SPI2 DMA
 *          and EXTI2 (LORA_DIO0) interrupts.
 */

#include "sx1278.h"
#include "FreeRTOS.h"
#include "task.h"
#include "cmsis_os.h"
#include <string.h>

extern SPI_HandleTypeDef hspi2;

/* SX1278 Register Map */
#define REG_FIFO                    0x00U
#define REG_OP_MODE                 0x01U
#define REG_FRF_MSB                 0x06U
#define REG_FRF_MID                 0x07U
#define REG_FRF_LSB                 0x08U
#define REG_PA_CONFIG               0x09U
#define REG_OCP                     0x0BU
#define REG_LNA                     0x0CU
#define REG_FIFO_ADDR_PTR           0x0DU
#define REG_FIFO_TX_BASE_ADDR       0x0EU
#define REG_FIFO_RX_BASE_ADDR       0x0FU
#define REG_FIFO_RX_CURRENT_ADDR    0x10U
#define REG_IRQ_FLAGS_MASK          0x11U
#define REG_IRQ_FLAGS               0x12U
#define REG_RX_NB_BYTES             0x13U
#define REG_PKT_SNR_VALUE           0x19U
#define REG_PKT_RSSI_VALUE          0x1AU
#define REG_MODEM_CONFIG_1          0x1DU
#define REG_MODEM_CONFIG_2          0x1EU
#define REG_SYMB_TIMEOUT_LSB        0x1FU
#define REG_PREAMBLE_MSB            0x20U
#define REG_PREAMBLE_LSB            0x21U
#define REG_PAYLOAD_LENGTH          0x22U
#define REG_MODEM_CONFIG_3          0x26U
#define REG_DETECTION_OPTIMIZE      0x31U
#define REG_HIGH_BW_OPTIMIZE_1      0x36U
#define REG_DETECTION_THRESHOLD     0x37U
#define REG_SYNC_WORD               0x39U
#define REG_HIGH_BW_OPTIMIZE_2      0x3AU
#define REG_DIO_MAPPING_1           0x40U
#define REG_VERSION                 0x42U
#define REG_PA_DAC                  0x4DU

/* Operating modes */
#define MODE_LONG_RANGE_MODE        0x80U
#define MODE_LOW_FREQ_MODE_ON       0x08U
#define MODE_SLEEP                  0x00U
#define MODE_STDBY                  0x01U
#define MODE_TX                     0x03U
#define MODE_RX_CONTINUOUS          0x05U

/* IRQ flags */
#define IRQ_TX_DONE_MASK            0x08U
#define IRQ_PAYLOAD_CRC_ERROR_MASK  0x20U
#define IRQ_RX_DONE_MASK            0x40U

#define SX1278_EXPECTED_VERSION     0x12U

/* 32-byte aligned SPI DMA buffers (1 addr byte + 255 payload bytes = 256, pad to 288) */
static uint8_t s_spi_tx_buf[288] __attribute__((aligned(32)));
static uint8_t s_spi_rx_buf[288] __attribute__((aligned(32)));

static osSemaphoreId s_spi_sem = NULL;
static osSemaphoreDef(sx_spi_sem);
static osSemaphoreId s_tx_sem = NULL;
static osSemaphoreDef(sx_tx_sem);
static osMutexId s_spi_mutex = NULL;
static osMutexDef(sx_spi_mutex);

static volatile TaskHandle_t s_lora_task = NULL;
static volatile uint32_t     s_rx_notify_bit = (1UL << 0);
static volatile bool         s_in_tx_mode = false;
static volatile bool         s_spi_error = false;
static bool                  s_hw_present = false;
static RadioConfig_t         s_cfg;

static void cs_low(void)
{
    HAL_GPIO_WritePin(LORA_CS_GPIO_Port, LORA_CS_Pin, GPIO_PIN_RESET);
}

static void cs_high(void)
{
    HAL_GPIO_WritePin(LORA_CS_GPIO_Port, LORA_CS_Pin, GPIO_PIN_SET);
}

static void delay_ms(uint32_t ms)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        vTaskDelay(pdMS_TO_TICKS(ms));
    } else {
        HAL_Delay(ms);
    }
}

static bool spi_xfer(uint16_t len)
{
    if (len == 0U || len > sizeof(s_spi_tx_buf)) {
        return false;
    }

    uint32_t cache_len = ((uint32_t)len + 31U) & ~31U;
    bool rtos_running = (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) && (s_spi_sem != NULL);

    if (s_spi_mutex != NULL && rtos_running) {
        if (osMutexWait(s_spi_mutex, 100U) != osOK) {
            return false;
        }
    }

    s_spi_error = false;
    if (rtos_running) {
        /* Drain any stale semaphore token */
        while (osSemaphoreWait(s_spi_sem, 0U) == osOK) { }

        SCB_CleanDCache_by_Addr((uint32_t *)s_spi_tx_buf, (int32_t)cache_len);
        SCB_InvalidateDCache_by_Addr((uint32_t *)s_spi_rx_buf, (int32_t)cache_len);

        cs_low();
        if (HAL_SPI_TransmitReceive_DMA(&hspi2, s_spi_tx_buf, s_spi_rx_buf, len) != HAL_OK) {
            cs_high();
            if (s_spi_mutex != NULL) { (void)osMutexRelease(s_spi_mutex); }
            return false;
        }

        if (osSemaphoreWait(s_spi_sem, 50U) != osOK || s_spi_error) {
            (void)HAL_SPI_Abort(&hspi2);
            cs_high();
            if (s_spi_mutex != NULL) { (void)osMutexRelease(s_spi_mutex); }
            return false;
        }
        cs_high();
        SCB_InvalidateDCache_by_Addr((uint32_t *)s_spi_rx_buf, (int32_t)cache_len);
    } else {
        cs_low();
        HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(&hspi2, s_spi_tx_buf, s_spi_rx_buf, len, 50U);
        cs_high();
        if (st != HAL_OK) {
            return false;
        }
    }

    if (s_spi_mutex != NULL && rtos_running) {
        (void)osMutexRelease(s_spi_mutex);
    }
    return true;
}

static uint8_t reg_read(uint8_t addr)
{
    s_spi_tx_buf[0] = (uint8_t)(addr & 0x7FU);
    s_spi_tx_buf[1] = 0x00U;
    if (!spi_xfer(2U)) {
        return 0xFFU;
    }
    return s_spi_rx_buf[1];
}

static void reg_write(uint8_t addr, uint8_t val)
{
    s_spi_tx_buf[0] = (uint8_t)(addr | 0x80U);
    s_spi_tx_buf[1] = val;
    (void)spi_xfer(2U);
}

static void fifo_write(const uint8_t *data, uint8_t len)
{
    s_spi_tx_buf[0] = (uint8_t)(REG_FIFO | 0x80U);
    memcpy(&s_spi_tx_buf[1], data, len);
    (void)spi_xfer((uint16_t)len + 1U);
}

static void fifo_read(uint8_t *data, uint8_t len)
{
    s_spi_tx_buf[0] = (uint8_t)(REG_FIFO & 0x7FU);
    memset(&s_spi_tx_buf[1], 0, len);
    if (spi_xfer((uint16_t)len + 1U)) {
        memcpy(data, &s_spi_rx_buf[1], len);
    }
}

static uint8_t lf_bit_for_freq(uint32_t freq_hz)
{
    return (freq_hz <= 525000000UL) ? MODE_LOW_FREQ_MODE_ON : 0x00U;
}

static void set_mode(uint8_t mode)
{
    reg_write(REG_OP_MODE, (uint8_t)(MODE_LONG_RANGE_MODE | lf_bit_for_freq(s_cfg.freq_hz) | mode));
}

bool SX1278_Init(const RadioConfig_t *cfg)
{
    if (cfg == NULL) {
        return false;
    }
    s_cfg = *cfg;

    if (s_spi_sem == NULL) {
        s_spi_sem = osSemaphoreCreate(osSemaphore(sx_spi_sem), 1);
        (void)osSemaphoreWait(s_spi_sem, 0U);
    }
    if (s_tx_sem == NULL) {
        s_tx_sem = osSemaphoreCreate(osSemaphore(sx_tx_sem), 1);
        (void)osSemaphoreWait(s_tx_sem, 0U);
    }
    if (s_spi_mutex == NULL) {
        s_spi_mutex = osMutexCreate(osMutex(sx_spi_mutex));
    }

    cs_high();
    /* Hardware reset pulse on LORA_RST (PA15) */
    HAL_GPIO_WritePin(LORA_RST_GPIO_Port, LORA_RST_Pin, GPIO_PIN_RESET);
    delay_ms(10U);
    HAL_GPIO_WritePin(LORA_RST_GPIO_Port, LORA_RST_Pin, GPIO_PIN_SET);
    delay_ms(15U);

    /* Probe Silicon Version */
    uint8_t ver = reg_read(REG_VERSION);
    if (ver != SX1278_EXPECTED_VERSION) {
        s_hw_present = false;
        return false;
    }

    s_hw_present = true;
    if (!SX1278_ApplyConfig(cfg)) {
        return false;
    }

    return SX1278_StartRxContinuous();
}

bool SX1278_IsPresent(void)
{
    return s_hw_present;
}

bool SX1278_ApplyConfig(const RadioConfig_t *cfg)
{
    if (cfg == NULL) {
        return false;
    }
    s_cfg = *cfg;
    if (!s_hw_present) {
        return false;
    }

    /* Enter Sleep mode first so LongRangeMode bit can be latched safely */
    reg_write(REG_OP_MODE, (uint8_t)(MODE_LONG_RANGE_MODE | lf_bit_for_freq(s_cfg.freq_hz) | MODE_SLEEP));
    delay_ms(2U);
    set_mode(MODE_STDBY);

    /* Carrier Frequency: FRF = freq * 2^19 / 32e6 */
    uint64_t frf = ((uint64_t)s_cfg.freq_hz << 19) / 32000000ULL;
    reg_write(REG_FRF_MSB, (uint8_t)(frf >> 16));
    reg_write(REG_FRF_MID, (uint8_t)(frf >> 8));
    reg_write(REG_FRF_LSB, (uint8_t)(frf));

    /* FIFO Base Addresses */
    reg_write(REG_FIFO_TX_BASE_ADDR, 0x00U);
    reg_write(REG_FIFO_RX_BASE_ADDR, 0x00U);

    /* LNA Gain: G1 max + boost */
    reg_write(REG_LNA, 0x23U);

    /* Bandwidth encoding */
    uint8_t bw_bits = 0x70U; /* 125 kHz */
    if (s_cfg.bw_hz >= 500000UL)      { bw_bits = 0x90U; }
    else if (s_cfg.bw_hz >= 250000UL) { bw_bits = 0x80U; }
    else if (s_cfg.bw_hz >= 125000UL) { bw_bits = 0x70U; }
    else if (s_cfg.bw_hz >= 62500UL)  { bw_bits = 0x60U; }

    uint8_t cr = s_cfg.cr;
    if (cr < 5U) { cr = 5U; }
    if (cr > 8U) { cr = 8U; }
    uint8_t cr_bits = (uint8_t)((cr - 4U) << 1);

    uint8_t sf = s_cfg.sf;
    if (sf < 6U)  { sf = 6U; }
    if (sf > 12U) { sf = 12U; }

    /* LowDataRateOptimize when symbol duration Ts = (2^SF / BW) > 16 ms */
    uint32_t bw_khz = (s_cfg.bw_hz >= 1000UL) ? (s_cfg.bw_hz / 1000UL) : 125UL;
    uint32_t ts_ms = (1UL << sf) / bw_khz;
    uint8_t ldro = (ts_ms >= 16UL) ? 0x08U : 0x00U;

    reg_write(REG_MODEM_CONFIG_1, (uint8_t)(bw_bits | cr_bits | 0x00U));
    reg_write(REG_MODEM_CONFIG_2, (uint8_t)((sf << 4) | 0x04U | 0x00U)); /* RxPayloadCrcOn = 1 */
    reg_write(REG_MODEM_CONFIG_3, (uint8_t)(0x04U | ldro));              /* AgcAutoOn = 1      */
    reg_write(REG_SYMB_TIMEOUT_LSB, 0xFFU);

    if (sf == 6U) {
        reg_write(REG_DETECTION_OPTIMIZE, 0xC5U);
        reg_write(REG_DETECTION_THRESHOLD, 0x0CU);
    } else {
        reg_write(REG_DETECTION_OPTIMIZE, 0xC3U);
        reg_write(REG_DETECTION_THRESHOLD, 0x0AU);
    }

    /* SX1278 Errata: sensitivity optimization at 500 kHz LF */
    if (s_cfg.bw_hz >= 500000UL && s_cfg.freq_hz <= 525000000UL) {
        reg_write(REG_HIGH_BW_OPTIMIZE_1, 0x02U);
        reg_write(REG_HIGH_BW_OPTIMIZE_2, 0x7FU);
    } else {
        reg_write(REG_HIGH_BW_OPTIMIZE_1, 0x03U);
    }

    /* Preamble & SyncWord */
    reg_write(REG_PREAMBLE_MSB, 0x00U);
    reg_write(REG_PREAMBLE_LSB, LORA_DEFAULT_PREAMBLE);
    reg_write(REG_SYNC_WORD, LORA_DEFAULT_SYNC_WORD);

    /* TX Power via PA_BOOST (2..17 dBm) */
    int8_t pwr = s_cfg.tx_power_dbm;
    if (pwr < 2)  { pwr = 2; }
    if (pwr > 17) { pwr = 17; }
    reg_write(REG_PA_DAC, 0x84U);
    reg_write(REG_OCP, 0x2FU); /* OCP enabled, 120 mA */
    reg_write(REG_PA_CONFIG, (uint8_t)(0x80U | 0x70U | (uint8_t)(pwr - 2)));

    reg_write(REG_IRQ_FLAGS_MASK, 0x00U);
    reg_write(REG_IRQ_FLAGS, 0xFFU);
    return true;
}

void SX1278_RegisterTask(void *freertos_task_handle, uint32_t rx_notify_bit)
{
    s_lora_task = (TaskHandle_t)freertos_task_handle;
    s_rx_notify_bit = rx_notify_bit;
}

bool SX1278_StartRxContinuous(void)
{
    if (!s_hw_present) {
        return false;
    }
    s_in_tx_mode = false;
    set_mode(MODE_STDBY);
    reg_write(REG_IRQ_FLAGS, 0xFFU);
    reg_write(REG_FIFO_ADDR_PTR, 0x00U);
    reg_write(REG_DIO_MAPPING_1, 0x00U); /* DIO0 = RxDone */
    set_mode(MODE_RX_CONTINUOUS);
    return true;
}

bool SX1278_Transmit(const uint8_t *buf, uint8_t len, uint32_t timeout_ms)
{
    if (!s_hw_present || buf == NULL || len == 0U) {
        return false;
    }

    s_in_tx_mode = true;
    set_mode(MODE_STDBY);
    reg_write(REG_IRQ_FLAGS, 0xFFU);
    reg_write(REG_FIFO_ADDR_PTR, 0x00U);
    reg_write(REG_PAYLOAD_LENGTH, len);
    fifo_write(buf, len);

    if (s_tx_sem != NULL) {
        while (osSemaphoreWait(s_tx_sem, 0U) == osOK) { }
    }

    reg_write(REG_DIO_MAPPING_1, 0x40U); /* DIO0 = TxDone */
    set_mode(MODE_TX);

    bool ok = false;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && s_tx_sem != NULL) {
        if (osSemaphoreWait(s_tx_sem, timeout_ms) == osOK) {
            uint8_t irq = reg_read(REG_IRQ_FLAGS);
            ok = ((irq & IRQ_TX_DONE_MASK) != 0U);
        }
    } else {
        uint32_t start = HAL_GetTick();
        while ((HAL_GetTick() - start) < timeout_ms) {
            if ((reg_read(REG_IRQ_FLAGS) & IRQ_TX_DONE_MASK) != 0U) {
                ok = true;
                break;
            }
            HAL_Delay(1U);
        }
    }

    reg_write(REG_IRQ_FLAGS, 0xFFU);
    (void)SX1278_StartRxContinuous();
    return ok;
}

bool SX1278_ReadRxPacket(SX1278_Packet_t *pkt)
{
    if (!s_hw_present || pkt == NULL) {
        return false;
    }

    uint8_t irq = reg_read(REG_IRQ_FLAGS);
    if ((irq & IRQ_RX_DONE_MASK) == 0U) {
        return false;
    }

    bool crc_ok = ((irq & IRQ_PAYLOAD_CRC_ERROR_MASK) == 0U);
    uint8_t nb = reg_read(REG_RX_NB_BYTES);
    uint8_t cur_addr = reg_read(REG_FIFO_RX_CURRENT_ADDR);
    int8_t snr_raw = (int8_t)reg_read(REG_PKT_SNR_VALUE);
    uint8_t rssi_raw = reg_read(REG_PKT_RSSI_VALUE);

    if (crc_ok && nb > 0U) {
        reg_write(REG_FIFO_ADDR_PTR, cur_addr);
        fifo_read(pkt->data, nb);
    }

    /* Clear all IRQ flags */
    reg_write(REG_IRQ_FLAGS, 0xFFU);

    int8_t snr_db = (int8_t)(snr_raw / 4);
    int16_t rssi_base = (s_cfg.freq_hz <= 525000000UL) ? -164 : -157;
    int16_t rssi = (int16_t)(rssi_base + (int16_t)rssi_raw);
    if (snr_db < 0) {
        rssi = (int16_t)(rssi + snr_db);
    }

    pkt->length   = nb;
    pkt->snr_db   = snr_db;
    pkt->rssi_dbm = rssi;
    pkt->crc_ok   = crc_ok;
    return true;
}

void SX1278_OnDio0Exti(void)
{
    if (s_in_tx_mode) {
        if (s_tx_sem != NULL) {
            (void)osSemaphoreRelease(s_tx_sem);
        }
    } else {
        if (s_lora_task != NULL) {
            BaseType_t woken = pdFALSE;
            xTaskNotifyFromISR(s_lora_task, s_rx_notify_bit, eSetBits, &woken);
            portYIELD_FROM_ISR(woken);
        }
    }
}

void SX1278_OnSpiTxRxCplt(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI2 && s_spi_sem != NULL) {
        (void)osSemaphoreRelease(s_spi_sem);
    }
}

void SX1278_OnSpiError(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI2) {
        s_spi_error = true;
        if (s_spi_sem != NULL) {
            (void)osSemaphoreRelease(s_spi_sem);
        }
    }
}
