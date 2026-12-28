package io.github.imaboli.voxcam;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.ImageFormat;
import android.graphics.Rect;
import android.graphics.YuvImage;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.media.Image;
import android.media.ImageReader;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.util.Range;
import android.util.Rational;
import android.util.Size;
import android.view.OrientationEventListener;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.util.ArrayDeque;
import java.util.Collections;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

/**
 * Camera frames to the computer as JPEG over TCP. Only the newest picture is encoded,
 * and only a few are on the way, so a slow network drops frames instead of adding delay. Use sync() and close() from one thread.
 */
final class CameraStreamer {
    private static final int[] HEIGHTS = {360, 480, 720, 1080, 1440, 2160};
    private static final int[] RATES = {15, 24, 30, 60, 90, 120};
    private static final int[] QUALITY = {45, 70, 88};

    private static final int[] BALANCE = {CaptureRequest.CONTROL_AWB_MODE_AUTO,
            CaptureRequest.CONTROL_AWB_MODE_INCANDESCENT, CaptureRequest.CONTROL_AWB_MODE_FLUORESCENT,
            CaptureRequest.CONTROL_AWB_MODE_DAYLIGHT, CaptureRequest.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT};

    private static final int WORKERS =
            Math.max(2, Math.min(4, Runtime.getRuntime().availableProcessors() - 2));

    private final Context context;
    private final OrientationEventListener orientation;
    private volatile int tilt;      // how the phone is held, in degrees
    private Stream stream;
    private String running = "";
    private long retry;

    CameraStreamer(Context context) {
        this.context = context;
        orientation = new OrientationEventListener(context) {
            @Override
            public void onOrientationChanged(int degrees) {
                if (degrees != ORIENTATION_UNKNOWN) tilt = (degrees + 45) / 90 * 90 % 360;
            }
        };
    }

    /** Starts, stops or adjusts the camera to match the settings (by Protocol.KEY_*). */
    void sync(boolean on, InetAddress computer, int[] settings) {
        String want = on && computer != null ? computer.getHostAddress() + " "
                + settings[Protocol.KEY_FACING] + settings[Protocol.KEY_RES]
                + settings[Protocol.KEY_FPS] + settings[Protocol.KEY_QUALITY] : "";
        long now = SystemClock.elapsedRealtime();
        boolean broken = stream != null && stream.failed && now >= retry;
        if (!want.equals(running) || broken) {
            stop();
            running = want;
            if (!want.isEmpty()) {
                retry = now + 2000;
                orientation.enable();
                stream = new Stream(computer, settings.clone());
            }
        }
        if (stream != null) {
            stream.adjust(settings[Protocol.KEY_TORCH], settings[Protocol.KEY_ZOOM],
                    settings[Protocol.KEY_EXPOSURE], settings[Protocol.KEY_WB]);
        }
    }

    void close() {
        stop();
        running = "";
    }

    private void stop() {
        if (stream == null) return;
        stream.close();
        stream = null;
        orientation.disable();
    }

    private final class Stream {
        volatile boolean failed;
        private volatile boolean closed;
        private final int[] settings;
        private final HandlerThread thread = new HandlerThread("voxcam:camera");
        private final Handler handler;
        private final BlockingQueue<Raw> queue = new ArrayBlockingQueue<>(1);   // the newest only
        private final Thread sender;
        // the camera thread only, from here on
        private CameraDevice device;
        private CameraCaptureSession session;
        private CaptureRequest.Builder request;
        private CameraCharacteristics info;
        private ImageReader reader;
        private long nextFrame;
        private int torch, zoom, exposure, balance;

        Stream(InetAddress computer, int[] settings) {
            this.settings = settings;
            torch = settings[Protocol.KEY_TORCH];
            zoom = settings[Protocol.KEY_ZOOM];
            exposure = settings[Protocol.KEY_EXPOSURE];
            balance = settings[Protocol.KEY_WB];
            thread.start();
            handler = new Handler(thread.getLooper());
            sender = new Thread(() -> send(computer));
            sender.start();
            handler.post(this::open);
        }

        @SuppressLint("MissingPermission")
        private void open() {
            try {
                CameraManager manager = context.getSystemService(CameraManager.class);
                int facing = settings[Protocol.KEY_FACING] == 1
                        ? CameraCharacteristics.LENS_FACING_FRONT : CameraCharacteristics.LENS_FACING_BACK;
                String id = null;
                for (String each : manager.getCameraIdList()) {
                    Integer f = manager.getCameraCharacteristics(each).get(CameraCharacteristics.LENS_FACING);
                    if (id == null || f != null && f == facing) {
                        id = each;
                        if (f != null && f == facing) break;
                    }
                }
                info = manager.getCameraCharacteristics(id);
                Size size = size(info.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP));
                reader = ImageReader.newInstance(size.getWidth(), size.getHeight(), ImageFormat.YUV_420_888, 3);
                reader.setOnImageAvailableListener(this::frame, handler);
                manager.openCamera(id, new CameraDevice.StateCallback() {
                    @Override
                    public void onOpened(CameraDevice camera) {
                        if (closed) {
                            camera.close();
                            return;
                        }
                        device = camera;
                        configure();
                    }

                    @Override
                    public void onDisconnected(CameraDevice camera) {
                        camera.close();
                        failed = true;
                    }

                    @Override
                    public void onError(CameraDevice camera, int error) {
                        camera.close();
                        failed = true;
                    }
                }, handler);
            } catch (Exception e) {
                failed = true;
            }
        }

        /** The size closest to the wanted height, preferring 16:9. */
        private Size size(StreamConfigurationMap map) {
            int height = HEIGHTS[settings[Protocol.KEY_RES]];
            int fastest = 30;
            for (Range<Integer> r : info.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)) {
                fastest = Math.max(fastest, r.getUpper());
            }
            int rate = Math.min(RATES[settings[Protocol.KEY_FPS]], fastest);
            Size best = null;
            long bestScore = Long.MAX_VALUE;
            for (Size s : map.getOutputSizes(ImageFormat.YUV_420_888)) {
                boolean slow = rate > 30 && map.getOutputMinFrameDuration(ImageFormat.YUV_420_888, s)
                        > 1_000_000_000L / rate + 1_000_000;
                long score = (slow ? 1_000_000_000L : 0) + Math.abs(s.getHeight() - height) * 10000L
                        + Math.abs(s.getWidth() - height * 16 / 9);
                if (score < bestScore) {
                    best = s;
                    bestScore = score;
                }
            }
            return best;
        }

        @SuppressWarnings("deprecation") // the replacement needs Android 9
        private void configure() {
            try {
                request = device.createCaptureRequest(CameraDevice.TEMPLATE_RECORD);
                request.addTarget(reader.getSurface());
                int rate = RATES[settings[Protocol.KEY_FPS]];
                Range<Integer> best = null;
                Range<Integer>[] ranges = info.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
                for (Range<Integer> r : ranges) {
                    if (best == null || Math.abs(r.getUpper() - rate) < Math.abs(best.getUpper() - rate)
                            || r.getUpper().equals(best.getUpper()) && r.getLower() > best.getLower()) {
                        best = r;
                    }
                }
                if (best != null) request.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, best);
                // stabilisation holds frames back
                request.set(CaptureRequest.CONTROL_VIDEO_STABILIZATION_MODE,
                        CaptureRequest.CONTROL_VIDEO_STABILIZATION_MODE_OFF);
                device.createCaptureSession(Collections.singletonList(reader.getSurface()),
                        new CameraCaptureSession.StateCallback() {
                            @Override
                            public void onConfigured(CameraCaptureSession s) {
                                session = s;
                                repeat();
                            }

                            @Override
                            public void onConfigureFailed(CameraCaptureSession s) {
                                failed = true;
                            }
                        }, handler);
            } catch (CameraAccessException | RuntimeException e) {
                failed = true;
            }
        }

        private void repeat() {
            if (closed || session == null) return;
            try {
                request.set(CaptureRequest.FLASH_MODE, torch == 1
                        ? CaptureRequest.FLASH_MODE_TORCH : CaptureRequest.FLASH_MODE_OFF);
                Rect full = info.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE);
                Float max = info.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
                float times = Math.min(1 << zoom, max == null ? 1 : max);
                int w = (int) (full.width() / times), h = (int) (full.height() / times);
                int x = (full.width() - w) / 2, y = (full.height() - h) / 2;
                request.set(CaptureRequest.SCALER_CROP_REGION, new Rect(x, y, x + w, y + h));
                // brightness: -2..+2 stops, within what this camera can do
                Range<Integer> limits = info.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE);
                Rational unit = info.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_STEP);
                if (limits != null && unit != null && unit.floatValue() > 0) {
                    request.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION,
                            limits.clamp(Math.round((exposure - 2) / unit.floatValue())));
                }
                int mode = BALANCE[balance];
                int[] modes = info.get(CameraCharacteristics.CONTROL_AWB_AVAILABLE_MODES);
                for (int each : modes) {
                    if (each == mode) request.set(CaptureRequest.CONTROL_AWB_MODE, mode);
                }
                session.setRepeatingRequest(request.build(), null, handler);
            } catch (CameraAccessException | RuntimeException e) {
                failed = true;
            }
        }

        void adjust(int newTorch, int newZoom, int newExposure, int newBalance) {
            handler.post(() -> {
                if (newTorch == torch && newZoom == zoom && newExposure == exposure
                        && newBalance == balance) return;
                torch = newTorch;
                zoom = newZoom;
                exposure = newExposure;
                balance = newBalance;
                repeat();
            });
        }

        private void frame(ImageReader from) {
            try (Image image = from.acquireLatestImage()) {
                if (image == null || closed) return;
                long now = SystemClock.elapsedRealtime();
                long step = 1000 / RATES[settings[Protocol.KEY_FPS]];
                if (now < nextFrame - step / 4) return;
                nextFrame = Math.max(nextFrame + step, now);

                Integer sensor = info.get(CameraCharacteristics.SENSOR_ORIENTATION);
                int held = settings[Protocol.KEY_FACING] == 1 ? 360 - tilt : tilt;
                Raw raw = new Raw(nv21(image), image.getWidth(), image.getHeight(),
                        (sensor + held) % 360 / 90);
                queue.poll();           // an older one that was not sent is stale
                queue.offer(raw);
            } catch (RuntimeException e) {
                failed = true;
            }
        }

        private byte[] encode(Raw raw) {
            ByteArrayOutputStream out = new ByteArrayOutputStream(raw.width * raw.height / 4);
            out.write(new byte[5], 0, 5);
            new YuvImage(raw.pixels, ImageFormat.NV21, raw.width, raw.height, null).compressToJpeg(
                    new Rect(0, 0, raw.width, raw.height), QUALITY[settings[Protocol.KEY_QUALITY]], out);
            byte[] packet = out.toByteArray();
            int length = packet.length - 5;
            for (int i = 0; i < 4; i++) packet[i] = (byte) (length >> 8 * i);
            packet[4] = (byte) raw.turns;
            return packet;
        }

        private void send(InetAddress computer) {
            ExecutorService encoders = Executors.newFixedThreadPool(WORKERS);
            ArrayDeque<Future<byte[]>> encoding = new ArrayDeque<>();   // oldest first
            try (Socket socket = new Socket()) {
                socket.setTcpNoDelay(true);
                socket.connect(new InetSocketAddress(computer, Protocol.VIDEO_PORT), 2000);
                socket.setSoTimeout(3000);
                OutputStream out = socket.getOutputStream();
                InputStream in = socket.getInputStream();
                int onTheWay = 0;
                while (!closed) {
                    // the computer answers one byte per frame it has shown
                    while (onTheWay > 0 && (onTheWay >= 4 || in.available() > 0)) {
                        if (in.read() < 0) throw new IOException("closed");
                        onTheWay--;
                    }
                    if (encoding.size() < WORKERS) {
                        Raw raw = queue.poll(encoding.isEmpty() ? 200 : 2, TimeUnit.MILLISECONDS);
                        if (raw != null) encoding.add(encoders.submit(() -> encode(raw)));
                    }
                    while (!encoding.isEmpty()
                            && (encoding.peek().isDone() || encoding.size() >= WORKERS)) {
                        out.write(encoding.poll().get());
                        onTheWay++;
                    }
                }
            } catch (IOException | InterruptedException | ExecutionException | RuntimeException e) {
                failed = true;
            } finally {
                encoders.shutdownNow();
            }
        }

        void close() {
            closed = true;
            handler.post(() -> {
                if (device != null) device.close();
                if (reader != null) reader.close();
            });
            thread.quitSafely();
            sender.interrupt();
        }
    }

    /** One picture from the camera, waiting to be encoded. */
    private static final class Raw {
        final byte[] pixels;
        final int width, height, turns;

        Raw(byte[] pixels, int width, int height, int turns) {
            this.pixels = pixels;
            this.width = width;
            this.height = height;
            this.turns = turns;
        }
    }

    /** Android's three planes, packed the way YuvImage wants them. */
    private static byte[] nv21(Image image) {
        int w = image.getWidth(), h = image.getHeight();
        byte[] out = new byte[w * h * 3 / 2];
        Image.Plane[] planes = image.getPlanes();
        ByteBuffer y = planes[0].getBuffer();
        for (int row = 0; row < h; row++) {
            y.position(row * planes[0].getRowStride());
            y.get(out, row * w, w);
        }
        ByteBuffer u = planes[1].getBuffer(), v = planes[2].getBuffer();
        int stride = planes[2].getRowStride(), step = planes[2].getPixelStride();
        int at = w * h;
        // Usually the chroma is already interleaved as V,U: copy whole rows.
        boolean interleaved = step == 2 && planes[1].getRowStride() == stride;
        for (int row = 0; row < h / 2; row++) {
            if (interleaved) {
                v.position(row * stride);
                v.get(out, at, w - 1);
                out[at + w - 1] = u.get(row * stride + w - 2);
                at += w;
                continue;
            }
            for (int col = 0; col < w / 2; col++) {
                out[at++] = v.get(row * stride + col * step);
                out[at++] = u.get(row * planes[1].getRowStride() + col * planes[1].getPixelStride());
            }
        }
        return out;
    }
}
