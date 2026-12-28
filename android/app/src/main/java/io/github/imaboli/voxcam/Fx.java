package io.github.imaboli.voxcam;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.OvershootInterpolator;

/** The look and the movement shared by every control, as in the Windows app. */
final class Fx {
    static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable pill(Context c, int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(c, radius));
        return shape;
    }

    /** A solid card with a hairline border. */
    static GradientDrawable glass(Context c, float radius) {
        GradientDrawable shape = pill(c, Theme.color(c, R.color.card), radius);
        shape.setStroke(dp(c, 1), Theme.color(c, R.color.accent) & 0x00FFFFFF | 0x40000000);
        return shape;
    }

    static GradientDrawable gradient(Context c, float radius) {
        GradientDrawable shape = new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{Theme.color(c, R.color.accent), Theme.color(c, R.color.accent2)});
        shape.setCornerRadius(dp(c, radius));
        return shape;
    }

    /** A wave from the finger, on top of the content (which may be null). */
    static Drawable ripple(Context c, Drawable content, float radius) {
        return new RippleDrawable(ColorStateList.valueOf(Theme.ink(c, 0x40)), content,
                pill(c, 0xFFFFFFFF, radius));
    }

    /** The view shrinks under the finger and springs back. Clicks work as before. */
    static void bouncy(View v) {
        v.setOnTouchListener((view, e) -> {
            int action = e.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                view.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                view.animate().scaleX(0.93f).scaleY(0.93f).setStartDelay(0).setDuration(90)
                        .setInterpolator(new DecelerateInterpolator()).start();
            } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                view.animate().scaleX(1).scaleY(1).setStartDelay(0).setDuration(280)
                        .setInterpolator(new OvershootInterpolator(3)).start();
            }
            return false;
        });
    }

    /** Fades in and rises into place; index staggers a list. */
    static void appear(View v, int index) {
        float alpha = v.getAlpha();
        v.setAlpha(0);
        v.setTranslationY(dp(v.getContext(), 28));
        v.animate().alpha(alpha).translationY(0).setStartDelay(index * 55L).setDuration(420)
                .setInterpolator(new DecelerateInterpolator(2)).start();
    }
}
