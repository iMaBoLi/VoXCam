package io.github.imaboli.voice;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private EditText host;
    private CheckBox clean;
    private Button find, toggle;
    private TextView status;

    private final Runnable refresh = new Runnable() {
        @Override
        public void run() {
            boolean running = MicService.running;
            toggle.setText(running ? R.string.stop : R.string.start);
            host.setEnabled(!running);
            clean.setEnabled(!running);
            if (running || MicService.status == R.string.failed) status.setText(MicService.status);
            handler.postDelayed(this, 300);
        }
    };

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        SharedPreferences prefs = getPreferences(MODE_PRIVATE);

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        layout.setPadding(pad, pad, pad, pad);

        host = new EditText(this);
        host.setHint(R.string.ip_hint);
        host.setSingleLine();
        host.setText(prefs.getString("host", ""));
        find = new Button(this);
        find.setText(R.string.find);
        find.setOnClickListener(v -> discover());
        clean = new CheckBox(this);
        clean.setText(R.string.noise);
        clean.setChecked(prefs.getBoolean("clean", true));
        toggle = new Button(this);
        toggle.setOnClickListener(v -> toggle());
        status = new TextView(this);
        status.setText(R.string.idle);
        status.setTextSize(18);

        for (View v : new View[]{host, find, clean, toggle, status}) layout.addView(v);
        setContentView(layout);
    }

    @Override
    protected void onResume() {
        super.onResume();
        handler.post(refresh);
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(refresh);
        super.onPause();
    }

    private void toggle() {
        if (MicService.running) {
            stopService(new Intent(this, MicService.class));
            status.setText(R.string.idle);
            return;
        }
        if (host.getText().toString().trim().isEmpty()) {
            status.setText(R.string.need_ip);
            return;
        }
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

    private void start() {
        String address = host.getText().toString().trim();
        getPreferences(MODE_PRIVATE).edit()
                .putString("host", address)
                .putBoolean("clean", clean.isChecked())
                .apply();
        Intent intent = new Intent(this, MicService.class)
                .putExtra("host", address)
                .putExtra("clean", clean.isChecked());
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(intent);
        else startService(intent);
    }

    /** Broadcasts on every interface (Wi-Fi, hotspot, USB tethering) and takes the first answer. */
    private void discover() {
        find.setEnabled(false);
        status.setText(R.string.searching);
        new Thread(() -> {
            String found = null;
            try (DatagramSocket socket = new DatagramSocket()) {
                socket.setBroadcast(true);
                socket.setSoTimeout(500);
                List<InetAddress> targets = new ArrayList<>();
                targets.add(InetAddress.getByName("255.255.255.255"));
                for (NetworkInterface n : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                    for (InterfaceAddress a : n.getInterfaceAddresses()) {
                        if (a.getBroadcast() != null) targets.add(a.getBroadcast());
                    }
                }
                byte[] ask = new byte[Protocol.HEADER];
                Protocol.header(ask, Protocol.DISCOVER, 0);
                byte[] in = new byte[64];
                for (int attempt = 0; attempt < 4 && found == null; attempt++) {
                    for (InetAddress target : targets) {
                        try {
                            socket.send(new DatagramPacket(ask, ask.length, target, Protocol.PORT));
                        } catch (java.io.IOException ignored) {
                            // this interface can't broadcast
                        }
                    }
                    DatagramPacket reply = new DatagramPacket(in, in.length);
                    try {
                        socket.receive(reply);
                        if (Protocol.is(in, reply.getLength(), Protocol.OFFER)) {
                            found = reply.getAddress().getHostAddress();
                        }
                    } catch (java.io.IOException ignored) {
                        // timeout, try again
                    }
                }
            } catch (java.io.IOException ignored) {
            }
            String result = found;
            handler.post(() -> {
                find.setEnabled(true);
                if (result == null) {
                    status.setText(R.string.not_found);
                } else {
                    if (!MicService.running) host.setText(result);
                    status.setText(R.string.found);
                }
            });
        }).start();
    }
}
