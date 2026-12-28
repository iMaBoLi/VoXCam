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
    private float level, phase, wave = 1, power;
    private boolean wasOn, started;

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
        phase += on ? 0.07f : 0.05f;
        if (started && wasOn != on) wave = 0;
        if (!started) power = on ? 1 : 0;
        started = true;
        wasOn = on;
        power += ((on ? 1 : 0) - power) * 0.2f;
        invalidate();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (e.getAction() == MotionEvent.ACTION_DOWN) {
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        }
        pressed = e.getAction() == MotionEvent.ACTION_DOWN || e.getAction() == MotionEvent.ACTION_MOVE;
        animate().scaleX(pressed ? 0.93f : 1).scaleY(pressed ? 0.93f : 1).setStartDelay(0).setDuration(100);
        return super.onTouchEvent(e);
    }

    @Override
    protected void onDraw(Canvas c) {
        float unit = Math.min(getWidth(), getHeight()) / 180f;
        // a burst when switched on or off
        if (wave < 1) wave += 0.05f;
        c.translate(getWidth() / 2f, getHeight() / 2f);
        c.scale(unit, unit);
        int tint = Theme.color(getContext(), muted && on ? R.color.red : R.color.accent);
        int tint2 = Theme.color(getContext(), muted && on ? R.color.amber : R.color.accent2);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(2);
        // rings leaving the button; one slow ring invites a tap while off
        for (int i = 0; i < (on ? 3 : 1); i++) {
            float t = (phase * (on ? 0.12f : 0.08f) + i / 3f) % 1;
            paint.setColor(on ? tint : Theme.color(getContext(), R.color.muted));
            paint.setAlpha((int) (140 * (1 - t)));
            c.drawCircle(0, 0, 60 + t * 28, paint);
        }
        paint.setStrokeWidth(3);
        for (int i = 0; live && i < 48; i++) {
            float angle = (float) (i * Math.PI / 24);
            float beat = level * (0.5f + 0.5f * (float) Math.sin(i * 1.9f + phase * 3.5f));
            float cos = (float) Math.cos(angle), sin = (float) Math.sin(angle);
            paint.setColor(i % 24 < 12 ? tint : tint2);
            c.drawLine(cos * 74, sin * 74, cos * (76 + beat * 13), sin * (76 + beat * 13), paint);
        }
        // two comets circling the disc
        paint.setStrokeWidth(4);
        for (int i = 0; on && i < 20; i++) {
            float from = phase * 45 - i * 7;
            for (int half = 0; half < 2; half++) {
                paint.setColor(half == 0 ? tint : tint2);
                paint.setAlpha((int) (255 * (1 - i / 20f) * power));
                c.drawArc(-68, -68, 68, 68, from + half * 180, 5, false, paint);
            }
        }
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Theme.color(getContext(), R.color.card));
        c.drawCircle(0, 0, 62, paint);
        paint.setColor(Theme.color(getContext(), R.color.off));
        c.drawCircle(0, 0, 54, paint);
        if (power > 0.01f) {            // the color grows out of the middle
            paint.setColor(0xFFFFFFFF);
            paint.setShader(gradient);
            c.drawCircle(0, 0, (54 + (on ? 2 * (float) Math.sin(phase) : 0)) * power, paint);
            paint.setShader(null);
        }

        float pop = 1 + (wave < 1 ? 0.25f * (float) Math.sin(wave * Math.PI) : 0);
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(power > 0.5f ? 0xFFFFFFFF : Theme.color(getContext(), R.color.muted));
        paint.setStrokeWidth(7);
        c.drawArc(-24 * pop, -22 * pop, 24 * pop, 26 * pop, -55, 290, false, paint);
        c.drawLine(0, -30 * pop, 0, -4, paint);
        if (wave < 1) {
            paint.setColor(tint2);
            paint.setAlpha((int) (255 * (1 - wave)));
            paint.setStrokeWidth(8 * (1 - wave) + 1);
            c.drawCircle(0, 0, 54 + wave * 34, paint);
        }
    }
}
