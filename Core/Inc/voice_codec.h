/**
 * @file    voice_codec.h
 * @brief   Codec2 2400 bit/s frame adapter for 8 kHz mono PCM.
 */

#ifndef __VOICE_CODEC_H
#define __VOICE_CODEC_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define VOICE_CODEC2_SAMPLES_PER_FRAME 160U
#define VOICE_CODEC2_FRAME_BYTES       6U

struct CODEC2;

typedef struct {
    struct CODEC2 *state;
} VoiceCodec_t;

bool VoiceCodec_Init(VoiceCodec_t *codec);
void VoiceCodec_Deinit(VoiceCodec_t *codec);
bool VoiceCodec_EncodeFrame(VoiceCodec_t *codec,
                            const int16_t pcm[VOICE_CODEC2_SAMPLES_PER_FRAME],
                            uint8_t encoded[VOICE_CODEC2_FRAME_BYTES]);
bool VoiceCodec_DecodeFrame(VoiceCodec_t *codec,
                            const uint8_t encoded[VOICE_CODEC2_FRAME_BYTES],
                            int16_t pcm[VOICE_CODEC2_SAMPLES_PER_FRAME]);

#ifdef __cplusplus
}
#endif

#endif
