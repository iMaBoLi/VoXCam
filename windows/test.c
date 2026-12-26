/* gcc test.c -o test -lm && ./test */
#include <assert.h>
#include <stdio.h>
#include "jitter.h"
#include "protocol.h"
#include "dsp.h"
#include <stdlib.h>

static double noise(double amplitude) { return (rand() / (double)RAND_MAX * 2 - 1) * amplitude; }

/* 6 s of a quiet voice-like sound (0.4 s on, 0.4 s off) over steady noise. */
static void test_dsp(void) {
    static Dsp d;
    dsp_reset(&d);
    double gap_energy = 0;
    int gap_samples = 0, loudest = 0;
    for (int f = 0; f < 600; f++) {
        int16_t pcm[480];
        int talking = f % 80 < 40 && f >= 100;
        for (int i = 0; i < 480; i++) {
            double t = (f * 480 + i) / 48000.0, v = 0;
            if (talking)
                for (int h = 1; h <= 12; h++) v += 700.0 / h * sin(2 * 3.14159265 * 150 * h * t);
            pcm[i] = (int16_t)(v + noise(600));
        }
        dsp_process(&d, pcm, DSP_MAX, DSP_LOUDEST);
        for (int i = 0; i < 480; i++) {
            if (f >= 300 && talking && abs(pcm[i]) > loudest) loudest = abs(pcm[i]);
            if (f >= 300 && f % 80 >= 75) { gap_energy += (double)pcm[i] * pcm[i]; gap_samples++; }
        }
    }
    printf("noise in pauses: rms %.1f (in: ~350), voice peak: %d (in: ~2000)\n",
           sqrt(gap_energy / gap_samples), loudest);
    fflush(stdout);
    assert(sqrt(gap_energy / gap_samples) < 10);
    assert(loudest > 29000);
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

    uint8_t p[VM_AUDIO_SIZE] = { 'V', 'M', 2, VM_AUDIO, 0x34, 0x12 };
    uint16_t seq;
    assert(vm_parse(p, sizeof p, &seq) == VM_AUDIO && seq == 0x1234);
    assert(!vm_parse(p, 100, &seq));
    assert(vm_seq_is_new(1, 0) && vm_seq_is_new(0, 65535));
    assert(!vm_seq_is_new(5, 5) && !vm_seq_is_new(4, 5));
    assert(vm_seq_is_new(0, 30000));                 /* sender restarted */
    test_dsp();
    puts("ok");
    return 0;
}
