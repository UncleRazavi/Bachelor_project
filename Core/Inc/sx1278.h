/**
 * @file    sx1278.h
 * @brief   Semtech SX1278 / Ra-02 LoRa Transceiver driver using SPI2 DMA and
 *          LORA_DIO0 EXTI interrupt notifications.
 */

#ifndef __SX1278_H
#define __SX1278_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "app_config.h"

#define SX1278_MAX_PAYLOAD 255U

typedef struct {
    uint8_t data[SX1278_MAX_PAYLOAD];
    uint8_t length;
    int16_t rssi_dbm;
    int8_t  snr_db;
    bool    crc_ok;
} SX1278_Packet_t;

bool SX1278_Init(const RadioConfig_t *cfg);
bool SX1278_IsPresent(void);
bool SX1278_ApplyConfig(const RadioConfig_t *cfg);

void SX1278_RegisterTask(void *freertos_task_handle, uint32_t rx_notify_bit);
bool SX1278_StartRxContinuous(void);
bool SX1278_Transmit(const uint8_t *buf, uint8_t len, uint32_t timeout_ms);
bool SX1278_ReadRxPacket(SX1278_Packet_t *pkt);

/* HAL Callback Hooks */
void SX1278_OnDio0Exti(void);
void SX1278_OnSpiTxRxCplt(SPI_HandleTypeDef *hspi);
void SX1278_OnSpiError(SPI_HandleTypeDef *hspi);

#ifdef __cplusplus
}
#endif

#endif /* __SX1278_H */
