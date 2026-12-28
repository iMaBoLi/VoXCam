package io.github.imaboli.voxcam;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.View;

/** The same scrolling waveform as on Windows, on a 288x40 canvas. */
final class LevelMeter extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Shader gradient;
    private final float[] history = new float[48];
    private float level;
    private int frame;

    LevelMeter(Context context) {
        super(context);
        gradient = new LinearGradient(0, 0, 288, 288, Theme.color(context, R.color.accent),
                Theme.color(context, R.color.accent2), Shader.TileMode.CLAMP);
    }

    /** Called for every animation frame. */
    void update(float target) {
        level += (target - level) * (target > level ? 0.6f : 0.15f);
        if (++frame % 2 == 0) {
            System.arraycopy(history, 1, history, 0, history.length - 1);
            history[history.length - 1] = level;
        }
        invalidate();
    }

    @Override
    protected void onDraw(Canvas c) {
        float unit = Math.min(getWidth() / 288f, getHeight() / 40f);
        c.translate((getWidth() - 288 * unit) / 2, (getHeight() - 40 * unit) / 2);
        c.scale(unit, unit);
        for (int i = 0; i < history.length; i++) {
            boolean sound = history[i] > 0.02f;
            paint.setShader(sound ? gradient : null);
            paint.setColor(sound ? 0xFFFFFFFF : Theme.ink(getContext(), 0x30));
            float h = 3 + history[i] * 36;
            float x = i * 6f;
            c.drawRoundRect(x, 20 - h / 2, x + 3.5f, 20 + h / 2, 1.75f, 1.75f, paint);
        }
    }
}
