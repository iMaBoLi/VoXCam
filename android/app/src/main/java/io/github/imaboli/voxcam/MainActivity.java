package io.github.imaboli.voxcam;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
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
    private Segments mode, noise, boost, filter, gain;
    private Toggle ambient, camera, torch;
    private Segments facing, zoom, resolution, fps, quality, exposure, balance;
    private LinearLayout facingCard, zoomCard, resolutionCard, fpsCard, qualityCard,
            exposureCard, balanceCard;
    private Backdrop backdrop;
    private LinearLayout modeCard, noiseCard, boostCard, filterCard, gainCard;
    private int shownChip, shownMute = -1;
    private Segments tabs, link;
    private LinearLayout[] pages;

    private List<Link.Computer> found = Collections.emptyList();
    private boolean visible, searching, searched;
    private final long settled = SystemClock.elapsedRealtime() + 900;
    private long nextSearch;

    private final Runnable frame = new Runnable() {
        @Override
        public void run() {
            render();
            long now = System.currentTimeMillis();
            if (!MicService.running && !prefs.getBoolean("fixed", false) && !prefs.getBoolean("usb", false)
                    && now >= nextSearch) search();
            handler.postDelayed(this, MicService.running ? 33 : 50);
        }
    };

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        prefs = getPreferences(MODE_PRIVATE);
        int bg = Theme.color(this, R.color.bg);
        getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(bg));
        getWindow().setStatusBarColor(bg);
        getWindow().setNavigationBarColor(bg);
        if (Theme.light(this)) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
                    | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
        }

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
        add(names, label("VoXCam", 20, R.color.text, true), 0);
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

        Segments link = new Segments(this, 2, 44, this::chooseLink,
                getString(R.string.wifi), getString(R.string.usb));
        link.select(prefs.getBoolean("usb", false) ? 1 : 0);
        this.link = link;
        add(page, link, 12);
        tabs = new Segments(this, 3, 40, this::showTab, getString(R.string.tab_audio),
                getString(R.string.tab_camera), getString(R.string.tab_settings));
        add(page, tabs, 16);
        pages = new LinearLayout[3];
        for (int i = 0; i < pages.length; i++) {
            pages[i] = new LinearLayout(this);
            pages[i].setOrientation(LinearLayout.VERTICAL);
            add(page, pages[i], 0);
        }
        LinearLayout audio = pages[0], video = pages[1], settings = pages[2];

        camera = new Toggle(this, R.string.camera, R.string.camera_hint);
        camera.setOnClickListener(v -> toggleCamera());
        add(video, camera, 12);
        facing = new Segments(this, 2, 40, i -> send(Protocol.KEY_FACING, i),
                getString(R.string.back), getString(R.string.front));
        facingCard = section(R.string.lens, facing);
        add(video, facingCard, 12);
        zoom = new Segments(this, 3, 40, i -> send(Protocol.KEY_ZOOM, i), "1×", "2×", "4×");
        zoomCard = section(R.string.zoom, zoom);
        add(video, zoomCard, 12);
        resolution = new Segments(this, 3, 40, i -> send(Protocol.KEY_RES, i),
                "360p", "480p", "720p", "1080p", "1440p", "4K");
        resolutionCard = section(R.string.resolution, resolution);
        add(video, resolutionCard, 12);
        fps = new Segments(this, 3, 40, i -> send(Protocol.KEY_FPS, i),
                "15", "24", "30", "60", "90", "120");
        fpsCard = section(R.string.fps, fps);
        add(video, fpsCard, 12);
        quality = new Segments(this, 3, 40, i -> send(Protocol.KEY_QUALITY, i),
                getString(R.string.low), getString(R.string.medium), getString(R.string.high));
        qualityCard = section(R.string.quality, quality);
        add(video, qualityCard, 12);
        exposure = new Segments(this, 5, 40, i -> send(Protocol.KEY_EXPOSURE, i), "−2", "−1", "0", "+1", "+2");
        exposureCard = section(R.string.brightness, exposure);
        add(video, exposureCard, 12);
        balance = new Segments(this, 5, 40, i -> send(Protocol.KEY_WB, i), getString(R.string.auto),
                getString(R.string.warm), getString(R.string.neon), getString(R.string.sun),
                getString(R.string.cloudy));
        balanceCard = section(R.string.balance, balance);
        add(video, balanceCard, 12);
        torch = new Toggle(this, R.string.torch, 0);
        torch.setOnClickListener(v -> send(Protocol.KEY_TORCH, torch.isChecked() ? 0 : 1));
        add(video, torch, 12);

        mode = new Segments(this, 3, 74, i -> send(Protocol.KEY_MODE, i),
                getString(R.string.mode_mic), getString(R.string.mode_speakers), getString(R.string.mode_both));
        int[] icons = {R.drawable.ic_mode_mic, R.drawable.ic_mode_speakers, R.drawable.ic_mode_both};
        for (int i = 0; i < icons.length; i++) {
            mode.item(i).setCompoundDrawablesWithIntrinsicBounds(0, icons[i], 0, 0);
            mode.item(i).setPadding(0, dp(12), 0, dp(8));
            mode.item(i).getCompoundDrawables()[1].mutate().setTint(Theme.color(this, R.color.muted));
        }
        modeCard = section(R.string.mode, mode);
        add(audio, modeCard, 12);
        noise = new Segments(this, 3, 40, i -> send(Protocol.KEY_NOISE, i),
                getString(R.string.off), getString(R.string.normal), getString(R.string.max));
        noiseCard = section(R.string.noise, noise);
        add(audio, noiseCard, 12);
        ambient = new Toggle(this, R.string.ambient, R.string.ambient_hint);
        ambient.setOnClickListener(v -> send(Protocol.KEY_AMBIENT, ambient.isChecked() ? 0 : 1));
        add(audio, ambient, 12);
        boost = new Segments(this, 3, 40, i -> send(Protocol.KEY_BOOST, i),
                getString(R.string.normal), getString(R.string.loud), getString(R.string.max));
        boostCard = section(R.string.boost, boost);
        add(audio, boostCard, 12);
        gain = new Segments(this, 4, 40, i -> send(Protocol.KEY_GAIN, i), "50%", "100%", "150%", "200%");
        gainCard = section(R.string.gain, gain);
        add(audio, gainCard, 12);
        int[] filterNames = {R.string.natural, R.string.deep, R.string.thin, R.string.chipmunk,
                R.string.monster, R.string.robot, R.string.radio, R.string.echo,
                R.string.megaphone, R.string.cave, R.string.alien,
                R.string.helium, R.string.giant, R.string.water, R.string.tremolo,
                R.string.telephone, R.string.whisper, R.string.retro, R.string.chorus, R.string.stadium};
        CharSequence[] filters = new CharSequence[filterNames.length];
        for (int i = 0; i < filterNames.length; i++) filters[i] = getString(filterNames[i]);
        filter = new Segments(this, 4, 40, i -> send(Protocol.KEY_FILTER, i), filters);
        filterCard = section(R.string.filter, filter);
        add(audio, filterCard, 12);

        LinearLayout computerCard = card();
        add(computerCard, label(getString(R.string.computer), 11, R.color.muted, true), 0);
        computer = label("", 16, R.color.text, false);
        computer.setSingleLine();
        computer.setEllipsize(TextUtils.TruncateAt.END);
        add(computerCard, computer, 4);
        computerCard.setOnClickListener(v -> chooseComputer());
        computerCard.setBackground(Fx.ripple(this, Fx.glass(this, 16), 18));
        Fx.bouncy(computerCard);
        add(settings, computerCard, 12);


        Toggle auto = new Toggle(this, R.string.auto_start, 0);
        auto.setChecked(prefs.getBoolean("autostart", false), false);
        auto.setOnClickListener(v -> {
            auto.setChecked(!auto.isChecked(), true);
            prefs.edit().putBoolean("autostart", auto.isChecked()).apply();
        });
        add(settings, auto, 12);
        add(settings, themeChoice(R.string.theme, "light", R.string.dark, R.string.light), 12);
        add(settings, themeChoice(R.string.color, "accent2", R.string.blue, R.string.royal,
                R.string.green, R.string.purple, R.string.orange), 12);
        Fx.bouncy(mute);

        showTab(saved == null ? 0 : prefs.getInt("tab", 0));

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(page);
        backdrop = new Backdrop(this);
        FrameLayout root = new FrameLayout(this);
        root.addView(backdrop);
        root.addView(scroll);
        setContentView(root);
        if (saved == null) {
            for (int i = 0; i < page.getChildCount(); i++) Fx.appear(page.getChildAt(i), i);
        }

        if (saved == null && prefs.getBoolean("autostart", false) && !MicService.running) {
            handler.post(this::toggle);
        }
    }

    /** Wi-Fi or the USB cable; a running session restarts on the new one. */
    private void chooseLink(int index) {
        if (prefs.getBoolean("usb", false) == (index == 1)) return;
        prefs.edit().putBoolean("usb", index == 1).apply();
        link.select(index);
        nextSearch = 0;
        if (MicService.running) {
            stopService(new Intent(this, MicService.class));
            handler.postDelayed(this::start, 500);
        }
    }

    private void showTab(int index) {
        prefs.edit().putInt("tab", index).apply();
        tabs.select(index);
        for (int i = 0; i < pages.length; i++) {
            pages[i].setVisibility(i == index ? View.VISIBLE : View.GONE);
        }
        pages[index].setAlpha(1);
        Fx.appear(pages[index], 0);
    }

    private void toggleCamera() {
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.CAMERA}, 2);
            return;
        }
        send(Protocol.KEY_CAMERA, camera.isChecked() ? 0 : 1);
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    private LinearLayout themeChoice(int heading, String key, int... names) {
        CharSequence[] labels = new CharSequence[names.length];
        for (int i = 0; i < names.length; i++) labels[i] = getString(names[i]);
        Segments choice = new Segments(this, names.length, 40, i -> {
            Theme.prefs(this).edit().putInt(key, i).apply();
            recreate();
        }, labels);
        choice.select(Theme.prefs(this).getInt(key, 0));
        return section(heading, choice);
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

    private int dp(float v) {
        return Fx.dp(this, v);
    }

    private TextView label(String text, float size, int color, boolean bold) {
        TextView v = new TextView(this);
        v.setText(text);
        v.setTextSize(size);
        v.setTextColor(Theme.color(this, color));
        if (bold) v.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        return v;
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(14), dp(16), dp(14));
        card.setBackground(Fx.glass(this, 16));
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
            int tone = Theme.color(this, !on ? R.color.muted : !connected ? R.color.blue
                    : muted ? R.color.red : R.color.green);
            chip.setText(getString(badge));
            chip.setTextColor(tone);
            chip.setBackground(Fx.pill(this, tone & 0x00FFFFFF | 0x22000000, 20));
            chip.setScaleX(1.25f);
            chip.setScaleY(1.25f);
            chip.animate().scaleX(1).scaleY(1).setDuration(350).start();
        }
        int muteLook = muted ? 1 : 0;
        if (muteLook != shownMute) {
            shownMute = muteLook;
            mute.setText(muted ? R.string.unmute : R.string.mute);
            mute.setTextColor(muted ? 0xFF2A0A0A : Theme.color(this, R.color.text));
            mute.setBackground(Fx.ripple(this, muted
                    ? Fx.pill(this, Theme.color(this, R.color.red), 24) : Fx.glass(this, 24), 24));
        }
        noise.select(connected ? MicService.noise : -1);
        boost.select(connected ? MicService.boost : -1);
        mode.select(connected ? MicService.mode : -1);
        filter.select(connected ? MicService.filter : -1);
        gain.select(connected ? MicService.settings[Protocol.KEY_GAIN] : -1);
        facing.select(connected ? MicService.settings[Protocol.KEY_FACING] : -1);
        zoom.select(connected ? MicService.settings[Protocol.KEY_ZOOM] : -1);
        torch.setChecked(connected && MicService.settings[Protocol.KEY_TORCH] != 0, true);
        resolution.select(connected ? MicService.settings[Protocol.KEY_RES] : -1);
        fps.select(connected ? MicService.settings[Protocol.KEY_FPS] : -1);
        quality.select(connected ? MicService.settings[Protocol.KEY_QUALITY] : -1);
        exposure.select(connected ? MicService.settings[Protocol.KEY_EXPOSURE] : -1);
        balance.select(connected ? MicService.settings[Protocol.KEY_WB] : -1);
        ambient.setChecked(connected && MicService.ambient != 0, true);
        camera.setChecked(connected && MicService.settings[Protocol.KEY_CAMERA] != 0, true);
        // not while they are still fading in
        if (SystemClock.elapsedRealtime() > settled) {
            for (View v : new View[]{mute, modeCard, noiseCard, ambient, boostCard, filterCard, camera, gainCard, facingCard,
                    zoomCard, torch, resolutionCard, fpsCard, qualityCard,
                    exposureCard, balanceCard}) {
                v.setAlpha(connected ? 1 : 0.45f);
            }
        }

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
        title.setTextColor(Theme.color(this, color));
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
        if (prefs.getBoolean("usb", false)) {
            shown = getString(R.string.usb);
        } else if (fixed) {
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
                nextSearch = visible ? System.currentTimeMillis() + 1500 : 0;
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
        if (MicService.running || prefs.getBoolean("usb", false)) return;
        boolean fixed = prefs.getBoolean("fixed", false);
        Sheet sheet = new Sheet(this, R.string.computer);
        for (Link.Computer c : found) {
            boolean chosen = c.address.getHostAddress().equals(prefs.getString("address", null));
            sheet.item(c.name + "  ·  " + c.address.getHostAddress(), chosen, () -> remember(c));
        }
        sheet.item(getString(fixed ? R.string.automatic : R.string.search_again), false, () -> {
            prefs.edit().putBoolean("fixed", false).apply();
            found = Collections.emptyList();
            searched = false;
            nextSearch = 0;
        });
        sheet.item(getString(R.string.enter_ip), false, this::enterAddress);
        sheet.show();
    }

    private void enterAddress() {
        String current = prefs.getBoolean("fixed", false) ? prefs.getString("address", "") : "";
        new Sheet(this, R.string.enter_ip)
                .input(R.string.ip_hint, current, R.string.ok, address -> {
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
            ask.add(Manifest.permission.CAMERA);
            if (Build.VERSION.SDK_INT >= 33) ask.add(Manifest.permission.POST_NOTIFICATIONS);
            requestPermissions(ask.toArray(new String[0]), 1);
            return;
        }
        start();
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        if (code == 2) {
            if (MicService.running
                    && checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED) {
                startService(new Intent(this, MicService.class).setAction(MicService.TYPES));
                send(Protocol.KEY_CAMERA, 1);
            }
            return;
        }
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
                .putExtra("usb", prefs.getBoolean("usb", false));
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(intent);
        else startService(intent);
    }
}
