/* Cleans up the phone's audio, one 10 ms packet at a time (adds 10 ms delay):
   1. spectral noise suppression, which also removes rumble below 90 Hz,
   2. a gate that silences the pauses between words,
   3. automatic gain and a soft limiter, so the voice is as loud as it can be. */
#ifndef DSP_H
#define DSP_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define DSP_HOP  480
#define DSP_WIN  960
#define DSP_N    1024
#define DSP_BINS (DSP_N / 2 + 1)
#define DSP_SUBS 8          /* noise = the quietest moment of the last 8 x 200 ms */
#define DSP_SUB  20

enum { DSP_OFF, DSP_NORMAL, DSP_MAX };          /* noise removal */
enum { DSP_SOFT, DSP_LOUD, DSP_LOUDEST };       /* voice boost */

typedef struct {
    float window[DSP_WIN], cosine[DSP_N / 2], sine[DSP_N / 2];
    float input[DSP_HOP], tail[DSP_HOP];
    float smooth[DSP_BINS], current[DSP_BINS], minima[DSP_SUBS][DSP_BINS], clean[DSP_BINS];
    float gate, envelope, gain;
    int frames, sub, hang;
} Dsp;

static void dsp_reset(Dsp *d) {
    const float pi = 3.14159265f;
    memset(d, 0, sizeof *d);
    for (int i = 0; i < DSP_WIN; i++) d->window[i] = sinf(pi * (i + 0.5f) / DSP_WIN);
    for (int i = 0; i < DSP_N / 2; i++) {
        d->cosine[i] = cosf(2 * pi * i / DSP_N);
        d->sine[i] = sinf(2 * pi * i / DSP_N);
    }
    for (int k = 0; k < DSP_BINS; k++) {
        d->current[k] = 1e30f;
        for (int s = 0; s < DSP_SUBS; s++) d->minima[s][k] = 1e30f;
    }
    d->envelope = 6000;
    d->gain = 1;
}

static void dsp_fft(const Dsp *d, float *re, float *im, int inverse) {
    for (int i = 1, j = 0; i < DSP_N; i++) {
        int bit = DSP_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= DSP_N; len <<= 1) {
        int step = DSP_N / len;
        for (int i = 0; i < DSP_N; i += len) {
            for (int k = 0; k < len / 2; k++) {
                float wr = d->cosine[k * step];
                float wi = inverse ? d->sine[k * step] : -d->sine[k * step];
                int a = i + k, b = a + len / 2;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
        }
    }
}

/* Processes DSP_HOP samples in place. */
static void dsp_process(Dsp *d, int16_t *pcm, int noise_level, int boost_level) {
    static const float over[] = { 0, 1.5f, 2.8f };      /* noise over-estimation */
    static const float least[] = { 1, 0.12f, 0.02f };   /* most a bin is turned down */
    static const float closed[] = { 1, 0.25f, 0.0f };   /* gate between words */
    static const float target[] = { 14000, 26000, 30000 };
    static const float drive[] = { 1.0f, 1.25f, 2.0f };
    float re[DSP_N] = { 0 }, im[DSP_N] = { 0 };

    for (int i = 0; i < DSP_HOP; i++) {
        re[i] = d->input[i] * d->window[i];
        re[DSP_HOP + i] = pcm[i] * d->window[DSP_HOP + i];
        d->input[i] = pcm[i];
    }
    dsp_fft(d, re, im, 0);

    float voice = 0;
    int voice_bins = 0;
    for (int k = 0; k < DSP_BINS; k++) {
        float power = re[k] * re[k] + im[k] * im[k] + 1;
        float keep = d->frames < 2 ? 0 : d->frames < 10 ? 1 - 1.0f / d->frames : 0.8f;
        d->smooth[k] = keep * d->smooth[k] + (1 - keep) * power;
        if (d->frames >= 9 && d->smooth[k] < d->current[k]) d->current[k] = d->smooth[k];
        /* (a single first frame is too random to be the minimum) */
        float noise = d->current[k];
        for (int s = 0; s < DSP_SUBS; s++)
            if (d->minima[s][k] < noise) noise = d->minima[s][k];
        noise *= 2.2f;                  /* a minimum sits below the average */

        if (k >= 3 && k <= 85) {        /* 140 Hz - 4 kHz decides what is speech */
            float ratio = power / noise;
            voice += ratio > 50 ? 50 : ratio;
            voice_bins++;
        }

        float gain = 1;
        if (noise_level != DSP_OFF) {
            float n = noise * over[noise_level];
            float excess = power / n - 1;
            float prior = 0.97f * d->clean[k] / n + 0.03f * (excess > 0 ? excess : 0);
            gain = prior / (1 + prior);
            if (gain < least[noise_level]) gain = least[noise_level];
            if (k < 2) gain = 0;        /* below 90 Hz */
        }
        d->clean[k] = gain * gain * power;
        re[k] *= gain; im[k] *= gain;
        if (k > 0 && k < DSP_N / 2) { re[DSP_N - k] = re[k]; im[DSP_N - k] = -im[k]; }
    }
    if (++d->frames % DSP_SUB == 0) {
        memcpy(d->minima[d->sub], d->current, sizeof d->current);
        d->sub = (d->sub + 1) % DSP_SUBS;
        for (int k = 0; k < DSP_BINS; k++) d->current[k] = d->smooth[k];
    }

    int speech = d->frames > 20 && voice / voice_bins > 2.8f;
    if (speech) d->hang = 20;           /* keep word endings: 200 ms */
    else if (d->hang) d->hang--;
    float open = speech || d->hang ? 1 : closed[noise_level];
    float gate_before = d->gate;
    d->gate += (open - d->gate) * (open > d->gate ? 0.8f : 0.3f);
    if (d->gate < 0.01f && open < d->gate) d->gate = 0;

    dsp_fft(d, re, im, 1);
    float out[DSP_HOP], peak = 0;
    for (int i = 0; i < DSP_HOP; i++) {
        out[i] = d->tail[i] + re[i] / DSP_N * d->window[i];
        d->tail[i] = re[DSP_HOP + i] / DSP_N * d->window[DSP_HOP + i];
        if (fabsf(out[i]) > peak) peak = fabsf(out[i]);
    }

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
