package io.github.imaboli.voice;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.net.InetAddress;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;
    private PowerButton power;
    private LevelMeter meter;
    private TextView title, detail, computer;
    private Switch noise;
    private LinearLayout noiseCard;

    private List<Link.Computer> found = Collections.emptyList();
    private boolean visible, searching, searched;
    private long nextSearch;

    private final Runnable frame = new Runnable() {
        @Override
        public void run() {
            render();
            long now = System.currentTimeMillis();
            if (!MicService.running && !prefs.getBoolean("fixed", false) && now >= nextSearch) search();
            handler.postDelayed(this, 33);
        }
    };

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        prefs = getPreferences(MODE_PRIVATE);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(20), dp(20), dp(20));

        add(page, label("Voice", 28, R.color.text, true), 0);
        add(page, label(getString(R.string.subtitle), 14, R.color.muted, false), 0);

        power = new PowerButton(this);
        power.setOnClickListener(v -> toggle());
        LinearLayout.LayoutParams square = new LinearLayout.LayoutParams(dp(240), dp(240));
        square.gravity = Gravity.CENTER_HORIZONTAL;
        square.topMargin = dp(16);
        page.addView(power, square);

        title = label("", 28, R.color.text, true);
        title.setGravity(Gravity.CENTER);
        add(page, title, 8);
        detail = label("", 14, R.color.muted, false);
        detail.setGravity(Gravity.CENTER);
        detail.setMinLines(2);
        add(page, detail, 4);

        meter = new LevelMeter(this);
        page.addView(meter, new LinearLayout.LayoutParams(-1, dp(44)));

        LinearLayout computerCard = card();
        add(computerCard, label(getString(R.string.computer), 11, R.color.muted, true), 0);
        computer = label("", 16, R.color.text, false);
        computer.setSingleLine();
        computer.setEllipsize(TextUtils.TruncateAt.END);
        add(computerCard, computer, 4);
        computerCard.setOnClickListener(v -> chooseComputer());
        add(page, computerCard, 16);

        noiseCard = card();
        noise = new Switch(this);
        noise.setText(R.string.noise);
        noise.setTextSize(16);
        noise.setTextColor(getColor(R.color.text));
        int[][] states = {{android.R.attr.state_checked}, {}};
        noise.setThumbTintList(new ColorStateList(states, new int[]{getColor(R.color.cyan), getColor(R.color.muted)}));
        noise.setTrackTintList(new ColorStateList(states, new int[]{getColor(R.color.violet), getColor(R.color.track_off)}));
        noise.setChecked(prefs.getBoolean("clean", true));
        noise.setOnCheckedChangeListener((v, checked) -> prefs.edit().putBoolean("clean", checked).apply());
        add(noiseCard, noise, 0);
        add(noiseCard, label(getString(R.string.noise_hint), 12, R.color.muted, false), 2);
        add(page, noiseCard, 12);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(page);
        setContentView(scroll);
    }

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private TextView label(String text, float size, int color, boolean bold) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextSize(size);
        v.setTextColor(getColor(color));
        if (bold) v.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        return v;
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(14), dp(16), dp(14));
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(getColor(R.color.card));
        shape.setCornerRadius(dp(16));
        card.setBackground(shape);
        return card;
    }

    private void add(LinearLayout parent, View child, int topMargin) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(topMargin);
        parent.addView(child, p);
    }

    @Override
    protected void onResume() {
        super.onResume();
        visible = true;
        nextSearch = 0;
        handler.post(frame);
    }

    @Override
    protected void onPause() {
        visible = false;
        handler.removeCallbacks(frame);
        super.onPause();
    }

    private void render() {
        boolean on = MicService.running;
        Link.State state = MicService.state;
        boolean live = on && state == Link.State.LIVE;
        power.update(on, live, MicService.level);
        meter.update(live ? MicService.level : 0);

        int heading, text, color;
        if (on) {
            heading = Ui.title(state);
            text = Ui.detail(state);
            color = state == Link.State.LIVE ? R.color.green
                    : state == Link.State.SEARCHING || state == Link.State.CONNECTING ? R.color.text
                    : R.color.amber;
        } else if (MicService.failed) {
            heading = R.string.error_title;
            text = R.string.error_detail;
            color = R.color.amber;
        } else {
            heading = R.string.off_title;
            text = R.string.off_detail;
            color = R.color.muted;
        }
        set(title, getString(heading));
        title.setTextColor(getColor(color));
        set(detail, getString(text));
        noise.setEnabled(!on);
        noiseCard.setAlpha(on ? 0.5f : 1);

        // Remember whoever we are talking to, to prefer it next time.
        boolean fixed = prefs.getBoolean("fixed", false);
        String name = prefs.getString("computer", null);
        if (on && MicService.computer != null && !MicService.computer.equals(name)) {
            name = MicService.computer;
            prefs.edit().putString("computer", name).apply();
        }
        String shown;
        if (fixed) {
            shown = prefs.getString("address", "") + (on && name != null ? "  ·  " + name : "");
        } else if (on) {
            shown = MicService.computer != null ? MicService.computer : getString(R.string.searching);
        } else if (!found.isEmpty()) {
            shown = name + "  ·  " + prefs.getString("address", "");
        } else {
            shown = getString(searched ? R.string.not_found : R.string.searching);
        }
        set(computer, shown);
    }

    private static void set(TextView v, String text) {
        if (!text.contentEquals(v.getText())) v.setText(text);
    }

    /** Looks for computers in the background and picks the last used one, or the first. */
    private void search() {
        if (searching) return;
        searching = true;
        nextSearch = Long.MAX_VALUE;
        String last = prefs.getString("address", null);
        new Thread(() -> {
            InetAddress address = null;
            try {
                if (last != null) address = InetAddress.getByName(last);
            } catch (Exception ignored) {
            }
            List<Link.Computer> result = Link.discover(address);
            handler.post(() -> {
                searching = false;
                searched = true;
                nextSearch = visible ? System.currentTimeMillis() + 4000 : 0;
                found = result;
                if (result.isEmpty() || MicService.running || prefs.getBoolean("fixed", false)) return;
                Link.Computer pick = result.get(0);
                for (Link.Computer c : result) {
                    if (c.name.equals(prefs.getString("computer", null))) pick = c;
                }
                remember(pick);
            });
        }).start();
    }

    private void remember(Link.Computer c) {
        prefs.edit()
                .putBoolean("fixed", false)
                .putString("computer", c.name)
                .putString("address", c.address.getHostAddress())
                .apply();
    }

    private void chooseComputer() {
        if (MicService.running) return;
        List<String> items = new ArrayList<>();
        List<Link.Computer> list = found;
        for (Link.Computer c : list) items.add(c.name + "  ·  " + c.address.getHostAddress());
        items.add(getString(prefs.getBoolean("fixed", false) ? R.string.automatic : R.string.search_again));
        items.add(getString(R.string.enter_ip));
        new AlertDialog.Builder(this)
                .setItems(items.toArray(new String[0]), (dialog, i) -> {
                    if (i < list.size()) {
                        remember(list.get(i));
                    } else if (i == list.size()) {
                        prefs.edit().putBoolean("fixed", false).apply();
                        found = Collections.emptyList();
                        searched = false;
                        nextSearch = 0;
                    } else {
                        enterAddress();
                    }
                })
                .show();
    }

    private void enterAddress() {
        EditText input = new EditText(this);
        input.setHint(R.string.ip_hint);
        input.setSingleLine();
        if (prefs.getBoolean("fixed", false)) input.setText(prefs.getString("address", ""));
        new AlertDialog.Builder(this)
                .setView(input)
                .setNegativeButton(R.string.cancel, null)
                .setPositiveButton(R.string.ok, (dialog, which) -> {
                    String address = input.getText().toString().trim();
                    if (address.isEmpty()) return;
                    prefs.edit().putBoolean("fixed", true).putString("address", address)
                            .remove("computer").apply();
                })
                .show();
    }

    private void toggle() {
        if (MicService.running) {
            stopService(new Intent(this, MicService.class));
            nextSearch = 0;
            return;
        }
        MicService.failed = false;
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            List<String> ask = new ArrayList<>();
            ask.add(Manifest.permission.RECORD_AUDIO);
            if (Build.VERSION.SDK_INT >= 33) ask.add(Manifest.permission.POST_NOTIFICATIONS);
            requestPermissions(ask.toArray(new String[0]), 1);
            return;
        }
        start();
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
            start();
        } else {
            Toast.makeText(this, R.string.need_mic, Toast.LENGTH_LONG).show();
        }
    }

    /** Works even before a computer was found: the service keeps searching. */
    private void start() {
        Intent intent = new Intent(this, MicService.class)
                .putExtra("computer", prefs.getString("computer", null))
                .putExtra("address", prefs.getString("address", null))
                .putExtra("fixed", prefs.getBoolean("fixed", false))
                .putExtra("clean", noise.isChecked());
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(intent);
        else startService(intent);
    }
}
