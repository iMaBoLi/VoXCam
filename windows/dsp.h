/* Cleans up the phone's audio, one 10 ms packet at a time:
   1. RNNoise, a small neural network (rnnoise/, BSD licence), separates the voice from noise,
   2. a gate driven by the same network silences everything between words,
   3. optional ambient removal: only the voice close to the phone gets through,
   4. a low cut and a presence boost for clarity, and the chosen voice filter (fx.h),
   5. automatic gain, a compressor and a look-ahead limiter: as loud as possible without
      clipping (the limiter adds 5 ms of delay). */
#ifndef DSP_H
#define DSP_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "rnnoise/rnnoise.h"
#include "fx.h"

#define DSP_HOP 480
#define DSP_LOOK 240                /* limiter look-ahead, 5 ms */
#define DSP_CEIL 32000.0f

enum { DSP_OFF, DSP_NORMAL, DSP_MAX };          /* noise removal */
enum { DSP_SOFT, DSP_LOUD, DSP_LOUDEST };       /* voice boost */

typedef struct {
    DenoiseState *rnn;
    Biquad lowcut, presence;
    Fx fx;
    float gate, envelope, gain;
    float closest;                  /* loudness of the closest speaker */
    float level;                    /* compressor's level follower */
    float delay[DSP_LOOK], limit, fall, aim;
    float hx[2][4][2], hy[2][4][2], held, turn;   /* frequency shifter */
    int hang, at, hold;
} Dsp;

/* Turns peaks down before they arrive, so nothing is ever clipped. */
static float dsp_limit(Dsp *d, float x) {
    float need = fabsf(x) > DSP_CEIL ? DSP_CEIL / fabsf(x) : 1;
    if (need < d->aim || (!d->hold && need < 1)) {
        d->aim = need;
        float fall = (d->limit - need) / DSP_LOOK;
        if (fall > d->fall) d->fall = fall;
    }
    if (need < 1 && need <= d->aim + 0.05f) d->hold = DSP_LOOK;
    if (d->limit > d->aim) {
        d->limit -= d->fall;
        if (d->limit < d->aim) d->limit = d->aim;
    }
    if (d->hold) d->hold--;
    else {
        d->aim = 1;
        d->fall = 0;
        d->limit += (1 - d->limit) * 0.0005f;       /* release, about 40 ms */
    }
    float y = d->delay[d->at] * d->limit;
    d->delay[d->at] = x;
    d->at = (d->at + 1) % DSP_LOOK;
    return y > DSP_CEIL ? DSP_CEIL : y < -DSP_CEIL ? -DSP_CEIL : y;
}

/* Moves every frequency up by 5 Hz, so that sound going round from the speakers to
   the phone cannot build up into a whistle. Two all-pass chains 90 degrees apart
   (O. Niemitalo's coefficients) give a single sideband. */
static float dsp_shift(Dsp *d, float x) {
    static const float c[2][4] = {
        { 0.6923878f, 0.9360654f, 0.9882295f, 0.9987488f },
        { 0.4021921f, 0.8561711f, 0.9722910f, 0.9952885f } };
    float out[2];
    for (int p = 0; p < 2; p++) {
        float v = x;
        for (int s = 0; s < 4; s++) {
            float y = c[p][s] * c[p][s] * (v + d->hy[p][s][1]) - d->hx[p][s][1];
            d->hx[p][s][1] = d->hx[p][s][0];
            d->hx[p][s][0] = v;
            d->hy[p][s][1] = d->hy[p][s][0];
            d->hy[p][s][0] = y;
            v = y;
        }
        out[p] = v;
    }
    float i = d->held, q = out[1];
    d->held = out[0];
    d->turn += 2 * 3.14159265f * 5 / 48000;
    if (d->turn > 2 * 3.14159265f) d->turn -= 2 * 3.14159265f;
    return i * cosf(d->turn) - q * sinf(d->turn);
}

/* The Dsp must be zeroed before the first call. */
static void dsp_reset(Dsp *d) {
    DenoiseState *rnn = d->rnn;
    memset(d, 0, sizeof *d);
    if (rnn) rnnoise_init(rnn, NULL);
    else rnn = rnnoise_create(NULL);
    d->rnn = rnn;
    d->envelope = 6000;
    d->gain = 1;
    d->limit = d->aim = 1;
    d->lowcut = fx_pass(85, 0.707f, 1);
    fx_reset(&d->fx, FX_NONE);
    d->presence = fx_peaking(3200, 0.8f, 3.5f);
}

/* Processes DSP_HOP samples in place. */
static void dsp_process(Dsp *d, int16_t *pcm, int noise_level, int boost_level,
                        int ambient, int filter, int speakers) {
    static const float closed[] = { 1, 0.15f, 0.0f };   /* gate between words */
    static const float opens[] = { 0, 0.5f, 0.65f };    /* how sure it is a voice */
    static const float target[] = { 14000, 26000, 30000 };
    static const float drive[] = { 1.0f, 1.25f, 1.6f };
    static const float ratio[] = { 1.5f, 2.5f, 4.0f };  /* compressor */
    float in[DSP_HOP], out[DSP_HOP];
    /* loud speakers near the phone: little gain and full noise removal */
    if (speakers) {
        boost_level = DSP_SOFT;
        noise_level = DSP_MAX;
    }

    for (int i = 0; i < DSP_HOP; i++) in[i] = fx_biquad(&d->lowcut, pcm[i]);
    /* Its output is one frame late, so the gate below opens before the word starts. */
    float voice = rnnoise_process_frame(d->rnn, out, in);
    if (noise_level == DSP_OFF) memcpy(out, in, sizeof out);

    int speech = voice > (noise_level == DSP_OFF ? 0.5f : opens[noise_level]);
    if (ambient) {
        /* Voices and sounds further away are much quieter than the one near the phone. */
        float energy = 0;
        for (int i = 0; i < DSP_HOP; i++) energy += out[i] * out[i];
        float rms = sqrtf(energy / DSP_HOP);
        if (voice > 0.8f && rms > d->closest) d->closest += (rms - d->closest) * 0.3f;
        else d->closest *= 0.999f;         /* slowly adapts to a quieter speaker */
        if (rms < d->closest * 0.2f) speech = 0;
    }
    if (speech) d->hang = 25;           /* keep word endings: 250 ms */
    else if (d->hang) d->hang--;
    float open = speech || d->hang ? 1 : closed[noise_level];
    float gate_before = d->gate;
    d->gate += (open - d->gate) * (open > d->gate ? 0.8f : 0.3f);
    if (d->gate < 0.01f && open < d->gate) d->gate = 0;

    float peak = 0;
    for (int i = 0; i < DSP_HOP; i++)
        if (fabsf(out[i]) > peak) peak = fabsf(out[i]);

    /* Follow the loudness of speech only, so that noise is never turned up. */
    if (speech && peak > 100)
        d->envelope += (peak - d->envelope) * (peak > d->envelope ? 0.4f : 0.01f);
    float wanted = target[boost_level] / d->envelope;
    if (wanted > 30) wanted = 30;
    wanted *= drive[boost_level];
    if (speakers && wanted > 2.5f) wanted = 2.5f;
    float gain_before = d->gain;
    d->gain += (wanted - d->gain) * (wanted < d->gain ? 0.5f : 0.05f);

    /* gate first, so that echo tails outlive it */
    for (int i = 0; i < DSP_HOP; i++)
        out[i] *= gate_before + (d->gate - gate_before) * (i + 1) / (float)DSP_HOP;
    fx_process(&d->fx, out, DSP_HOP, filter);

    float slope = 1 - 1 / ratio[boost_level];
    float makeup = powf(3, slope);      /* gives back what compression takes */
    for (int i = 0; i < DSP_HOP; i++) {
        float t = (i + 1) / (float)DSP_HOP;
        float x = (speakers ? dsp_shift(d, out[i]) : fx_biquad(&d->presence, out[i])) * (gain_before + (d->gain - gain_before) * t);
        float a = fabsf(x);
        d->level += (a - d->level) * (a > d->level ? 0.004f : 0.00025f);
        if (d->level > 10000) x *= powf(10000 / d->level, slope);
        pcm[i] = (int16_t)dsp_limit(d, x * makeup);
    }
}
#endif
