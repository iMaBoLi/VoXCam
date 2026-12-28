package io.github.imaboli.voxcam;

import android.app.Dialog;
import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** The app's own menus: a sheet that slides up from the bottom. */
final class Sheet {
    interface OnText {
        void done(String text);
    }

    private final Context context;
    private final Dialog dialog;
    private final LinearLayout body;
    private int rows;

    Sheet(Context context, int title) {
        this.context = context;
        dialog = new Dialog(context);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        body = new LinearLayout(context);
        body.setOrientation(LinearLayout.VERTICAL);
        int pad = Fx.dp(context, 18);
        body.setPadding(pad, Fx.dp(context, 10), pad, pad);

        View handle = new View(context);
        handle.setBackground(Fx.gradient(context, 3));
        LinearLayout.LayoutParams bar = new LinearLayout.LayoutParams(Fx.dp(context, 44), Fx.dp(context, 5));
        bar.gravity = Gravity.CENTER_HORIZONTAL;
        body.addView(handle, bar);
        TextView heading = text(context.getString(title), 12, R.color.muted);
        heading.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        add(heading, 14);
    }

    private TextView text(String value, float size, int color) {
        TextView v = new TextView(context);
        v.setText(value);
        v.setTextSize(size);
        v.setTextColor(Theme.color(context, color));
        return v;
    }

    private void add(View child, int topMargin) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = Fx.dp(context, topMargin);
        body.addView(child, p);
    }

    private TextView button(String label, boolean primary, Runnable action) {
        TextView v = text(label, 16, R.color.text);
        v.setPadding(Fx.dp(context, 16), Fx.dp(context, 14), Fx.dp(context, 16), Fx.dp(context, 14));
        v.setBackground(Fx.ripple(context,
                primary ? Fx.gradient(context, 16) : Fx.glass(context, 16), 16));
        if (primary) v.setGravity(Gravity.CENTER);
        v.setOnClickListener(x -> {
            dialog.dismiss();
            action.run();
        });
        Fx.bouncy(v);
        return v;
    }

    Sheet item(String label, boolean chosen, Runnable action) {
        add(button(label, chosen, action), 8);
        rows++;
        return this;
    }

    /** A text field with a button that hands over what was typed. */
    Sheet input(int hint, String value, int confirm, OnText done) {
        EditText field = new EditText(context);
        field.setHint(hint);
        field.setText(value);
        field.setSingleLine();
        field.setTextColor(Theme.color(context, R.color.text));
        field.setHintTextColor(Theme.color(context, R.color.muted));
        field.setPadding(Fx.dp(context, 16), Fx.dp(context, 14), Fx.dp(context, 16), Fx.dp(context, 14));
        field.setBackground(Fx.glass(context, 16));
        add(field, 8);
        add(button(context.getString(confirm), true,
                () -> done.done(field.getText().toString().trim())), 10);
        return this;
    }

    void show() {
        ScrollView scroll = new ScrollView(context);
        scroll.addView(body);
        GradientDrawable back = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{Theme.color(context, R.color.card), Theme.color(context, R.color.bg)});
        float r = Fx.dp(context, 28);
        back.setCornerRadii(new float[]{r, r, r, r, 0, 0, 0, 0});
        back.setStroke(Fx.dp(context, 1), Theme.ink(context, 0x30));
        scroll.setBackground(back);
        dialog.setContentView(scroll);

        Window window = dialog.getWindow();
        window.setBackgroundDrawable(new ColorDrawable(0));
        window.setGravity(Gravity.BOTTOM);
        window.setWindowAnimations(R.style.SheetAnimation);
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        dialog.show();
        window.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        for (int i = body.getChildCount() - rows; rows > 0 && i < body.getChildCount(); i++) {
            Fx.appear(body.getChildAt(i), i);
        }
    }
}
