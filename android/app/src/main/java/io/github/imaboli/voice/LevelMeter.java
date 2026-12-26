package io.github.imaboli.voice;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.View;

/** The same 31 bars as on Windows, on a 240x34 canvas. */
final class LevelMeter extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Shader gradient;
    private float level, phase;

    LevelMeter(Context context) {
        super(context);
        gradient = new LinearGradient(0, 0, 240, 34, context.getColor(R.color.violet),
                context.getColor(R.color.cyan), Shader.TileMode.CLAMP);
    }

    void update(float target) {
        level += (target - level) * (target > level ? 0.6f : 0.15f);
        phase += 0.07f;
        invalidate();
    }

    @Override
    protected void onDraw(Canvas c) {
        float unit = Math.min(getWidth() / 240f, getHeight() / 34f);
        c.translate((getWidth() - 240 * unit) / 2, (getHeight() - 34 * unit) / 2);
        c.scale(unit, unit);
        boolean moving = level > 0.02f;
        paint.setShader(moving ? gradient : null);
        paint.setColor(moving ? 0xFFFFFFFF : getContext().getColor(R.color.off));
        for (int i = 0; i < 31; i++) {
            float wave = 0.35f + 0.65f * (float) Math.abs(Math.sin(i * 0.9 + phase * 4));
            float h = 4 + (moving ? level * 30 * wave : 0);
            float x = i * 7.9f;
            c.drawRoundRect(x, 17 - h / 2, x + 4, 17 + h / 2, 2, 2, paint);
        }
    }
}
