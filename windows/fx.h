/* Voice filters, applied to the cleaned voice 480 samples at a time.
   Pitch changes use a phase vocoder that moves each spectral peak with its
   neighbourhood (Laroche and Dolson) and add about
   35 ms of delay; the other filters add none. */
#ifndef FX_H
#define FX_H
#include <math.h>
#include <string.h>

#define FX_N    2048                /* FFT size */
#define FX_W    1920                /* window: 40 ms */
#define FX_HOP  240
#define FX_BINS (FX_N / 2 + 1)
#define FX_ECHO 10560               /* 220 ms */

enum { FX_NONE, FX_DEEP, FX_THIN, FX_CHIPMUNK, FX_MONSTER, FX_ROBOT, FX_RADIO, FX_ECHOES,
       FX_MEGAPHONE, FX_CAVE, FX_ALIEN,
       FX_HELIUM, FX_GIANT, FX_WATER, FX_TREMOLO,
       FX_PHONE, FX_WHISPER, FX_RETRO, FX_CHORUS, FX_STADIUM, FX_COUNT };

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } Biquad;

typedef struct {
    float window[FX_W], cosine[FX_N / 2], sine[FX_N / 2];
    float input[FX_W], output[FX_W];
    float last[FX_BINS], turn[FX_BINS];    /* per bin: input phase, added rotation */
    float echo[FX_ECHO];
    Biquad low1, low2, high1, high2;
    int echo_at, filter;
    float carrier;                  /* alien: phase of the ring modulator */
    float level, kept;              /* whisper: loudness; retro: held sample */
    unsigned noise, count;
} Fx;

/* Filters from the Audio EQ Cookbook (R. Bristow-Johnson). */
static Biquad fx_pass(float hz, float q, int high) {
    float w = 2 * 3.14159265f * hz / 48000, alpha = sinf(w) / (2 * q), c = cosf(w), a0 = 1 + alpha;
    float b1 = high ? -(1 + c) : 1 - c, b0 = fabsf(b1) / 2;
    Biquad f = { b0 / a0, b1 / a0, b0 / a0, -2 * c / a0, (1 - alpha) / a0, 0, 0 };
    return f;
}

static Biquad fx_peaking(float hz, float q, float db) {
    float w = 2 * 3.14159265f * hz / 48000, alpha = sinf(w) / (2 * q), c = cosf(w);
    float a = powf(10, db / 40), a0 = 1 + alpha / a;
    Biquad f = { (1 + alpha * a) / a0, -2 * c / a0, (1 - alpha * a) / a0,
                 -2 * c / a0, (1 - alpha / a) / a0, 0, 0 };
    return f;
}

static float fx_biquad(Biquad *f, float x) {
    float y = f->b0 * x + f->z1;
    f->z1 = f->b1 * x - f->a1 * y + f->z2;
    f->z2 = f->b2 * x - f->a2 * y;
    return y;
}

static void fx_reset(Fx *x, int filter) {
    const float pi = 3.14159265f;
    memset(x, 0, sizeof *x);
    x->filter = filter;
    for (int i = 0; i < FX_W; i++) x->window[i] = 0.5f - 0.5f * cosf(2 * pi * i / FX_W);
    for (int i = 0; i < FX_N / 2; i++) {
        x->cosine[i] = cosf(2 * pi * i / FX_N);
        x->sine[i] = sinf(2 * pi * i / FX_N);
    }
    x->high1 = x->high2 = fx_pass(400, 0.8f, 1);
    x->low1 = x->low2 = fx_pass(2800, 0.8f, 0);
}

static void fx_fft(const Fx *x, float *re, float *im, int inverse) {
    for (int i = 1, j = 0; i < FX_N; i++) {
        int bit = FX_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= FX_N; len <<= 1) {
        int step = FX_N / len;
        for (int i = 0; i < FX_N; i += len) {
            for (int k = 0; k < len / 2; k++) {
                float wr = x->cosine[k * step];
                float wi = inverse ? x->sine[k * step] : -x->sine[k * step];
                int a = i + k, b = a + len / 2;
                float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
        }
    }
}

/* One hop of the vocoder: ratio changes the pitch; robot flattens it to a drone. */
static void fx_vocode(Fx *x, float *samples, float ratio, int robot) {
    const float pi = 3.14159265f, expected = 2 * 3.14159265f * FX_HOP / FX_N;
    float re[FX_N] = { 0 }, im[FX_N] = { 0 };
    memmove(x->input, x->input + FX_HOP, (FX_W - FX_HOP) * sizeof *x->input);
    memcpy(x->input + FX_W - FX_HOP, samples, FX_HOP * sizeof *samples);
    for (int i = 0; i < FX_W; i++) re[i] = x->input[i] * x->window[i];
    fx_fft(x, re, im, 0);

    if (!robot) {
        float power[FX_BINS], phase[FX_BINS], turn[FX_BINS] = { 0 };
        float moved_re[FX_BINS] = { 0 }, moved_im[FX_BINS] = { 0 };
        int peak[FX_BINS], peaks = 0;
        for (int k = 0; k < FX_BINS; k++) {
            power[k] = re[k] * re[k] + im[k] * im[k];
            phase[k] = atan2f(im[k], re[k]);
        }
        for (int k = 2; k < FX_BINS - 2; k++)
            if (power[k] > power[k - 1] && power[k] >= power[k + 1] &&
                power[k] > power[k - 2] && power[k] >= power[k + 2])
                peak[peaks++] = k;
        for (int i = 0, from = 0; i < peaks; i++) {
            int p = peak[i], end = i + 1 < peaks ? (p + peak[i + 1]) / 2 + 1 : FX_BINS;
            float drift = phase[p] - x->last[p] - p * expected;
            drift -= 2 * pi * roundf(drift / (2 * pi));
            float shift = (p + drift / expected) * (ratio - 1);     /* in bins */
            float angle = x->turn[p] + shift * expected;
            angle -= 2 * pi * roundf(angle / (2 * pi));
            float c = cosf(angle), sn = sinf(angle);
            int offset = (int)roundf(shift);
            for (int k = from; k < end; k++) {
                turn[k] = angle;
                int to = k + offset;
                if (to < 0 || to >= FX_BINS) continue;
                moved_re[to] += re[k] * c - im[k] * sn;
                moved_im[to] += re[k] * sn + im[k] * c;
            }
            from = end;
        }
        memcpy(x->last, phase, sizeof phase);
        memcpy(x->turn, turn, sizeof turn);
        memcpy(re, moved_re, sizeof moved_re);
        memcpy(im, moved_im, sizeof moved_im);
    } else {
        for (int k = 0; k < FX_BINS; k++) {
            re[k] = sqrtf(re[k] * re[k] + im[k] * im[k]) * (k & 1 ? -1 : 1);  /* centred */
            im[k] = 0;
        }
    }
    for (int k = 1; k < FX_N / 2; k++) { re[FX_N - k] = re[k]; im[FX_N - k] = -im[k]; }
    fx_fft(x, re, im, 1);

    /* Hann twice with 8 x overlap adds up to 3. */
    for (int i = 0; i < FX_W; i++) {
        int from = robot ? (i + FX_N / 2 - FX_W / 2) % FX_N : i;
        x->output[i] += re[from] * x->window[i] / (FX_N * 3.0f);
    }
    memcpy(samples, x->output, FX_HOP * sizeof *samples);
    memmove(x->output, x->output + FX_HOP, (FX_W - FX_HOP) * sizeof *x->output);
    memset(x->output + FX_W - FX_HOP, 0, FX_HOP * sizeof *x->output);
}

/* n must be a multiple of FX_HOP. */
static void fx_process(Fx *x, float *samples, int n, int filter) {
    static const float ratio[FX_COUNT] = { 1, 0.78f, 1.3f, 1.7f, 0.62f, 1, 1, 1, 1, 1, 1, 2.0f, 0.5f, 1, 1,
                                          1, 1, 1, 1, 1 };
    if (filter < 0 || filter >= FX_COUNT) filter = FX_NONE;
    if (filter != x->filter) fx_reset(x, filter);
    if (filter == FX_NONE) return;
    if (filter <= FX_ROBOT || filter == FX_HELIUM || filter == FX_GIANT) {
        for (int i = 0; i < n; i += FX_HOP) fx_vocode(x, samples + i, ratio[filter], filter == FX_ROBOT);
        return;
    }
    for (int i = 0; i < n; i++) {
        float s = samples[i];
        if (filter == FX_RADIO) {
            s = fx_biquad(&x->high2, fx_biquad(&x->high1, s));
            s = fx_biquad(&x->low2, fx_biquad(&x->low1, s));
            s = 9000 * tanhf(s / 6000);             /* a little overdriven */
        } else if (filter == FX_MEGAPHONE) {
            s = fx_biquad(&x->high1, s);
            s = fx_biquad(&x->low1, s);
            s = 12000 * tanhf(s / 3000);            /* heavily overdriven */
        } else if (filter == FX_ALIEN) {
            x->carrier += 2 * 3.14159265f * 90 / 48000;
            if (x->carrier > 2 * 3.14159265f) x->carrier -= 2 * 3.14159265f;
            s = s * 0.3f + s * sinf(x->carrier) * 0.9f;
        } else if (filter == FX_WATER) {            /* muffled and wobbling */
            x->carrier += 2 * 3.14159265f * 7 / 48000;
            if (x->carrier > 2 * 3.14159265f) x->carrier -= 2 * 3.14159265f;
            s = fx_biquad(&x->low2, fx_biquad(&x->low1, s)) * (0.8f + 0.4f * sinf(x->carrier));
        } else if (filter == FX_TREMOLO) {
            x->carrier += 2 * 3.14159265f * 9 / 48000;
            if (x->carrier > 2 * 3.14159265f) x->carrier -= 2 * 3.14159265f;
            s *= 0.6f + 0.4f * sinf(x->carrier);
        } else if (filter == FX_PHONE) {            /* a narrow telephone line */
            s = fx_biquad(&x->high2, fx_biquad(&x->high1, s));
            s = 1.6f * fx_biquad(&x->low2, fx_biquad(&x->low1, s));
        } else if (filter == FX_WHISPER) {          /* noise shaped by the voice */
            x->level += (fabsf(s) - x->level) * 0.01f;
            x->noise = x->noise * 1664525u + 1013904223u;
            float hiss = (float)(x->noise >> 16) / 32768.0f - 1;
            s = fx_biquad(&x->high1, hiss * x->level * 2.2f) + s * 0.08f;
        } else if (filter == FX_RETRO) {            /* an old game console */
            if (!(x->count++ % 6)) x->kept = roundf(s / 1500) * 1500;
            s = x->kept;
        } else if (filter == FX_CHORUS) {           /* a few voices together */
            x->echo[x->echo_at] = s;
            x->carrier += 2 * 3.14159265f * 0.8f / 48000;
            if (x->carrier > 2 * 3.14159265f) x->carrier -= 2 * 3.14159265f;
            int one = 960 + (int)(240 * sinf(x->carrier)), two = 1440 + (int)(300 * cosf(x->carrier));
            s = 0.6f * s + 0.35f * x->echo[(x->echo_at + FX_ECHO - one) % FX_ECHO]
                         + 0.35f * x->echo[(x->echo_at + FX_ECHO - two) % FX_ECHO];
            x->echo_at = (x->echo_at + 1) % FX_ECHO;
        } else if (filter == FX_STADIUM) {          /* several far walls */
            float distant = x->echo[x->echo_at];
            float near_ = x->echo[(x->echo_at + FX_ECHO / 2) % FX_ECHO];
            x->echo[x->echo_at] = fx_biquad(&x->low1, s + distant * 0.35f);
            x->echo_at = (x->echo_at + 1) % FX_ECHO;
            s = s * 0.75f + distant * 0.45f + near_ * 0.3f;
        } else if (filter == FX_CAVE) {             /* a long, repeating echo */
            float delayed = x->echo[x->echo_at];
            x->echo[x->echo_at] = fx_biquad(&x->low1, s + delayed * 0.65f);
            x->echo_at = (x->echo_at + 1) % FX_ECHO;
            s = s * 0.8f + delayed * 0.6f;
        } else {
            float delayed = x->echo[x->echo_at];
            x->echo[x->echo_at] = s + delayed * 0.4f;
            x->echo_at = (x->echo_at + 1) % FX_ECHO;
            s += delayed * 0.5f;
        }
        samples[i] = s > 32000 ? 32000 : s < -32000 ? -32000 : s;
    }
}
#endif
