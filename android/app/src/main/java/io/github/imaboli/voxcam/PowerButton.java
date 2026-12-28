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
        gradient = new LinearGradient(-70, -70, 70, 70, context.getColor(R.color.violet),
                context.getColor(R.color.cyan), Shader.TileMode.CLAMP);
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

        paint.setStyle(Paint.Style.FILL);
        if (on) {
            float breathe = 0.5f + 0.5f * (float) Math.sin(phase);
            float spread = live ? 4 + level * 22 : 2 + breathe * 6;
            paint.setColor(getContext().getColor(muted ? R.color.red : live ? R.color.cyan : R.color.violet));
            paint.setAlpha(0x12);
            for (int i = 3; i >= 1; i--) c.drawCircle(0, 0, 68 + spread * i, paint);
        }
        paint.setColor(getContext().getColor(R.color.card));
        c.drawCircle(0, 0, 72, paint);
        paint.setColor(getContext().getColor(R.color.off));
        if (on) paint.setShader(gradient);
        c.drawCircle(0, 0, 62, paint);
        paint.setShader(null);

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        if (on) {
            paint.setColor(0xFFFFFFFF);
            paint.setShader(gradient);
            paint.setStrokeWidth(3);
            float turn = (phase * 24) % 360;
            c.drawArc(-80, -80, 80, 80, turn, 110, false, paint);
            c.drawArc(-80, -80, 80, 80, turn + 180, 110, false, paint);
            paint.setShader(null);
            paint.setColor(0x99F472B6);
            paint.setStrokeWidth(1.5f);
            c.drawArc(-87, -87, 87, 87, -turn * 1.5f, 50, false, paint);
        } else {
            paint.setColor(0x22FFFFFF);
            paint.setStrokeWidth(2);
            c.drawCircle(0, 0, 80, paint);
        }
        paint.setColor(on ? 0xFFFFFFFF : getContext().getColor(R.color.muted));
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
