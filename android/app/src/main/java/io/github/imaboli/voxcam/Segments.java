package io.github.imaboli.voxcam;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.OvershootInterpolator;
import android.widget.TextView;

/** A grid of choices; a glowing highlight glides to the selected one, as on Windows. */
final class Segments extends ViewGroup {
    interface OnPick {
        void pick(int index);
    }

    private final TextView[] items;
    private final Drawable thumb, cell, track;
    private final int columns, height, gap;
    private int selected = -2;
    // where the highlight is, in cells
    private float x, y;
    private boolean shown;

    Segments(Context context, int columns, int heightDp, OnPick onPick, CharSequence... labels) {
        super(context);
        this.columns = columns;
        height = Fx.dp(context, heightDp);
        gap = Fx.dp(context, 6);
        thumb = Fx.gradient(context, 12);
        cell = Fx.pill(context, Theme.color(context, R.color.track), 12);
        track = Fx.pill(context, Theme.color(context, R.color.track), 12);
        setWillNotDraw(false);

        items = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            TextView item = new TextView(context);
            item.setText(labels[i]);
            item.setTextSize(13);
            item.setGravity(Gravity.CENTER);
            item.setBackground(Fx.ripple(context, null, 14));
            int index = i;
            item.setOnClickListener(v -> onPick.pick(index));
            Fx.bouncy(item);
            addView(item);
            items[i] = item;
        }
        select(-1);
    }

    TextView item(int index) {
        return items[index];
    }

    /** @param index -1 for none */
    void select(int index) {
        if (index >= items.length) index = -1;
        if (index == selected) return;
        boolean jump = selected < 0;
        selected = index;
        for (int i = 0; i < items.length; i++) {
            int color = i == index ? 0xFFFFFFFF : Theme.color(getContext(), R.color.muted);
            items[i].setTextColor(color);
            for (Drawable d : items[i].getCompoundDrawables()) if (d != null) d.setTint(color);
        }
        if (index < 0) {
            shown = false;
            invalidate();
            return;
        }
        float fromX = x, fromY = y, toX = index % columns, toY = index / columns;
        shown = true;
        if (jump) {
            x = toX;
            y = toY;
            invalidate();
            return;
        }
        ValueAnimator glide = ValueAnimator.ofFloat(0, 1);
        glide.setDuration(320);
        glide.setInterpolator(new OvershootInterpolator(1.2f));
        glide.addUpdateListener(a -> {
            if (selected < 0 || selected % columns != toX || selected / columns != toY) return;
            float t = (float) a.getAnimatedValue();
            x = fromX + (toX - fromX) * t;
            y = fromY + (toY - fromY) * t;
            invalidate();
        });
        glide.start();
    }

    private int cellWidth(int width) {
        return (width - gap * (columns - 1)) / columns;
    }

    @Override
    protected void onMeasure(int widthSpec, int heightSpec) {
        int width = MeasureSpec.getSize(widthSpec);
        int rows = (items.length + columns - 1) / columns;
        for (View item : items) {
            item.measure(MeasureSpec.makeMeasureSpec(cellWidth(width), MeasureSpec.EXACTLY),
                    MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
        }
        setMeasuredDimension(width, rows * height + (rows - 1) * gap);
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int w = cellWidth(r - l);
        for (int i = 0; i < items.length; i++) {
            int left = i % columns * (w + gap), top = i / columns * (height + gap);
            items[i].layout(left, top, left + w, top + height);
        }
    }

    /** Cells and highlight are painted here, under the labels. */
    @Override
    protected void onDraw(Canvas canvas) {
        int w = cellWidth(getWidth());
        // one row shares a track, a grid has a cell per choice, as on Windows
        boolean row = items.length <= columns;
        if (row) {
            track.setBounds(0, 0, getWidth(), height);
            track.draw(canvas);
        }
        for (int i = 0; !row && i < items.length; i++) {
            int left = i % columns * (w + gap), top = i / columns * (height + gap);
            cell.setBounds(left, top, left + w, top + height);
            cell.draw(canvas);
        }
        if (!shown) return;
        int left = Math.round(x * (w + gap)), top = Math.round(y * (height + gap));
        thumb.setBounds(left, top, left + w, top + height);
        thumb.draw(canvas);
    }
}
