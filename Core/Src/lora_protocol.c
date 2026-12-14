/**
 * @file    lora_protocol.c
 * @brief   Structured Point-to-Point LoRa framing and CRC-32 integrity check.
 */

#include "lora_protocol.h"
#include <string.h>

static LoraCrc32Fn_t s_crc_fn = NULL;

uint32_t LoraProto_Crc32Sw(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < len; i++) {
        crc ^= ((uint32_t)data[i] << 24);
        for (uint8_t b = 0; b < 8U; b++) {
            if (crc & 0x80000000UL) {
                crc = (crc << 1) ^ 0x04C11DB7UL;
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

void LoraProto_SetCrcFn(LoraCrc32Fn_t fn)
{
    s_crc_fn = fn;
}

static uint32_t compute_crc32(const uint8_t *data, size_t len)
{
    if (s_crc_fn != NULL) {
        return s_crc_fn(data, len);
    }
    return LoraProto_Crc32Sw(data, len);
}

uint8_t LoraProto_Encode(const LoraFrame_t *frame, uint8_t *out_wire, size_t out_cap)
{
    if (frame == NULL || out_wire == NULL ||
        frame->payload_len > LORA_PKT_MAX_PAYLOAD ||
        (frame->payload_len > 0U && frame->payload == NULL)) {
        return 0U;
    }

    size_t body_len = LORA_PKT_HEADER_SIZE + (size_t)frame->payload_len;
    size_t total_len = body_len + LORA_PKT_CRC_SIZE;
    if (total_len > out_cap || total_len > LORA_PKT_MAX_FRAME) {
        return 0U;
    }

    out_wire[0] = LORA_PKT_MAGIC;
    out_wire[1] = (uint8_t)(LORA_PKT_PROTO_VER | (frame->flags & 0x0FU));
    out_wire[2] = frame->type;
    out_wire[3] = frame->src_id;
    out_wire[4] = frame->dst_id;
    out_wire[5] = (uint8_t)(frame->seq & 0xFFU);
    out_wire[6] = (uint8_t)((frame->seq >> 8) & 0xFFU);
    out_wire[7] = frame->payload_len;

    if (frame->payload_len > 0U) {
        memcpy(&out_wire[LORA_PKT_HEADER_SIZE], frame->payload, frame->payload_len);
    }

    uint32_t crc = compute_crc32(out_wire, body_len);
    out_wire[body_len + 0U] = (uint8_t)(crc & 0xFFU);
    out_wire[body_len + 1U] = (uint8_t)((crc >> 8) & 0xFFU);
    out_wire[body_len + 2U] = (uint8_t)((crc >> 16) & 0xFFU);
    out_wire[body_len + 3U] = (uint8_t)((crc >> 24) & 0xFFU);

    return (uint8_t)total_len;
}

bool LoraProto_Decode(const uint8_t *wire, uint8_t wire_len, LoraFrame_t *out_frame)
{
    if (wire == NULL || out_frame == NULL) {
        return false;
    }
    if (wire_len < (LORA_PKT_HEADER_SIZE + LORA_PKT_CRC_SIZE)) {
        return false;
    }
    if (wire[0] != LORA_PKT_MAGIC || (wire[1] & 0xF0U) != LORA_PKT_PROTO_VER) {
        return false;
    }

    uint8_t plen = wire[7];
    if (plen > LORA_PKT_MAX_PAYLOAD) {
        return false;
    }
    size_t body_len = LORA_PKT_HEADER_SIZE + (size_t)plen;
    if ((size_t)wire_len != body_len + LORA_PKT_CRC_SIZE) {
        return false;
    }

    uint32_t rx_crc = (uint32_t)wire[body_len + 0U]
                    | ((uint32_t)wire[body_len + 1U] << 8)
                    | ((uint32_t)wire[body_len + 2U] << 16)
                    | ((uint32_t)wire[body_len + 3U] << 24);
    uint32_t calc_crc = compute_crc32(wire, body_len);
    if (rx_crc != calc_crc) {
        return false;
    }

    out_frame->flags       = (uint8_t)(wire[1] & 0x0FU);
    out_frame->type        = wire[2];
    out_frame->src_id      = wire[3];
    out_frame->dst_id      = wire[4];
    out_frame->seq         = (uint16_t)wire[5] | ((uint16_t)wire[6] << 8);
    out_frame->payload_len = plen;
    if (plen > 0U) {
        memcpy(out_frame->payload, &wire[LORA_PKT_HEADER_SIZE], plen);
    }
    return true;
}
