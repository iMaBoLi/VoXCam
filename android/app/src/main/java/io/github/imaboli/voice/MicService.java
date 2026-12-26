package io.github.imaboli.voice;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;

import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;

/** Records the microphone and sends it to the computer, also with the screen off. */
public class MicService extends Service {
    /** Read by the activity: a string resource id. */
    static volatile int status = R.string.idle;
    static volatile boolean running;

    private Thread thread;
    private volatile boolean stop;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || thread != null) return START_NOT_STICKY;
        String host = intent.getStringExtra("host");
        boolean clean = intent.getBooleanExtra("clean", true);

        if (Build.VERSION.SDK_INT >= 30) {
            startForeground(1, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE);
        } else {
            startForeground(1, notification());
        }

        wakeLock = getSystemService(PowerManager.class)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "voice:mic");
        wakeLock.acquire();
        WifiManager wifi = getApplicationContext().getSystemService(WifiManager.class);
        wifiLock = wifi.createWifiLock(Build.VERSION.SDK_INT >= 29
                ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                : WifiManager.WIFI_MODE_FULL_HIGH_PERF, "voice:mic");
        wifiLock.acquire();

        running = true;
        status = R.string.waiting;
        thread = new Thread(() -> stream(host, clean));
        thread.start();
        return START_NOT_STICKY;
    }

    private Notification notification() {
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            getSystemService(NotificationManager.class).createNotificationChannel(
                    new NotificationChannel("mic", "Voice", NotificationManager.IMPORTANCE_LOW));
            b = new Notification.Builder(this, "mic");
        } else {
            b = new Notification.Builder(this);
        }
        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        return b.setSmallIcon(R.drawable.ic_mic)
                .setContentTitle("Voice")
                .setContentIntent(open)
                .setOngoing(true)
                .build();
    }

    @SuppressWarnings("MissingPermission") // the activity asks before starting us
    private void stream(String host, boolean clean) {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);
        AudioRecord record = null;
        boolean failed = false;
        try (DatagramSocket socket = new DatagramSocket()) {
            InetAddress address = InetAddress.getByName(host);
            int min = AudioRecord.getMinBufferSize(Protocol.RATE,
                    AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
            record = new AudioRecord(
                    clean ? MediaRecorder.AudioSource.VOICE_COMMUNICATION
                          : MediaRecorder.AudioSource.MIC,
                    Protocol.RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    Math.max(min, Protocol.SAMPLES * 2 * 4));
            record.startRecording();
            if (record.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) {
                throw new IllegalStateException("microphone unavailable");
            }

            byte[] out = new byte[Protocol.HEADER + Protocol.SAMPLES * 2];
            DatagramPacket packet = new DatagramPacket(out, out.length, address, Protocol.PORT);
            byte[] in = new byte[64];
            DatagramPacket reply = new DatagramPacket(in, in.length);
            socket.setSoTimeout(1);
            long lastAck = 0;

            for (int seq = 0; !stop; seq++) {
                // PCM bytes are little-endian on every Android ABI, as the protocol wants.
                for (int got = 0; got < Protocol.SAMPLES * 2; ) {
                    int n = record.read(out, Protocol.HEADER + got, Protocol.SAMPLES * 2 - got);
                    if (n <= 0) throw new IllegalStateException("read failed: " + n);
                    got += n;
                }
                Protocol.header(out, Protocol.AUDIO, seq);
                try {
                    socket.send(packet);
                } catch (java.io.IOException e) {
                    // Network briefly unavailable: keep going, it may come back.
                }
                if (seq % 50 == 25) {
                    try {
                        reply.setLength(in.length);
                        socket.receive(reply);
                        if (Protocol.is(in, reply.getLength(), Protocol.ACK)) {
                            lastAck = SystemClock.elapsedRealtime();
                        }
                    } catch (java.io.IOException e) {
                        // nothing yet
                    }
                    status = lastAck != 0 && SystemClock.elapsedRealtime() - lastAck < 2000
                            ? R.string.connected : R.string.waiting;
                }
            }
        } catch (Exception e) {
            failed = true;
        } finally {
            if (record != null) record.release();
        }
        if (failed) {
            status = R.string.failed;
            stopSelf();
        }
    }

    @Override
    public void onDestroy() {
        stop = true;
        if (thread != null) {
            try {
                thread.join(1000);
            } catch (InterruptedException ignored) {
            }
        }
        if (wakeLock != null) wakeLock.release();
        if (wifiLock != null) wifiLock.release();
        if (status != R.string.failed) status = R.string.idle;
        running = false;
    }
}
