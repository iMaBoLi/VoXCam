package io.github.imaboli.voxcam;

import java.nio.charset.Charset;

/** See protocol/PROTOCOL.md */
final class Protocol {
    static final int PORT = 50005;
    static final int VERSION = 4;
    static final int HEADER = 6;
    static final int RATE = 48000;
    static final int SAMPLES = 480;
    static final int AUDIO = 1, DISCOVER = 2, OFFER = 3, HELLO = 4, STATUS = 5, BYE = 6, SET = 7;
    static final int ON = 1, READY = 2, BUSY = 4, MUTED = 8;
    static final int KEY_MUTE = 1, KEY_NOISE = 2, KEY_BOOST = 3, KEY_AMBIENT = 4, KEY_FILTER = 5, KEY_MODE = 6;
    static final int KEYS = 7;
    static final int STATE = 7; // flags, noise, boost, loss, ambient, filter, mode
    static final Charset UTF8 = Charset.forName("UTF-8");

    static void header(byte[] p, int type, int seq) {
        p[0] = 'V';
        p[1] = 'M';
        p[2] = VERSION;
        p[3] = (byte) type;
        p[4] = (byte) seq;
        p[5] = (byte) (seq >> 8);
    }

    static boolean is(byte[] p, int length, int type) {
        return length >= HEADER && p[0] == 'V' && p[1] == 'M' && p[2] == VERSION && p[3] == type;
    }
}
