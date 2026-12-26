/* Ring buffer of 48 kHz mono samples that absorbs network jitter and clock drift.
   Not thread safe: the caller locks. */
#ifndef JITTER_H
#define JITTER_H
#include <stdint.h>
#include <string.h>

#define JB_CAP     48000            /* 1 s */
#define JB_PREFILL (48 * 40)        /* wait for 40 ms before playing */
#define JB_MAX     (48 * 200)       /* above 200 ms ... */
#define JB_TRIM    (48 * 60)        /* ... drop back to 60 ms */

typedef struct {
    int16_t data[JB_CAP];
    int head, count, playing;
} Jitter;

static void jb_push(Jitter *j, const int16_t *s, int n) {
    for (int i = 0; i < n; i++)
        j->data[(j->head + j->count + i) % JB_CAP] = s[i];
    j->count += n;
    if (j->count > JB_MAX) {
        j->head = (j->head + j->count - JB_TRIM) % JB_CAP;
        j->count = JB_TRIM;
    }
}

/* Always fills n samples, with silence when there is nothing to play. */
static void jb_pop(Jitter *j, int16_t *out, int n) {
    memset(out, 0, n * sizeof *out);
    if (!j->playing && j->count < JB_PREFILL) return;
    j->playing = 1;
    int take = n < j->count ? n : j->count;
    for (int i = 0; i < take; i++)
        out[i] = j->data[(j->head + i) % JB_CAP];
    j->head = (j->head + take) % JB_CAP;
    j->count -= take;
    if (j->count == 0) j->playing = 0;
}
#endif
