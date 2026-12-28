package io.github.imaboli.voxcam;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.RadialGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.View;

/** The same background as on Windows: near black with a soft light; drawn once, to spare the battery. */
final class Backdrop extends View {
    private final Paint light = new Paint(Paint.ANTI_ALIAS_FLAG);

    Backdrop(Context context) {
        super(context);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        int accent = Theme.color(getContext(), R.color.accent) & 0x00FFFFFF;
        light.setShader(new RadialGradient(w / 2f, h * 0.22f, w * 0.85f,
                accent | 0x30000000, accent, Shader.TileMode.CLAMP));
    }

    @Override
    protected void onDraw(Canvas c) {
        c.drawColor(Theme.color(getContext(), R.color.bg));
        c.drawRect(0, 0, getWidth(), getHeight(), light);
    }
}
