package io.github.imaboli.voice;

/** See protocol/PROTOCOL.md */
final class Protocol {
    static final int PORT = 50005;
    static final int HEADER = 6;
    static final int RATE = 48000;
    static final int SAMPLES = 480;
    static final int AUDIO = 1, DISCOVER = 2, OFFER = 3, ACK = 4;

    static void header(byte[] p, int type, int seq) {
        p[0] = 'V';
        p[1] = 'M';
        p[2] = 1;
        p[3] = (byte) type;
        p[4] = (byte) seq;
        p[5] = (byte) (seq >> 8);
    }

    static boolean is(byte[] p, int length, int type) {
        return length >= HEADER && p[0] == 'V' && p[1] == 'M' && p[2] == 1 && p[3] == type;
    }
}
