/**
 * @file    vocoder.c
 * @brief   Real-time 2.8 kbps LPC-10 Vocoder and 32 kbps IMA-ADPCM Speech Codec.
 */

#include "vocoder.h"
#include <math.h>
#include <string.h>

#define LPC_ANA_LEN         200U
#define LPC_HIST_LEN        40U
#define LPC_MIN_PITCH       20U
#define LPC_MAX_PITCH       120U
#define LPC_PREEMPH_ALPHA   0.9375f
#define LPC_DEEMPH_ALPHA    0.88f

/* Bitstream helper for 56-bit LPC-10 frame */
static void put_bits(uint8_t *buf, uint32_t *bit_pos, uint32_t val, uint32_t nbits)
{
    for (uint32_t i = 0; i < nbits; i++) {
        uint32_t p = *bit_pos;
        if ((val >> i) & 1U) {
            buf[p >> 3] |= (uint8_t)(1U << (p & 7U));
        }
        (*bit_pos)++;
    }
}

static uint32_t get_bits(const uint8_t *buf, uint32_t *bit_pos, uint32_t nbits)
{
    uint32_t val = 0U;
    for (uint32_t i = 0; i < nbits; i++) {
        uint32_t p = *bit_pos;
        if ((buf[p >> 3] >> (p & 7U)) & 1U) {
            val |= (1UL << i);
        }
        (*bit_pos)++;
    }
    return val;
}

static float clampf(float x, float lo, float hi)
{
    if (x < lo) { return lo; }
    if (x > hi) { return hi; }
    return x;
}

static uint32_t quantize_scalar(float x, float lo, float hi, uint32_t bits)
{
    uint32_t levels = (1UL << bits) - 1UL;
    float norm = (clampf(x, lo, hi) - lo) / (hi - lo);
    uint32_t q = (uint32_t)(norm * (float)levels + 0.5f);
    return (q > levels) ? levels : q;
}

static float dequantize_scalar(uint32_t q, float lo, float hi, uint32_t bits)
{
    uint32_t levels = (1UL << bits) - 1UL;
    return lo + ((float)q / (float)levels) * (hi - lo);
}

void Vocoder_LpcEncInit(Vocoder_LpcEncState_t *st)
{
    if (st != NULL) {
        memset(st, 0, sizeof(*st));
    }
}

void Vocoder_LpcDecInit(Vocoder_LpcDecState_t *st)
{
    if (st != NULL) {
        memset(st, 0, sizeof(*st));
        st->rng_state = 0x13572468UL;
    }
}

void Vocoder_LpcEncodeFrame(Vocoder_LpcEncState_t *st, const int16_t *pcm160, uint8_t *out7)
{
    float ana[LPC_ANA_LEN];
    float win[LPC_ANA_LEN];
    float r[VOCODER_LPC_ORDER + 1U];
    float a[VOCODER_LPC_ORDER + 1U];
    float a_prev[VOCODER_LPC_ORDER + 1U];
    float k[VOCODER_LPC_ORDER];

    memset(out7, 0, VOCODER_LPC_FRAME_BYTES);

    /* Copy lookback history */
    for (uint32_t i = 0; i < LPC_HIST_LEN; i++) {
        ana[i] = st->history[i];
    }

    /* Pre-emphasize incoming 160 samples */
    double frame_energy = 0.0;
    uint32_t zcr = 0U;
    float prev_raw = st->preemph_mem;
    for (uint32_t i = 0; i < VOCODER_FRAME_SAMPLES; i++) {
        float s = (float)pcm160[i];
        float pe = s - LPC_PREEMPH_ALPHA * prev_raw;
        if ((i > 0U) && ((s >= 0.0f) != (prev_raw >= 0.0f))) {
            zcr++;
        }
        prev_raw = s;
        ana[LPC_HIST_LEN + i] = pe;
        frame_energy += (double)(s * s);
    }
    st->preemph_mem = prev_raw;

    /* Update history tail for next frame */
    for (uint32_t i = 0; i < LPC_HIST_LEN; i++) {
        st->history[i] = ana[VOCODER_FRAME_SAMPLES + i];
    }

    float raw_rms = sqrtf((float)(frame_energy / (double)VOCODER_FRAME_SAMPLES));
    if (raw_rms < 40.0f) {
        /* Silence frame: all zeros */
        return;
    }

    /* Hamming window */
    for (uint32_t i = 0; i < LPC_ANA_LEN; i++) {
        float w = 0.54f - 0.46f * cosf(6.2831853f * (float)i / (float)(LPC_ANA_LEN - 1U));
        win[i] = ana[i] * w;
    }

    /* Autocorrelation R[0..P] */
    for (uint32_t lag = 0; lag <= VOCODER_LPC_ORDER; lag++) {
        double sum = 0.0;
        for (uint32_t i = lag; i < LPC_ANA_LEN; i++) {
            sum += (double)win[i] * (double)win[i - lag];
        }
        r[lag] = (float)sum;
    }
    r[0] *= 1.0005f; /* White-noise floor stabilization */
    if (r[0] < 1.0f) {
        return;
    }

    /* Levinson-Durbin Recursion */
    memset(a, 0, sizeof(a));
    memset(a_prev, 0, sizeof(a_prev));
    memset(k, 0, sizeof(k));
    float err = r[0];

    for (uint32_t m = 1U; m <= VOCODER_LPC_ORDER; m++) {
        float acc = r[m];
        for (uint32_t j = 1U; j < m; j++) {
            acc -= a_prev[j] * r[m - j];
        }
        float km = clampf(acc / err, -0.985f, 0.985f);
        k[m - 1U] = km;
        a[m] = km;
        for (uint32_t j = 1U; j < m; j++) {
            a[j] = a_prev[j] - km * a_prev[m - j];
        }
        err *= (1.0f - km * km);
        if (err < 1e-3f) {
            err = 1e-3f;
        }
        memcpy(a_prev, a, sizeof(a));
    }

    /* Residual RMS gain -> 5-bit log scale */
    float res_rms = sqrtf(err / (float)VOCODER_FRAME_SAMPLES) * 1.6f;
    float log_gain = log2f(clampf(res_rms, 8.0f, 16384.0f) / 8.0f); /* 0..11 */
    uint32_t gain_q = quantize_scalar(log_gain, 0.0f, 11.0f, 5U);
    if (gain_q == 0U) {
        gain_q = 1U;
    }

    /* Normalized autocorrelation pitch & voicing detection over [20..120] */
    float best_corr = 0.0f;
    uint32_t best_lag = 0U;
    float corr_table[LPC_MAX_PITCH + 1U];
    memset(corr_table, 0, sizeof(corr_table));

    for (uint32_t lag = LPC_MIN_PITCH; lag <= LPC_MAX_PITCH; lag++) {
        double num = 0.0, e0 = 0.0, e1 = 0.0;
        for (uint32_t i = lag; i < LPC_ANA_LEN; i++) {
            float x0 = ana[i];
            float x1 = ana[i - lag];
            num += (double)x0 * (double)x1;
            e0  += (double)x0 * (double)x0;
            e1  += (double)x1 * (double)x1;
        }
        double denom = sqrt(e0 * e1);
        float c = (denom > 1.0) ? (float)(num / denom) : 0.0f;
        corr_table[lag] = c;
        if (c > best_corr) {
            best_corr = c;
            best_lag = lag;
        }
    }

    /* Sub-harmonic check to suppress octave doubling */
    if (best_lag >= LPC_MIN_PITCH * 2U) {
        uint32_t half_lag = best_lag / 2U;
        for (int32_t d = -2; d <= 2; d++) {
            uint32_t cand = (uint32_t)((int32_t)half_lag + d);
            if (cand >= LPC_MIN_PITCH && cand <= LPC_MAX_PITCH &&
                corr_table[cand] >= 0.85f * best_corr) {
                best_lag = cand;
                best_corr = corr_table[cand];
                break;
            }
        }
    }

    float zcr_ratio = (float)zcr / (float)VOCODER_FRAME_SAMPLES;
    uint32_t pitch_q = (best_corr > 0.42f && zcr_ratio < 0.45f) ? best_lag : 0U;

    /* Pack 56 bits: pitch(7) + gain(5) + LAR[0..1](6b) + LAR[2..9](4b) */
    uint32_t bp = 0U;
    put_bits(out7, &bp, pitch_q, 7U);
    put_bits(out7, &bp, gain_q,  5U);

    for (uint32_t i = 0; i < VOCODER_LPC_ORDER; i++) {
        float ki = clampf(k[i], -0.985f, 0.985f);
        float lar = logf((1.0f + ki) / (1.0f - ki));
        if (i < 2U) {
            put_bits(out7, &bp, quantize_scalar(lar, -3.8f, 3.8f, 6U), 6U);
        } else if (i < 6U) {
            put_bits(out7, &bp, quantize_scalar(lar, -2.8f, 2.8f, 4U), 4U);
        } else {
            put_bits(out7, &bp, quantize_scalar(lar, -2.2f, 2.2f, 4U), 4U);
        }
    }
}

void Vocoder_LpcDecodeFrame(Vocoder_LpcDecState_t *st, const uint8_t *in7, int16_t *pcm160)
{
    uint32_t bp = 0U;
    uint32_t pitch_q = get_bits(in7, &bp, 7U);
    uint32_t gain_q  = get_bits(in7, &bp, 5U);

    float k_target[VOCODER_LPC_ORDER];
    for (uint32_t i = 0; i < VOCODER_LPC_ORDER; i++) {
        float lar;
        if (i < 2U) {
            lar = dequantize_scalar(get_bits(in7, &bp, 6U), -3.8f, 3.8f, 6U);
        } else if (i < 6U) {
            lar = dequantize_scalar(get_bits(in7, &bp, 4U), -2.8f, 2.8f, 4U);
        } else {
            lar = dequantize_scalar(get_bits(in7, &bp, 4U), -2.2f, 2.2f, 4U);
        }
        float e = expf(lar);
        k_target[i] = clampf((e - 1.0f) / (e + 1.0f), -0.985f, 0.985f);
    }

    float gain_target = 0.0f;
    if (gain_q > 0U) {
        float log_g = dequantize_scalar(gain_q, 0.0f, 11.0f, 5U);
        gain_target = 8.0f * powf(2.0f, log_g);
    }

    bool voiced = (pitch_q >= LPC_MIN_PITCH && pitch_q <= LPC_MAX_PITCH);
    float pitch_period = voiced ? (float)pitch_q : 0.0f;

    /* Synthesize 160 samples with parameter interpolation over first 80 samples */
    for (uint32_t n = 0; n < VOCODER_FRAME_SAMPLES; n++) {
        float alpha = (n < 80U) ? ((float)(n + 1U) / 80.0f) : 1.0f;
        float gain = st->prev_gain + alpha * (gain_target - st->prev_gain);

        float k_cur[VOCODER_LPC_ORDER];
        for (uint32_t m = 0; m < VOCODER_LPC_ORDER; m++) {
            k_cur[m] = st->prev_k[m] + alpha * (k_target[m] - st->prev_k[m]);
        }

        /* Xorshift32 white noise in [-1.732, +1.732] (unit variance) */
        uint32_t r = st->rng_state;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        st->rng_state = r;
        float noise = (((float)(r & 0xFFFFU) / 32768.0f) - 1.0f) * 1.732f;

        float exc;
        if (gain < 1e-3f) {
            exc = 0.0f;
        } else if (voiced) {
            /* Glottal-shaped pulse train normalized to ~unit RMS + 10% breath noise */
            st->pitch_phase += 1.0f;
            if (st->pitch_phase >= pitch_period) {
                st->pitch_phase -= pitch_period;
            }
            float pulse = 0.0f;
            if (st->pitch_phase < 3.0f) {
                /* 3-sample smooth impulse conserving unit energy per period */
                float w = (st->pitch_phase < 1.0f) ? 0.65f :
                          (st->pitch_phase < 2.0f) ? 0.90f : 0.45f;
                pulse = w * sqrtf(pitch_period / 1.425f);
            }
            exc = gain * (0.90f * pulse + 0.10f * noise);
        } else {
            exc = gain * noise;
        }

        /* 10-stage stable all-pole lattice synthesis */
        float f = exc;
        for (int32_t m = (int32_t)VOCODER_LPC_ORDER - 1; m >= 0; m--) {
            f += k_cur[m] * st->lat_mem[m];
            if (m + 1 < (int32_t)VOCODER_LPC_ORDER) {
                st->lat_mem[m + 1] = st->lat_mem[m] - k_cur[m] * f;
            }
        }
        st->lat_mem[0] = f;

        /* De-emphasis and soft clip */
        float y = f + LPC_DEEMPH_ALPHA * st->deemph_mem;
        st->deemph_mem = y;
        if (y > 32767.0f)  { y = 32767.0f; }
        if (y < -32768.0f) { y = -32768.0f; }
        pcm160[n] = (int16_t)y;
    }

    st->prev_gain = gain_target;
    memcpy(st->prev_k, k_target, sizeof(k_target));
}

/* -------------------------------------------------------------------------- */
/* IMA-ADPCM 4-bit Waveform Speech Codec                                      */
/* -------------------------------------------------------------------------- */
static const int8_t s_adpcm_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static const uint16_t s_adpcm_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

void Vocoder_AdpcmInit(Vocoder_AdpcmState_t *st)
{
    if (st != NULL) {
        st->pred = 0;
        st->index = 0U;
    }
}

void Vocoder_AdpcmEncodeFrame(Vocoder_AdpcmState_t *st, const int16_t *pcm160, uint8_t *out84)
{
    int32_t pred = st->pred;
    int32_t idx  = st->index;

    /* 4-byte state header makes every packet independently decodable */
    out84[0] = (uint8_t)(pred & 0xFF);
    out84[1] = (uint8_t)((pred >> 8) & 0xFF);
    out84[2] = (uint8_t)idx;
    out84[3] = 0U;

    uint8_t *nib = &out84[4];
    for (uint32_t i = 0; i < VOCODER_FRAME_SAMPLES; i++) {
        int32_t step = (int32_t)s_adpcm_step_table[idx];
        int32_t diff = (int32_t)pcm160[i] - pred;
        uint8_t code = 0U;

        if (diff < 0) {
            code = 8U;
            diff = -diff;
        }
        int32_t delta = step >> 3;
        if (diff >= step) {
            code |= 4U;
            diff -= step;
            delta += step;
        }
        step >>= 1;
        if (diff >= step) {
            code |= 2U;
            diff -= step;
            delta += step;
        }
        step >>= 1;
        if (diff >= step) {
            code |= 1U;
            delta += step;
        }

        if (code & 8U) { pred -= delta; } else { pred += delta; }
        if (pred > 32767)  { pred = 32767; }
        if (pred < -32768) { pred = -32768; }

        idx += s_adpcm_index_table[code];
        if (idx < 0)  { idx = 0; }
        if (idx > 88) { idx = 88; }

        if ((i & 1U) == 0U) {
            nib[i >> 1] = (uint8_t)(code & 0x0FU);
        } else {
            nib[i >> 1] |= (uint8_t)((code & 0x0FU) << 4);
        }
    }

    st->pred  = (int16_t)pred;
    st->index = (uint8_t)idx;
}

void Vocoder_AdpcmDecodeFrame(const uint8_t *in84, int16_t *pcm160)
{
    int32_t pred = (int16_t)((uint16_t)in84[0] | ((uint16_t)in84[1] << 8));
    int32_t idx  = in84[2];
    if (idx > 88) { idx = 88; }

    const uint8_t *nib = &in84[4];
    for (uint32_t i = 0; i < VOCODER_FRAME_SAMPLES; i++) {
        uint8_t code = ((i & 1U) == 0U) ? (uint8_t)(nib[i >> 1] & 0x0FU)
                                        : (uint8_t)((nib[i >> 1] >> 4) & 0x0FU);
        int32_t step = (int32_t)s_adpcm_step_table[idx];
        int32_t delta = step >> 3;
        if (code & 4U) { delta += step; }
        if (code & 2U) { delta += (step >> 1); }
        if (code & 1U) { delta += (step >> 2); }

        if (code & 8U) { pred -= delta; } else { pred += delta; }
        if (pred > 32767)  { pred = 32767; }
        if (pred < -32768) { pred = -32768; }

        idx += s_adpcm_index_table[code];
        if (idx < 0)  { idx = 0; }
        if (idx > 88) { idx = 88; }

        pcm160[i] = (int16_t)pred;
    }
}
