/**
 * @file    voice_codec.c
 * @brief   Adapter for the upstream Codec2 2400 bit/s implementation.
 */

#include "voice_codec.h"
#include "codec2/codec2.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(short) == sizeof(int16_t), "Codec2 requires 16-bit PCM samples");

void *codec2_malloc(size_t size)
{
    return malloc(size);
}

void *codec2_calloc(size_t count, size_t size)
{
    return calloc(count, size);
}

void codec2_free(void *ptr)
{
    free(ptr);
}

bool VoiceCodec_Init(VoiceCodec_t *codec)
{
    if (codec == NULL) {
        return false;
    }

    codec->state = codec2_create(CODEC2_MODE_2400);
    if (codec->state == NULL) {
        return false;
    }

    if (codec2_samples_per_frame(codec->state) != (int)VOICE_CODEC2_SAMPLES_PER_FRAME ||
        codec2_bits_per_frame(codec->state) != 48 ||
        codec2_bytes_per_frame(codec->state) != (int)VOICE_CODEC2_FRAME_BYTES) {
        codec2_destroy(codec->state);
        codec->state = NULL;
        return false;
    }

    return true;
}

void VoiceCodec_Deinit(VoiceCodec_t *codec)
{
    if (codec != NULL && codec->state != NULL) {
        codec2_destroy(codec->state);
        codec->state = NULL;
    }
}

bool VoiceCodec_EncodeFrame(VoiceCodec_t *codec,
                            const int16_t pcm[VOICE_CODEC2_SAMPLES_PER_FRAME],
                            uint8_t encoded[VOICE_CODEC2_FRAME_BYTES])
{
    if (codec == NULL || codec->state == NULL || pcm == NULL || encoded == NULL) {
        return false;
    }

    codec2_encode(codec->state, encoded, (short *)pcm);
    return true;
}

bool VoiceCodec_DecodeFrame(VoiceCodec_t *codec,
                            const uint8_t encoded[VOICE_CODEC2_FRAME_BYTES],
                            int16_t pcm[VOICE_CODEC2_SAMPLES_PER_FRAME])
{
    if (codec == NULL || codec->state == NULL || encoded == NULL || pcm == NULL) {
        return false;
    }

    codec2_decode(codec->state, (short *)pcm, encoded);
    return true;
}
