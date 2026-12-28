/* See ../protocol/PROTOCOL.md */
#ifndef PROTOCOL_H
#define PROTOCOL_H
#include <stdint.h>

#define VM_PORT    50005
#define VM_VERSION 6
#define VM_VIDEO_PORT 50006
#define VM_HEADER  6
#define VM_SAMPLES 480
#define VM_AUDIO_SIZE (VM_HEADER + VM_SAMPLES * 2)
#define VM_NAME_MAX 63
enum { VM_AUDIO = 1, VM_DISCOVER, VM_OFFER, VM_HELLO, VM_STATUS, VM_BYE, VM_SET };
enum { VM_ON = 1, VM_READY = 2, VM_BUSY = 4, VM_MUTED = 8 };
enum { VM_KEY_MUTE = 1, VM_KEY_NOISE, VM_KEY_BOOST, VM_KEY_AMBIENT, VM_KEY_FILTER, VM_KEY_MODE,
       VM_KEY_CAMERA, VM_KEY_FACING, VM_KEY_TORCH, VM_KEY_ZOOM, VM_KEY_RES, VM_KEY_FPS,
       VM_KEY_QUALITY, VM_KEY_GAIN,
       VM_KEY_EXPOSURE, VM_KEY_WB, VM_KEYS };
enum { VM_MODE_MIC, VM_MODE_SPEAKERS, VM_MODE_BOTH };    /* where the PC plays the voice */
/* flags, noise, boost, loss, ambient, filter, mode, then keys 7.. at their own number */
#define VM_STATE VM_KEYS

/* Returns the packet type, or 0 if the packet is not valid. */
static int vm_parse(const uint8_t *p, int len, uint16_t *seq) {
    if (len < VM_HEADER || p[0] != 'V' || p[1] != 'M' || p[2] != VM_VERSION) return 0;
    if (p[3] == VM_AUDIO && len != VM_AUDIO_SIZE) return 0;
    *seq = (uint16_t)(p[4] | p[5] << 8);
    return p[3];
}

/* False for duplicated or slightly late packets. */
static int vm_seq_is_new(uint16_t seq, uint16_t last) {
    uint16_t back = (uint16_t)(last - seq);
    return back > 100;
}
#endif
