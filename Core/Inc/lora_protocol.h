/**
 * @file    lora_protocol.h
 * @brief   Structured Point-to-Point LoRa packet framing, hardware/software
 *          CRC-32 verification, ACK/Ping definitions, and voice burst packing.
 */

#ifndef __LORA_PROTOCOL_H
#define __LORA_PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define LORA_PKT_MAGIC          0xA5U
#define LORA_PKT_PROTO_VER      0x10U
#define LORA_PKT_FLAG_ACK_REQ   0x01U

#define LORA_PKT_HEADER_SIZE    8U
#define LORA_PKT_CRC_SIZE       4U
#define LORA_PKT_MAX_PAYLOAD    (255U - LORA_PKT_HEADER_SIZE - LORA_PKT_CRC_SIZE)
#define LORA_PKT_MAX_FRAME      (LORA_PKT_HEADER_SIZE + LORA_PKT_MAX_PAYLOAD + LORA_PKT_CRC_SIZE)

typedef enum {
    LORA_PKT_TEXT        = 0x01U,
    LORA_PKT_ACK         = 0x02U,
    LORA_PKT_VOICE_LPC   = 0x03U,
    LORA_PKT_VOICE_ADPCM = 0x04U,
    LORA_PKT_PING        = 0x05U,
    LORA_PKT_PONG        = 0x06U,
    LORA_PKT_VOICE_CODEC2 = 0x07U
} LoraPktType_t;

typedef struct {
    uint8_t  flags;
    uint8_t  type;
    uint8_t  src_id;
    uint8_t  dst_id;
    uint16_t seq;
    uint8_t  payload_len;
    uint8_t  payload[LORA_PKT_MAX_PAYLOAD];
} LoraFrame_t;

typedef uint32_t (*LoraCrc32Fn_t)(const uint8_t *data, size_t len);

/**
 * @brief Compute MPEG-2 CRC-32 (0x04C11DB7, init 0xFFFFFFFF) in software.
 */
uint32_t LoraProto_Crc32Sw(const uint8_t *data, size_t len);

/**
 * @brief Register hardware CRC callback (e.g. STM32 HAL_CRC_Calculate wrapper).
 */
void LoraProto_SetCrcFn(LoraCrc32Fn_t fn);

/**
 * @brief Serialize a LoraFrame_t into wire bytes with trailing CRC-32.
 * @return Total encoded byte count (0 on invalid input).
 */
uint8_t LoraProto_Encode(const LoraFrame_t *frame, uint8_t *out_wire, size_t out_cap);

/**
 * @brief Validate magic, length, and CRC-32, and unpack wire bytes into LoraFrame_t.
 */
bool LoraProto_Decode(const uint8_t *wire, uint8_t wire_len, LoraFrame_t *out_frame);

#ifdef __cplusplus
}
#endif

#endif /* __LORA_PROTOCOL_H */
