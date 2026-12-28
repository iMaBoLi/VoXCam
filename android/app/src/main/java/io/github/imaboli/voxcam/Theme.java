package io.github.imaboli.voxcam;

import android.content.Context;
import android.content.SharedPreferences;

/** Dark or light over the blue palette in colors.xml. */
final class Theme {
    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("theme", Context.MODE_PRIVATE);
    }

    static boolean light(Context c) {
        return prefs(c).getInt("light", 0) == 1;
    }

    static int color(Context c, int id) {
        if (light(c)) {
            if (id == R.color.bg) return 0xFFF2F3F7;
            if (id == R.color.card) return 0xFFFFFFFF;
            if (id == R.color.track) return 0xFFE4E6EE;
            if (id == R.color.off) return 0xFFD5D8E3;
            if (id == R.color.text) return 0xFF14161F;
            if (id == R.color.muted) return 0xFF5F667C;
        }
        return c.getColor(id);
    }

    /** See-through white on the dark theme, black on the light one. */
    static int ink(Context c, int alpha) {
        return alpha << 24 | (light(c) ? 0 : 0xFFFFFF);
    }
}
