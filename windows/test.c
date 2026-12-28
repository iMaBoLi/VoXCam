/* Tests; the README has the command. */
#include <assert.h>
#include <stdio.h>
#include "jitter.h"
#include "protocol.h"
#include "dsp.h"
#include <stdlib.h>

static double noise(double amplitude) { return (rand() / (double)RAND_MAX * 2 - 1) * amplitude; }

/* A crude vowel: glottal pulses with vibrato through three formant resonators. */
static double vowel(double t) {
    static const double formant[] = { 700, 1220, 2600 }, width[] = { 90, 110, 170 };
    static double phase, y1[3], y2[3];
    phase += (130 + 8 * sin(2 * 3.14159265 * 5 * t) + 20 * sin(2 * 3.14159265 * 1.3 * t)) / 48000;
    double pulse = 0, sum = 0;
    if (phase >= 1) { phase -= 1; pulse = 1; }
    for (int k = 0; k < 3; k++) {
        double r = exp(-3.14159265 * width[k] / 48000);
        double y = pulse + 2 * r * cos(2 * 3.14159265 * formant[k] / 48000) * y1[k] - r * r * y2[k];
        y2[k] = y1[k];
        y1[k] = y;
        sum += y / (k + 1);
    }
    return sum * 250;
}

/* 8 s of a quiet voice (0.4 s on, 0.4 s off) over loud steady noise. */
static void test_dsp(void) {
    static Dsp d;
    dsp_reset(&d);
    double gap_energy = 0;
    int gap_samples = 0, loudest = 0;
    for (int f = 0; f < 800; f++) {
        int16_t pcm[480];
        int talking = f % 80 < 40 && f >= 100;
        for (int i = 0; i < 480; i++) {
            double v = vowel((f * 480 + i) / 48000.0);
            pcm[i] = (int16_t)((talking ? v : 0) + noise(600));
        }
        dsp_process(&d, pcm, DSP_MAX, DSP_LOUDEST, 0, FX_NONE, 0);
        for (int i = 0; i < 480; i++) {
            if (f >= 300 && talking && abs(pcm[i]) > loudest) loudest = abs(pcm[i]);
            if (f >= 300 && f % 80 >= 75) { gap_energy += (double)pcm[i] * pcm[i]; gap_samples++; }
        }
    }
    printf("noise in pauses: rms %.1f (in: ~350), voice peak: %d\n",
           sqrt(gap_energy / gap_samples), loudest);
    fflush(stdout);
    assert(sqrt(gap_energy / gap_samples) < 10);
    assert(loudest > 20000);
}

/* A nearby voice, then the same voice much further away: ambient removal drops it. */
static void test_ambient(void) {
    static Dsp d;
    dsp_reset(&d);
    double near = 0, far = 0;
    for (int f = 0; f < 600; f++) {
        int16_t pcm[480];
        int talking = f % 80 < 40;
        double volume = f < 320 ? 1 : 0.05;
        for (int i = 0; i < 480; i++) {
            double v = vowel((f * 480 + i) / 48000.0);
            pcm[i] = (int16_t)((talking ? v * volume : 0) + noise(20));
        }
        dsp_process(&d, pcm, DSP_NORMAL, DSP_LOUDEST, 1, FX_NONE, 0);
        for (int i = 0; i < 480; i++) {
            double e = (double)pcm[i] * pcm[i];
            assert(abs(pcm[i]) <= 32000);
            if (f >= 160 && f < 320) near += e;
            if (f >= 400) far += e;
        }
    }
    printf("ambient removal: near rms %.0f, distant rms %.0f\n",
           sqrt(near / (160 * 480)), sqrt(far / (200 * 480)));
    fflush(stdout);
    assert(sqrt(far / (200 * 480)) < sqrt(near / (160 * 480)) / 20);
}

/* Pitch filters must move a 500 Hz tone by their ratio; all filters stay in range. */
static void test_fx(void) {
    static Fx x;
    static const float ratio[] = { 1, 0.78f, 1.3f, 1.7f, 0.62f };
    for (int filter = FX_NONE; filter < FX_COUNT; filter++) {
        fx_reset(&x, filter);
        int crossings = 0;
        double energy = 0;
        float before = 0;
        for (int f = 0; f < 100; f++) {
            float s[480];
            for (int i = 0; i < 480; i++)
                /* the robot drones at 200 Hz, so it only passes its harmonics */
                s[i] = (float)(8000 * sin(2 * 3.14159265 * (filter == FX_ROBOT ? 600 : 500) * (f * 480 + i) / 48000.0));
            fx_process(&x, s, 480, filter);
            for (int i = 0; i < 480; i++) {
                assert(isfinite(s[i]) && fabsf(s[i]) < 32768);
                if (f >= 50) {
                    energy += s[i] * s[i];
                    crossings += before < 0 && s[i] >= 0;
                    before = s[i];
                }
            }
        }
        double rms = sqrt(energy / 24000), hz = crossings * 2;
        printf("filter %d: rms %.0f, %.0f Hz\n", filter, rms, hz);
        fflush(stdout);
        assert(rms > 500);
        if (filter >= FX_DEEP && filter <= FX_MONSTER) assert(fabs(hz - 500 * ratio[filter]) < 30);
    }
}

int main(void) {
    static Jitter j;
    int16_t in[480], out[480];
    for (int i = 0; i < 480; i++) in[i] = (int16_t)(i + 1);

    for (int k = 0; k < 3; k++) jb_push(&j, in, 480);
    jb_pop(&j, out, 480);
    assert(out[0] == 0 && j.count == 1440);          /* still prefilling */
    jb_push(&j, in, 480);
    jb_pop(&j, out, 480);
    assert(out[0] == 1 && out[479] == 480);

    for (int k = 0; k < 1000; k++) {                 /* overflow is bounded, order kept */
        jb_push(&j, in, 480);
        assert(j.count <= JB_MAX);
    }
    jb_pop(&j, out, 480);
    for (int i = 1; i < 480; i++) assert(out[i] == out[i - 1] % 480 + 1);
    while (j.count) jb_pop(&j, out, 480);
    assert(!j.playing);

    uint8_t p[VM_AUDIO_SIZE] = { 'V', 'M', VM_VERSION, VM_AUDIO, 0x34, 0x12 };
    uint16_t seq;
    assert(vm_parse(p, sizeof p, &seq) == VM_AUDIO && seq == 0x1234);
    assert(!vm_parse(p, 100, &seq));
    assert(vm_seq_is_new(1, 0) && vm_seq_is_new(0, 65535));
    assert(!vm_seq_is_new(5, 5) && !vm_seq_is_new(4, 5));
    assert(vm_seq_is_new(0, 30000));                 /* sender restarted */
    test_dsp();
    test_ambient();
    test_fx();
    puts("ok");
    return 0;
}
