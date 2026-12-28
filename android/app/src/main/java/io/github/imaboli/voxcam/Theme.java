package io.github.imaboli.voxcam;

import android.content.Context;
import android.content.SharedPreferences;

/** Dark or light, and the accent color, over the palette in colors.xml (dark, blue). */
final class Theme {
    private static final int[][] ACCENTS = {{0xFF3B82F6, 0xFF22D3EE}, {0xFF2563EB, 0xFF818CF8},
            {0xFF10B981, 0xFF84CC16}, {0xFF8B5CF6, 0xFFEC4899}, {0xFFF97316, 0xFFEAB308}};

    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("theme", Context.MODE_PRIVATE);
    }

    static boolean light(Context c) {
        return prefs(c).getInt("light", 0) == 1;
    }

    static int color(Context c, int id) {
        if (id == R.color.accent) return ACCENTS[prefs(c).getInt("accent2", 0)][0];
        if (id == R.color.accent2) return ACCENTS[prefs(c).getInt("accent2", 0)][1];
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
