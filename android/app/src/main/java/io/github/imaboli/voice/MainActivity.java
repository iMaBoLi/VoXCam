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
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.net.InetAddress;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

public class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;
    private PowerButton power;
    private LevelMeter meter;
    private TextView title, detail, computer, chip, mute;
    private Segments noise, boost;
    private LinearLayout noiseCard, boostCard;
    private int shownChip, shownMute = -1;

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
        page.setPadding(dp(20), dp(16), dp(20), dp(20));
        page.setClipChildren(false); // the button's glow reaches past its own bounds

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.mipmap.ic_launcher);
        header.addView(logo, new LinearLayout.LayoutParams(dp(40), dp(40)));
        LinearLayout names = new LinearLayout(this);
        names.setOrientation(LinearLayout.VERTICAL);
        names.setPadding(dp(10), 0, 0, 0);
        add(names, label("Voice", 20, R.color.text, true), 0);
        add(names, label("v" + version(), 12, R.color.muted, false), 0);
        header.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
        chip = label("", 11, R.color.muted, true);
        chip.setPadding(dp(12), dp(6), dp(12), dp(6));
        header.addView(chip);
        add(page, header, 0);

        power = new PowerButton(this);
        power.setOnClickListener(v -> toggle());
        LinearLayout.LayoutParams square = new LinearLayout.LayoutParams(dp(204), dp(204));
        square.gravity = Gravity.CENTER_HORIZONTAL;
        square.topMargin = dp(8);
        page.addView(power, square);

        title = label("", 28, R.color.text, true);
        title.setGravity(Gravity.CENTER);
        add(page, title, 4);
        detail = label("", 14, R.color.muted, false);
        detail.setGravity(Gravity.CENTER);
        detail.setMinLines(2);
        add(page, detail, 2);

        meter = new LevelMeter(this);
        page.addView(meter, new LinearLayout.LayoutParams(-1, dp(48)));

        mute = label("", 16, R.color.text, true);
        mute.setGravity(Gravity.CENTER);
        mute.setPadding(0, dp(13), 0, dp(13));
        mute.setOnClickListener(v -> send(Protocol.KEY_MUTE, MicService.muted ? 0 : 1));
        add(page, mute, 8);

        noise = new Segments(this, i -> send(Protocol.KEY_NOISE, i),
                R.string.off, R.string.normal, R.string.max);
        noiseCard = section(R.string.noise, noise);
        add(page, noiseCard, 12);
        boost = new Segments(this, i -> send(Protocol.KEY_BOOST, i),
                R.string.normal, R.string.loud, R.string.max);
        boostCard = section(R.string.boost, boost);
        add(page, boostCard, 12);

        LinearLayout computerCard = card();
        add(computerCard, label(getString(R.string.computer), 11, R.color.muted, true), 0);
        computer = label("", 16, R.color.text, false);
        computer.setSingleLine();
        computer.setEllipsize(TextUtils.TruncateAt.END);
        add(computerCard, computer, 4);
        computerCard.setOnClickListener(v -> chooseComputer());
        add(page, computerCard, 12);

        LinearLayout autoCard = card();
        Switch auto = new Switch(this);
        auto.setText(R.string.auto_start);
        auto.setTextSize(15);
        auto.setTextColor(getColor(R.color.text));
        int[][] states = {{android.R.attr.state_checked}, {}};
        auto.setThumbTintList(new ColorStateList(states, new int[]{getColor(R.color.cyan), getColor(R.color.muted)}));
        auto.setTrackTintList(new ColorStateList(states, new int[]{getColor(R.color.violet), getColor(R.color.track_off)}));
        auto.setChecked(prefs.getBoolean("autostart", false));
        auto.setOnCheckedChangeListener((v, checked) -> prefs.edit().putBoolean("autostart", checked).apply());
        add(autoCard, auto, 0);
        add(page, autoCard, 12);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{getColor(R.color.bg_top), getColor(R.color.bg)}));
        scroll.addView(page);
        setContentView(scroll);

        if (saved == null && prefs.getBoolean("autostart", false) && !MicService.running) {
            handler.post(this::toggle);
        }
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    private LinearLayout section(int heading, View content) {
        LinearLayout card = card();
        add(card, label(getString(heading), 11, R.color.muted, true), 0);
        add(card, content, 8);
        return card;
    }

    /** Settings live on the computer, so they only work while connected. */
    private void send(int key, int value) {
        if (MicService.running) MicService.commands.add(new int[]{key, value});
    }

    private GradientDrawable pill(int color, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        return shape;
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
        GradientDrawable shape = pill(0x0DFFFFFF, 18);
        shape.setStroke(dp(1), 0x16FFFFFF);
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
        boolean muted = on && state == Link.State.MUTED;
        boolean connected = on && state != Link.State.SEARCHING && state != Link.State.CONNECTING
                && state != Link.State.BUSY;
        power.update(on, live, muted, MicService.level);
        meter.update(live ? MicService.level : 0);

        int badge = !on ? R.string.chip_off : !connected ? R.string.chip_waiting
                : muted ? R.string.chip_muted : R.string.chip_connected;
        if (badge != shownChip) {
            shownChip = badge;
            int tone = getColor(!on ? R.color.muted : !connected ? R.color.cyan
                    : muted ? R.color.red : R.color.green);
            chip.setText(getString(badge));
            chip.setTextColor(tone);
            chip.setBackground(pill(tone & 0x00FFFFFF | 0x22000000, 20));
        }
        int muteLook = muted ? 1 : 0;
        if (muteLook != shownMute) {
            shownMute = muteLook;
            mute.setText(muted ? R.string.unmute : R.string.mute);
            mute.setTextColor(muted ? 0xFF2A0A0A : getColor(R.color.text));
            GradientDrawable shape = pill(muted ? getColor(R.color.red) : 0x0DFFFFFF, 26);
            if (!muted) shape.setStroke(dp(1), 0x16FFFFFF);
            mute.setBackground(shape);
        }
        noise.select(connected ? MicService.noise : -1);
        boost.select(connected ? MicService.boost : -1);
        for (View v : new View[]{mute, noiseCard, boostCard}) v.setAlpha(connected ? 1 : 0.45f);

        int heading, text, color;
        if (on) {
            heading = Ui.title(state);
            text = Ui.detail(state);
            color = state == Link.State.LIVE ? R.color.green
                    : state == Link.State.MUTED ? R.color.red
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
        String line = getString(text);
        if (connected && MicService.since != 0) {
            long seconds = (SystemClock.elapsedRealtime() - MicService.since) / 1000;
            line = String.format(Locale.US, "%02d:%02d", seconds / 60, seconds % 60)
                    + (MicService.loss > 3 ? "  ·  " + getString(R.string.weak) : "")
                    + "\n" + line;
        }
        set(detail, line);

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
                .putExtra("fixed", prefs.getBoolean("fixed", false));
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(intent);
        else startService(intent);
    }
}
