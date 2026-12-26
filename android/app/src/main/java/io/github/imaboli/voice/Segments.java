package io.github.imaboli.voice;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.widget.LinearLayout;
import android.widget.TextView;

/** A row of choices, one of them selected, as on Windows. */
final class Segments extends LinearLayout {
    interface OnPick {
        void pick(int index);
    }

    private final TextView[] items;
    private int selected = -2;

    Segments(Context context, OnPick onPick, int... labels) {
        super(context);
        float dp = context.getResources().getDisplayMetrics().density;
        GradientDrawable track = new GradientDrawable();
        track.setColor(0x40000000);
        track.setCornerRadius(20 * dp);
        setBackground(track);
        int pad = Math.round(3 * dp);
        setPadding(pad, pad, pad, pad);

        items = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            TextView item = new TextView(context);
            item.setText(labels[i]);
            item.setTextSize(14);
            item.setGravity(Gravity.CENTER);
            int index = i;
            item.setOnClickListener(v -> onPick.pick(index));
            addView(item, new LayoutParams(0, Math.round(36 * dp), 1));
            items[i] = item;
        }
        select(-1);
    }

    /** @param index -1 for none */
    void select(int index) {
        if (index == selected) return;
        selected = index;
        float dp = getResources().getDisplayMetrics().density;
        for (int i = 0; i < items.length; i++) {
            GradientDrawable fill = null;
            if (i == index) {
                fill = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{
                        getContext().getColor(R.color.violet), getContext().getColor(R.color.cyan)});
                fill.setCornerRadius(18 * dp);
            }
            items[i].setBackground(fill);
            items[i].setTextColor(i == index ? 0xFFFFFFFF : getContext().getColor(R.color.muted));
        }
    }
}
