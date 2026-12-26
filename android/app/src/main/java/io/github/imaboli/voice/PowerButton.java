package io.github.imaboli.voice;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Shader;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** The same button as on Windows, on a 200x200 dp canvas: ring, gradient disc, glow. */
final class PowerButton extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Shader gradient;
    private boolean on, live, pressed;
    private float level, phase;

    PowerButton(Context context) {
        super(context);
        gradient = new LinearGradient(-70, -70, 70, 70, context.getColor(R.color.violet),
                context.getColor(R.color.cyan), Shader.TileMode.CLAMP);
        setClickable(true);
        setFocusable(true);
        setContentDescription(context.getString(R.string.power));
    }

    /** Called for every animation frame. */
    void update(boolean on, boolean live, float level) {
        this.on = on;
        this.live = live;
        this.level += (level - this.level) * (level > this.level ? 0.6f : 0.15f);
        phase += 0.07f;
        invalidate();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (e.getAction() == MotionEvent.ACTION_DOWN) {
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        }
        pressed = e.getAction() == MotionEvent.ACTION_DOWN || e.getAction() == MotionEvent.ACTION_MOVE;
        animate().scaleX(pressed ? 0.93f : 1).scaleY(pressed ? 0.93f : 1).setDuration(100);
        return super.onTouchEvent(e);
    }

    @Override
    protected void onDraw(Canvas c) {
        float unit = Math.min(getWidth(), getHeight()) / 224f;
        c.translate(getWidth() / 2f, getHeight() / 2f);
        c.scale(unit, unit);

        paint.setStyle(Paint.Style.FILL);
        if (on) {
            float breathe = 0.5f + 0.5f * (float) Math.sin(phase);
            float spread = live ? 6 + level * 26 : 4 + breathe * 8;
            paint.setColor(getContext().getColor(live ? R.color.cyan : R.color.violet));
            paint.setAlpha(0x16);
            for (int i = 3; i >= 1; i--) c.drawCircle(0, 0, 76 + spread * i / 2, paint);
        }
        paint.setColor(getContext().getColor(R.color.card));
        c.drawCircle(0, 0, 82, paint);
        paint.setColor(getContext().getColor(R.color.off));
        if (on) paint.setShader(gradient);
        c.drawCircle(0, 0, 70, paint);
        paint.setShader(null);

        paint.setColor(on ? 0xFFFFFFFF : getContext().getColor(R.color.muted));
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(8);
        paint.setStrokeCap(Paint.Cap.ROUND);
        c.drawArc(-30, -28, 30, 32, -55, 290, false, paint);
        c.drawLine(0, -36, 0, -4, paint);
    }
}
