/**
 * @file    app_config.h
 * @brief   Central configuration and shared system state definitions for the
 *          STM32F746G-DISCO LoRa Real-Time Voice & Text Transceiver.
 */

#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* -------------------------------------------------------------------------- */
/* Hardware Memory Map (STM32F746G-DISCO External 16-bit SDRAM: 8 MB)          */
/* -------------------------------------------------------------------------- */
#define SDRAM_DEVICE_ADDR          ((uint32_t)0xC0000000U)
#define SDRAM_DEVICE_SIZE          ((uint32_t)0x00800000U)  /* 8 MB usable */

#define LCD_WIDTH                  480U
#define LCD_HEIGHT                 272U
#define LCD_FB_BYTES               (LCD_WIDTH * LCD_HEIGHT * 2U) /* RGB565 */

#define LCD_FB_FRONT_ADDR          ((uint32_t)0xC0000000U)
#define LCD_FB_BACK_ADDR           ((uint32_t)0xC0080000U)

/* -------------------------------------------------------------------------- */
/* LoRa SX1278 / Ra-02 Default Radio Parameters (433 MHz ISM Band)            */
/* -------------------------------------------------------------------------- */
#define LORA_DEFAULT_FREQ_HZ       433000000UL
#define LORA_DEFAULT_SF            7U       /* SF7: good range + real-time voice */
#define LORA_DEFAULT_BW_HZ         250000UL /* 250 kHz bandwidth                 */
#define LORA_DEFAULT_CR            5U       /* Coding rate 4/5 (5..8 -> 4/5..4/8)*/
#define LORA_DEFAULT_TX_POWER_DBM  17       /* +17 dBm via PA_BOOST              */
#define LORA_DEFAULT_PREAMBLE      8U
#define LORA_DEFAULT_SYNC_WORD     0x12U    /* Private network sync word         */

#define LORA_DEFAULT_NODE_ID       1U
#define LORA_DEFAULT_PEER_ID       2U

/* -------------------------------------------------------------------------- */
/* Audio & Vocoder Parameters                                                 */
/* -------------------------------------------------------------------------- */
#define AUDIO_SAI_SAMPLE_RATE_HZ   16000U   /* WM8994 + SAI2 runs at 16 kHz      */
#define AUDIO_VOCODER_RATE_HZ      8000U    /* Vocoder operates at 8 kHz         */
#define VOCODER_FRAME_SAMPLES      160U     /* 20 ms @ 8 kHz                     */
#define AUDIO_DMA_FRAME_SAMPLES    320U     /* 20 ms @ 16 kHz (stereo pairs)     */
#define AUDIO_FRAMES_PER_PKT_CODEC2 4U      /* 80 ms speech -> 24 B at 2400 bps   */
#define AUDIO_FRAMES_PER_PKT_LPC   4U       /* 80 ms speech -> 28 B payload      */
#define AUDIO_FRAMES_PER_PKT_ADPCM 2U       /* 40 ms speech -> 168 B payload     */

/* -------------------------------------------------------------------------- */
/* Messaging & UI Limits                                                      */
/* -------------------------------------------------------------------------- */
#define CHAT_MAX_TEXT_LEN          96U
#define CHAT_HISTORY_COUNT         12U

typedef enum {
    VOCODER_MODE_LPC10 = 0,  /* ~2.8 kbps parametric LPC-10 vocoder */
    VOCODER_MODE_ADPCM = 1,  /* 32 kbps IMA-ADPCM waveform codec    */
    VOCODER_MODE_CODEC2_2400 = 2
} VocoderMode_t;

typedef enum {
    AUDIO_MIC_DMIC = 0,      /* Onboard MP34DT01 digital MEMS mics  */
    AUDIO_MIC_LINEIN = 1     /* Analog Line-In jack (CN12)          */
} AudioMicSource_t;

typedef enum {
    MSG_STATUS_RX = 0,
    MSG_STATUS_SENDING,
    MSG_STATUS_DELIVERED,
    MSG_STATUS_FAILED
} ChatMsgStatus_t;

typedef struct {
    uint8_t         sender_id;
    uint16_t        seq;
    ChatMsgStatus_t status;
    int16_t         rssi_dbm;
    int8_t          snr_db;
    uint32_t        timestamp_s;
    char            text[CHAT_MAX_TEXT_LEN + 1U];
} ChatMessage_t;

typedef struct {
    uint32_t freq_hz;
    uint8_t  sf;
    uint32_t bw_hz;
    uint8_t  cr;
    int8_t   tx_power_dbm;
    uint8_t  node_id;
    uint8_t  peer_id;
} RadioConfig_t;

typedef struct {
    bool             lora_hw_present;
    bool             audio_hw_present;
    bool             codec2_ready;
    bool             touch_hw_present;
    bool             sdram_ok;
    bool             sd_card_present;

    bool             ptt_active;
    bool             ptt_latched;
    bool             loopback_enabled;
    VocoderMode_t    vocoder_mode;
    AudioMicSource_t mic_source;
    uint8_t          speaker_volume;   /* 0..100 */
    uint8_t          mic_level_pct;    /* 0..100 live meter */
    uint8_t          spk_level_pct;    /* 0..100 live meter */

    int16_t          last_rssi_dbm;
    int8_t           last_snr_db;
    uint32_t         last_rx_tick;
    uint32_t         last_ping_rtt_ms;

    uint32_t         tx_packets;
    uint32_t         rx_packets;
    uint32_t         tx_voice_packets;
    uint32_t         rx_voice_packets;
    uint32_t         rx_voice_drops;
    uint32_t         ack_received;
    uint32_t         tx_retries;
    uint32_t         crc_errors;
} SystemStatus_t;

#ifdef __cplusplus
}
#endif

#endif /* __APP_CONFIG_H */
