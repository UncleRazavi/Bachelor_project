/**
 * @file    vocoder.h
 * @brief   Real-time Speech Vocoder (2.8 kbps LPC-10) and IMA-ADPCM (32 kbps)
 *          for narrowband LoRa voice transmission @ 8 kHz (160 samples / 20 ms).
 */

#ifndef __VOCODER_H
#define __VOCODER_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "app_config.h"

#define VOCODER_LPC_ORDER           10U
#define VOCODER_LPC_FRAME_BYTES     7U   /* 56 bits / 20 ms = 2.8 kbps */
#define VOCODER_ADPCM_FRAME_BYTES   84U  /* 4B state + 80B nibbles = 33.6 kbps */
#define VOCODER_MAX_FRAME_BYTES     VOCODER_ADPCM_FRAME_BYTES

typedef struct {
    float   preemph_mem;
    float   history[40];
} Vocoder_LpcEncState_t;

typedef struct {
    float    lat_mem[VOCODER_LPC_ORDER];
    float    prev_k[VOCODER_LPC_ORDER];
    float    prev_gain;
    float    deemph_mem;
    float    pitch_phase;
    uint32_t rng_state;
} Vocoder_LpcDecState_t;

typedef struct {
    int16_t pred;
    uint8_t index;
} Vocoder_AdpcmState_t;

void Vocoder_LpcEncInit(Vocoder_LpcEncState_t *st);
void Vocoder_LpcDecInit(Vocoder_LpcDecState_t *st);
void Vocoder_AdpcmInit(Vocoder_AdpcmState_t *st);

/**
 * @brief Encode 160 samples (20 ms @ 8 kHz) into 7 bytes using 10th-order LPC vocoder.
 */
void Vocoder_LpcEncodeFrame(Vocoder_LpcEncState_t *st, const int16_t *pcm160, uint8_t *out7);

/**
 * @brief Decode 7 bytes into 160 samples (20 ms @ 8 kHz) using LPC lattice synthesis.
 */
void Vocoder_LpcDecodeFrame(Vocoder_LpcDecState_t *st, const uint8_t *in7, int16_t *pcm160);

/**
 * @brief Encode 160 samples (20 ms @ 8 kHz) into 84 bytes using IMA-ADPCM.
 */
void Vocoder_AdpcmEncodeFrame(Vocoder_AdpcmState_t *st, const int16_t *pcm160, uint8_t *out84);

/**
 * @brief Decode 84 bytes into 160 samples (20 ms @ 8 kHz) using IMA-ADPCM.
 */
void Vocoder_AdpcmDecodeFrame(const uint8_t *in84, int16_t *pcm160);

#ifdef __cplusplus
}
#endif

#endif /* __VOCODER_H */
