package io.github.imaboli.voxcam;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** The same button as on Windows: glow, turning ring, gradient disc. */
final class PowerButton extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Shader gradient;
    private boolean on, live, muted, pressed;
    private float level, phase, wave = 1;

    PowerButton(Context context) {
        super(context);
        gradient = new LinearGradient(-70, -70, 70, 70, Theme.color(context, R.color.accent),
                Theme.color(context, R.color.accent2), Shader.TileMode.CLAMP);
        setClickable(true);
        setFocusable(true);
        setContentDescription(context.getString(R.string.power));
    }

    /** Called for every animation frame. */
    void update(boolean on, boolean live, boolean muted, float level) {
        this.on = on;
        this.muted = muted;
        this.live = live;
        this.level += (level - this.level) * (level > this.level ? 0.6f : 0.15f);
        phase += 0.07f;
        invalidate();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (e.getAction() == MotionEvent.ACTION_DOWN) {
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            wave = 0;
        }
        pressed = e.getAction() == MotionEvent.ACTION_DOWN || e.getAction() == MotionEvent.ACTION_MOVE;
        animate().scaleX(pressed ? 0.93f : 1).scaleY(pressed ? 0.93f : 1).setStartDelay(0).setDuration(100);
        return super.onTouchEvent(e);
    }

    @Override
    protected void onDraw(Canvas c) {
        float unit = Math.min(getWidth(), getHeight()) / 180f;
        // a wave after every tap
        if (wave < 1) wave += 0.05f;
        c.translate(getWidth() / 2f, getHeight() / 2f);
        c.scale(unit, unit);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(2);
        for (int i = 0; i < 60; i++) {
            float angle = (float) (i * Math.PI / 30) + phase * 0.05f;
            float beat = live ? level * (0.6f + 0.4f * (float) Math.sin(i * 1.7f + phase * 3)) : 0;
            float cos = (float) Math.cos(angle), sin = (float) Math.sin(angle);
            if (!on) paint.setColor(Theme.ink(getContext(), 0x22));
            else {
                paint.setColor(Theme.color(getContext(), muted ? R.color.red
                        : i % 30 < 15 ? R.color.accent : R.color.accent2));
                paint.setAlpha(muted ? 0x80 : 0xFF);
            }
            c.drawLine(cos * 74, sin * 74, cos * (80 + beat * 9), sin * (80 + beat * 9), paint);
        }
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Theme.color(getContext(), R.color.card));
        c.drawCircle(0, 0, 66, paint);
        paint.setColor(Theme.color(getContext(), R.color.off));
        if (on) paint.setShader(gradient);
        c.drawCircle(0, 0, 56, paint);
        paint.setShader(null);

        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(on ? 0xFFFFFFFF : Theme.color(getContext(), R.color.muted));
        paint.setStrokeWidth(7);
        c.drawArc(-26, -24, 26, 28, -55, 290, false, paint);
        c.drawLine(0, -32, 0, -4, paint);
        if (wave < 1) {
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xFFFFFFFF);
            paint.setAlpha((int) (90 * (1 - wave)));
            c.drawCircle(0, 0, 20 + wave * 68, paint);
        }
    }
}
