package io.github.imaboli.voxcam;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.View;

/** The same background as on Windows: a gradient with two soft lights drifting. */
final class Backdrop extends View {
    private final Paint base = new Paint(), light = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float phase;

    Backdrop(Context context) {
        super(context);
    }

    /** Called for every animation frame. */
    void step() {
        phase += 0.035f;
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        base.setShader(new LinearGradient(0, 0, w * 0.4f, h, getContext().getColor(R.color.bg_top),
                getContext().getColor(R.color.bg), Shader.TileMode.CLAMP));
    }

    @Override
    protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight();
        c.drawRect(0, 0, w, h, base);
        for (int i = 0; i < 6; i++) {
            light.setColor(getContext().getColor(R.color.violet));
            light.setAlpha(5);
            c.drawCircle(w * (0.2f + 0.08f * (float) Math.sin(phase * 0.23f)), h * 0.18f,
                    w * (0.16f + i * 0.07f), light);
            light.setColor(getContext().getColor(R.color.cyan));
            light.setAlpha(3);
            c.drawCircle(w * 0.9f, h * (0.8f + 0.04f * (float) Math.cos(phase * 0.19f)),
                    w * (0.13f + i * 0.06f), light);
        }
    }
}
