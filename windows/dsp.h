/* Cleans up the phone's audio, one 10 ms packet at a time:
   1. RNNoise, a small neural network (rnnoise/, BSD licence), separates the voice from noise,
   2. a gate driven by the same network silences everything between words,
   3. automatic gain and a soft limiter, so the voice is as loud as it can be. */
#ifndef DSP_H
#define DSP_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "rnnoise/rnnoise.h"

#define DSP_HOP 480

enum { DSP_OFF, DSP_NORMAL, DSP_MAX };          /* noise removal */
enum { DSP_SOFT, DSP_LOUD, DSP_LOUDEST };       /* voice boost */

typedef struct {
    DenoiseState *rnn;
    float gate, envelope, gain;
    int hang;
} Dsp;

/* The Dsp must be zeroed before the first call. */
static void dsp_reset(Dsp *d) {
    DenoiseState *rnn = d->rnn;
    memset(d, 0, sizeof *d);
    if (rnn) rnnoise_init(rnn, NULL);
    else rnn = rnnoise_create(NULL);
    d->rnn = rnn;
    d->envelope = 6000;
    d->gain = 1;
}

/* Processes DSP_HOP samples in place. */
static void dsp_process(Dsp *d, int16_t *pcm, int noise_level, int boost_level) {
    static const float closed[] = { 1, 0.15f, 0.0f };   /* gate between words */
    static const float opens[] = { 0, 0.5f, 0.65f };    /* how sure it is a voice */
    static const float target[] = { 14000, 26000, 30000 };
    static const float drive[] = { 1.0f, 1.25f, 2.0f };
    float in[DSP_HOP], out[DSP_HOP];

    for (int i = 0; i < DSP_HOP; i++) in[i] = pcm[i];
    /* Its output is one frame late, so the gate below opens before the word starts. */
    float voice = rnnoise_process_frame(d->rnn, out, in);
    if (noise_level == DSP_OFF) memcpy(out, in, sizeof out);

    int speech = voice > (noise_level == DSP_OFF ? 0.5f : opens[noise_level]);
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
    float gain_before = d->gain;
    d->gain += (wanted - d->gain) * (wanted < d->gain ? 0.5f : 0.05f);

    for (int i = 0; i < DSP_HOP; i++) {
        float t = (i + 1) / (float)DSP_HOP;
        float x = out[i] * (gain_before + (d->gain - gain_before) * t)
                         * (gate_before + (d->gate - gate_before) * t);
        float a = fabsf(x);
        if (a > 23000) a = 23000 + 9700 * tanhf((a - 23000) / 9700);   /* limiter */
        pcm[i] = (int16_t)(x < 0 ? -a : a);
    }
}
#endif
