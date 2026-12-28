package io.github.imaboli.voxcam;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.View;
import android.view.animation.OvershootInterpolator;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.LinearLayout;
import android.widget.TextView;

/** A card with a title and an animated switch; the whole card is the button. */
final class Toggle extends LinearLayout {
    private final View knob;
    private boolean checked;
    private float position;

    Toggle(Context context, int title, int hint) {
        super(context);
        setGravity(Gravity.CENTER_VERTICAL);
        setPadding(Fx.dp(context, 16), Fx.dp(context, 14), Fx.dp(context, 16), Fx.dp(context, 14));
        setBackground(Fx.ripple(context, Fx.glass(context, 16), 16));

        LinearLayout words = new LinearLayout(context);
        words.setOrientation(VERTICAL);
        TextView name = new TextView(context);
        name.setText(title);
        name.setTextSize(15);
        name.setTextColor(Theme.color(context, R.color.text));
        words.addView(name);
        if (hint != 0) {
            TextView small = new TextView(context);
            small.setText(hint);
            small.setTextSize(12);
            small.setTextColor(Theme.color(context, R.color.muted));
            words.addView(small);
        }
        addView(words, new LayoutParams(0, -2, 1));

        knob = new View(context) {
            private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

            @Override
            protected void onDraw(Canvas c) {
                float h = getHeight(), w = getWidth();
                paint.setColor(Theme.color(getContext(), R.color.off));
                c.drawRoundRect(0, 0, w, h, h / 2, h / 2, paint);
                paint.setColor(Theme.color(getContext(), R.color.accent));
                paint.setAlpha((int) (255 * Math.max(0, Math.min(1, position))));
                c.drawRoundRect(0, 0, w, h, h / 2, h / 2, paint);
                paint.setColor(0xFFFFFFFF);
                c.drawCircle(h / 2 + (w - h) * position, h / 2, h * 0.38f, paint);
            }
        };
        addView(knob, new LayoutParams(Fx.dp(context, 48), Fx.dp(context, 26)));
        Fx.bouncy(this);
    }

    boolean isChecked() {
        return checked;
    }

    void setChecked(boolean value, boolean animate) {
        if (value == checked) return;
        checked = value;
        float to = value ? 1 : 0;
        if (!animate) {
            position = to;
            knob.invalidate();
            return;
        }
        ValueAnimator move = ValueAnimator.ofFloat(position, to);
        move.setDuration(300);
        move.setInterpolator(new OvershootInterpolator(1.5f));
        move.addUpdateListener(a -> {
            position = (float) a.getAnimatedValue();
            knob.invalidate();
        });
        move.start();
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setCheckable(true);
        info.setChecked(checked);
    }
}
