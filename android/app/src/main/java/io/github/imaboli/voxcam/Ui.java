package io.github.imaboli.voxcam;

/** The wording of each state, shared by the screen and the notification. */
final class Ui {
    static int title(Link.State s) {
        switch (s) {
            case SEARCHING: return R.string.searching_title;
            case CONNECTING: return R.string.connecting_title;
            case LIVE: return R.string.live_title;
            case PAUSED: return R.string.paused_title;
            case NO_OUTPUT: return R.string.no_output_title;
            case MUTED: return R.string.muted_title;
            default: return R.string.busy_title;
        }
    }

    static int detail(Link.State s) {
        switch (s) {
            case SEARCHING: return R.string.searching_detail;
            case CONNECTING: return R.string.connecting_detail;
            case LIVE: return R.string.live_detail;
            case PAUSED: return R.string.paused_detail;
            case NO_OUTPUT: return R.string.no_output_detail;
            case MUTED: return R.string.muted_detail;
            default: return R.string.busy_detail;
        }
    }
}
