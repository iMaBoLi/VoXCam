package io.github.imaboli.voxcam;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.media.audiofx.AcousticEchoCanceler;
import android.media.audiofx.NoiseSuppressor;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;

import java.net.InetAddress;
import java.util.Queue;
import java.util.concurrent.ConcurrentLinkedQueue;

/** Records the microphone and sends it to the computer, also with the screen off. */
public class MicService extends Service {
    private static final String STOP = "stop", MUTE = "mute";
    static final String TYPES = "types";
    /** Setting changes from the screen or the notification: {Protocol.KEY_*, value}. */
    static final Queue<int[]> commands = new ConcurrentLinkedQueue<>();

    // Read by the activity.
    static volatile boolean running, failed;
    static volatile Link.State state = Link.State.SEARCHING;
    static volatile String computer;
    static volatile float level;
    static volatile boolean muted;
    static volatile int noise, boost, loss, ambient, filter, mode;
    /** Every setting by Protocol.KEY_*, for the screen. */
    static final int[] settings = new int[Protocol.KEYS];
    /** elapsedRealtime when audio first flowed, 0 before that. */
    static volatile long since;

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
        if (intent != null && STOP.equals(intent.getAction())) {
            stopSelf();
            return START_NOT_STICKY;
        }
        if (intent != null && MUTE.equals(intent.getAction())) {
            if (thread == null) stopSelf();
            else commands.add(new int[]{Protocol.KEY_MUTE, muted ? 0 : 1});
            return START_NOT_STICKY;
        }
        if (intent != null && TYPES.equals(intent.getAction())) {
            if (thread == null) stopSelf();
            else foreground();     // the camera permission was just granted
            return START_NOT_STICKY;
        }
        if (intent == null || thread != null) return START_NOT_STICKY;
        String wanted = intent.getStringExtra("computer");
        String address = intent.getStringExtra("address");
        boolean usb = intent.getBooleanExtra("usb", false);
        boolean fixed = usb || intent.getBooleanExtra("fixed", false);
        commands.clear();
        muted = false;
        since = 0;
        loss = 0;

        state = Link.State.SEARCHING;
        computer = wanted;
        failed = false;
        java.util.Arrays.fill(settings, 0);
        foreground();

        wakeLock = getSystemService(PowerManager.class)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "voxcam:mic");
        wakeLock.acquire();
        WifiManager wifi = getApplicationContext().getSystemService(WifiManager.class);
        wifiLock = wifi.createWifiLock(Build.VERSION.SDK_INT >= 29
                ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY
                : WifiManager.WIFI_MODE_FULL_HIGH_PERF, "voxcam:mic");
        wifiLock.acquire();

        running = true;
        thread = new Thread(() -> stream(wanted, usb ? "127.0.0.1" : address, fixed, usb));
        thread.start();
        return START_NOT_STICKY;
    }

    /** With the camera type, the computer can turn the camera on while the screen is off. */
    private void foreground() {
        if (Build.VERSION.SDK_INT >= 30) {
            int types = ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE;
            if (checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED) {
                types |= ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA;
            }
            startForeground(1, notification(), types);
        } else {
            startForeground(1, notification());
        }
    }

    private Notification notification() {
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            getSystemService(NotificationManager.class).createNotificationChannel(
                    new NotificationChannel("mic", "VoXCam", NotificationManager.IMPORTANCE_LOW));
            b = new Notification.Builder(this, "mic");
        } else {
            b = new Notification.Builder(this);
        }
        PendingIntent open = PendingIntent.getActivity(this, 0,
                new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        PendingIntent quit = PendingIntent.getService(this, 1,
                new Intent(this, MicService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        PendingIntent mute = PendingIntent.getService(this, 2,
                new Intent(this, MicService.class).setAction(MUTE), PendingIntent.FLAG_IMMUTABLE);
        String name = computer;
        return b.setSmallIcon(R.drawable.ic_notification)
                .setColor(Theme.color(this, R.color.accent))
                .setContentTitle("VoXCam — " + getString(Ui.title(state)))
                .setContentText(name != null ? name : getString(Ui.detail(state)))
                .setContentIntent(open)
                .addAction(new Notification.Action.Builder(null,
                        getString(muted ? R.string.unmute : R.string.mute), mute).build())
                .addAction(new Notification.Action.Builder(null, getString(R.string.stop), quit).build())
                .setOnlyAlertOnce(true)
                .setOngoing(true)
                .build();
    }

    /**
     * The computer removes noise, so the raw microphone sounds best. To remove ambient
     * sound, the phone's call mode helps: it uses all microphones to focus on the voice.
     */
    private static final class Mic {
        final AudioRecord record;
        final boolean clean;
        private NoiseSuppressor suppressor;
        private AcousticEchoCanceler canceler;

        @SuppressWarnings("MissingPermission") // the activity asks before starting us
        Mic(boolean clean) {
            this.clean = clean;
            int min = AudioRecord.getMinBufferSize(Protocol.RATE,
                    AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
            record = new AudioRecord(
                    clean ? MediaRecorder.AudioSource.VOICE_COMMUNICATION
                          : MediaRecorder.AudioSource.VOICE_RECOGNITION,
                    Protocol.RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    Math.max(min, Protocol.SAMPLES * 2 * 4));
            if (clean) {
                int session = record.getAudioSessionId();
                if (NoiseSuppressor.isAvailable()) suppressor = NoiseSuppressor.create(session);
                if (AcousticEchoCanceler.isAvailable()) canceler = AcousticEchoCanceler.create(session);
                if (suppressor != null) suppressor.setEnabled(true);
                if (canceler != null) canceler.setEnabled(true);
            }
            record.startRecording();
            if (record.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) {
                release();
                throw new IllegalStateException("microphone unavailable");
            }
        }

        void release() {
            if (suppressor != null) suppressor.release();
            if (canceler != null) canceler.release();
            record.release();
        }
    }

    private void stream(String wanted, String address, boolean fixed, boolean usb) {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);
        Mic mic = null;
        CameraStreamer camera = new CameraStreamer(this);
        InetAddress initial = null;
        try {
            if (address != null) initial = InetAddress.getByName(address);
        } catch (Exception e) {
            if (fixed) failed = true;
        }
        try (Link link = new Link(Build.MODEL, wanted, initial, fixed, usb)) {
            if (failed) throw new IllegalArgumentException("bad address");
            mic = new Mic(false);

            byte[] out = new byte[Protocol.HEADER + Protocol.SAMPLES * 2];
            boolean confirmed = false;
            while (!stop) {
                // PCM bytes are little-endian on every Android ABI, as the protocol wants.
                for (int got = 0; got < Protocol.SAMPLES * 2; ) {
                    int n = mic.record.read(out, Protocol.HEADER + got, Protocol.SAMPLES * 2 - got);
                    if (n <= 0) throw new IllegalStateException("read failed: " + n);
                    got += n;
                }
                long now = SystemClock.elapsedRealtime();
                for (int[] c; (c = commands.poll()) != null; ) link.set(c[0], c[1]);
                link.tick(now);
                link.audio(out, now);

                Link.State next = link.state(now);
                int peak = 0;
                for (int i = Protocol.HEADER; next == Link.State.LIVE && i < out.length; i += 2) {
                    peak = Math.max(peak, Math.abs((short) ((out[i] & 255) | out[i + 1] << 8)));
                }
                // the computer boosts the voice; show roughly what it will hear
                level = (float) Math.min(1, Math.sqrt(peak / 32768f) * 1.6);
                if (next == Link.State.LIVE) {
                    confirmed = true;
                    if (since == 0) since = now;
                }
                noise = link.get(Protocol.KEY_NOISE);
                boost = link.get(Protocol.KEY_BOOST);
                ambient = link.get(Protocol.KEY_AMBIENT);
                filter = link.get(Protocol.KEY_FILTER);
                mode = link.get(Protocol.KEY_MODE);
                loss = link.loss();
                for (int key = 1; key < Protocol.KEYS; key++) settings[key] = link.get(key);
                boolean reachable = next == Link.State.LIVE || next == Link.State.MUTED
                        || next == Link.State.NO_OUTPUT;
                camera.sync(reachable && settings[Protocol.KEY_CAMERA] == 1, link.address(), settings);
                if (confirmed && mic.clean != (ambient != 0)) {   // ambient removal switched
                    boolean clean = ambient != 0;
                    mic.release();
                    mic = null;
                    mic = new Mic(clean);
                }
                String name = link.computer();
                if (next != state || link.muted() != muted
                        || (name != null && !name.equals(computer))) {
                    state = next;
                    muted = link.muted();
                    computer = name;
                    getSystemService(NotificationManager.class).notify(1, notification());
                }
            }
        } catch (Exception e) {
            failed = true;
        } finally {
            if (mic != null) mic.release();
            camera.close();
            level = 0;
        }
        if (failed) stopSelf();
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
        // a late notify() from the thread must not outlive the service
        getSystemService(NotificationManager.class).cancel(1);
        running = false;
    }
}
