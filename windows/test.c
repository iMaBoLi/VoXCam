/* gcc test.c -o test && ./test */
#include <assert.h>
#include <stdio.h>
#include "jitter.h"
#include "protocol.h"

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

    uint8_t p[VM_AUDIO_SIZE] = { 'V', 'M', 1, VM_AUDIO, 0x34, 0x12 };
    uint16_t seq;
    assert(vm_parse(p, sizeof p, &seq) == VM_AUDIO && seq == 0x1234);
    assert(!vm_parse(p, 100, &seq));
    assert(vm_seq_is_new(1, 0) && vm_seq_is_new(0, 65535));
    assert(!vm_seq_is_new(5, 5) && !vm_seq_is_new(4, 5));
    assert(vm_seq_is_new(0, 30000));                 /* sender restarted */
    puts("ok");
    return 0;
}
