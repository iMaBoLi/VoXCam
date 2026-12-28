/* The camera: JPEG frames arrive over TCP and go to the virtual camera.
   A frame is: length of the JPEG (uint32, little-endian), rotation in quarter
   turns clockwise (1 byte), the JPEG. Included once by main.c. */
#define VIDEO_MAX    (8 * 1024 * 1024)

static CRITICAL_SECTION video_lock;     /* guards frame, frame_w, frame_h */
static uint32_t *frame;
static int frame_w, frame_h;
static volatile LONG mirror, turns, color;     /* chosen on the PC */
static volatile LONG video_fps;
static volatile LONG vcam_installed;
static volatile LONG frames_shown;      /* for the frame rate in the title */

static const GUID jpeg_encoder =
    { 0x557cf401, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };

#include "record.h"
#include "vcam.h"

/* The colour filters, in the order of color_names (ui.h). */
static int clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static void video_color(uint32_t *p, size_t n, int kind) {
    for (size_t i = 0; kind && i < n; i++) {
        uint32_t c = p[i];
        if (kind == 3) { p[i] = ~c; continue; }
        if (kind >= 4) {
            int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
            if (kind == 4) { r += 22; g += 6; b -= 22; }
            else if (kind == 5) { r -= 22; b += 26; }
            else if (kind == 6) {               /* more saturation */
                int y = (r * 77 + g * 150 + b * 29) >> 8;
                r = y + (r - y) * 3 / 2; g = y + (g - y) * 3 / 2; b = y + (b - y) * 3 / 2;
            } else { r = r * 7 / 8 + 34; g = g * 7 / 8 + 22; b = b * 3 / 4 + 24; }
            p[i] = (uint32_t)(clip(r) << 16 | clip(g) << 8 | clip(b));
            continue;
        }
        int grey = (((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8;
        int r = grey, g = grey, b = grey;
        if (kind == 2) {
            r = grey + 40 > 255 ? 255 : grey + 40;
            g = grey + 15 > 255 ? 255 : grey + 15;
            b = grey < 20 ? 0 : grey - 20;
        }
        p[i] = (uint32_t)(r << 16 | g << 8 | b);
    }
}

static void video_clear(void) {
    EnterCriticalSection(&video_lock);
    free(frame);
    frame = NULL;
    frame_w = frame_h = 0;
    LeaveCriticalSection(&video_lock);
}

/* Decodes one JPEG, turns and mirrors it, and makes it the current frame. */
static void video_decode(const uint8_t *jpeg, int size, int rotation) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    IStream *stream = NULL;
    GpBitmap *bitmap = NULL;
    UINT w = 0, h = 0;
    if (!memory) return;
    memcpy(GlobalLock(memory), jpeg, size);
    GlobalUnlock(memory);
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) { GlobalFree(memory); return; }
    if (!GdipCreateBitmapFromStream(stream, &bitmap)) {
        GdipGetImageWidth((GpImage *)bitmap, &w);
        GdipGetImageHeight((GpImage *)bitmap, &h);
        Rect all = { 0, 0, (INT)w, (INT)h };
        BitmapData data;
        if (w && h && w <= 4096 && h <= 4096 &&
            !GdipBitmapLockBits(bitmap, &all, ImageLockModeRead, PixelFormat32bppRGB, &data)) {
            int q = (rotation + turns) & 3, flip = mirror;
            int ow = q & 1 ? (int)h : (int)w, oh = q & 1 ? (int)w : (int)h;
            uint32_t *out = malloc((size_t)ow * oh * 4);
            for (int y = 0; out && y < oh; y++) {
                if (!q && !flip) {           /* unchanged: whole rows at once */
                    memcpy(out + (size_t)y * ow, (const uint8_t *)data.Scan0 + (ptrdiff_t)y * data.Stride,
                           (size_t)ow * 4);
                    continue;
                }
                for (int x = 0; x < ow; x++) {
                    int mx = flip ? ow - 1 - x : x, sx, sy;
                    if (q == 0) { sx = mx; sy = y; }
                    else if (q == 1) { sx = y; sy = (int)h - 1 - mx; }
                    else if (q == 2) { sx = (int)w - 1 - mx; sy = (int)h - 1 - y; }
                    else { sx = (int)w - 1 - y; sy = mx; }
                    out[(size_t)y * ow + x] =
                        ((const uint32_t *)((const uint8_t *)data.Scan0 + (ptrdiff_t)sy * data.Stride))[sx];
                }
            }
            GdipBitmapUnlockBits(bitmap, &data);
            if (out) {
                int kind = color;
                video_color(out, (size_t)ow * oh, kind);
                /* the phone's own JPEG will do when nothing was changed */
                record_frame(out, ow, oh, q || flip || kind ? NULL : jpeg, size);
                InterlockedIncrement(&frames_shown);
                vcam_send(out, ow, oh);
                EnterCriticalSection(&video_lock);
                free(frame);
                frame = out;
                frame_w = ow;
                frame_h = oh;
                LeaveCriticalSection(&video_lock);
            }
        }
        GdipDisposeImage((GpImage *)bitmap);
    }
    IStream_Release(stream);
}

static int read_all(SOCKET s, void *out, int size) {
    for (int got = 0; got < size; ) {
        int n = recv(s, (char *)out + got, size - got, 0);
        if (n <= 0) return 0;
        got += n;
    }
    return 1;
}

static SOCKET listen_tcp(int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) || listen(s, 4)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

/* Only the phone of the current session (or the USB cable) may send video. */
static unsigned __stdcall video_thread(void *arg) {
    SOCKET server = (SOCKET)(UINT_PTR)arg;
    uint8_t *jpeg = malloc(VIDEO_MAX);
    while (jpeg) {
        struct sockaddr_in from;
        int fromlen = sizeof from;
        SOCKET s = accept(server, (struct sockaddr *)&from, &fromlen);
        if (s == INVALID_SOCKET) { Sleep(200); continue; }
        DWORD timeout = 4000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
        BOOL now = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&now, sizeof now);
        uint32_t ip = from.sin_addr.s_addr;
        while (enabled && extra[VM_KEY_CAMERA] && phone_connected() &&
               (ip == (uint32_t)owner_ip || ip == htonl(INADDR_LOOPBACK))) {
            uint8_t head[5];
            if (!read_all(s, head, 5)) break;
            uint32_t size = head[0] | head[1] << 8 | head[2] << 16 | (uint32_t)head[3] << 24;
            if (!size || size > VIDEO_MAX || !read_all(s, jpeg, (int)size)) break;
            video_decode(jpeg, (int)size, head[4] & 3);
            /* one byte back per frame: the phone never queues more than two */
            if (send(s, "k", 1, 0) != 1) break;
        }
        closesocket(s);
    }
    return 0;
}

/* The current picture as a JPEG in Pictures\VoXCam. */
static void video_snapshot(void) {
    wchar_t path[MAX_PATH + 64];
    GpBitmap *bitmap = NULL;
    if (!media_path(path, L"jpg")) return;
    EnterCriticalSection(&video_lock);
    if (frame && !GdipCreateBitmapFromScan0(frame_w, frame_h, frame_w * 4, PixelFormat32bppRGB,
                                            (BYTE *)frame, &bitmap)) {
        GdipSaveImageToFile((GpImage *)bitmap, path, &jpeg_encoder, NULL);
        GdipDisposeImage((GpImage *)bitmap);
    }
    LeaveCriticalSection(&video_lock);
}

/* Called regularly by the UI: counts the frame rate and drops an old picture. */
static void video_sync(void) {
    static DWORD last;
    DWORD now = GetTickCount(), passed = now - last;
    if (passed >= 1000) {
        video_fps = (LONG)(InterlockedExchange(&frames_shown, 0) * 1000 / passed);
        last = now;
    }
    /* an app opened the camera: turn the phone's on, and off again afterwards */
    static int was_wanted, turned_on, lens = -1;
    int front = -1;             /* -1: the app does not choose a lens */
    int wanted = phone_connected() && vcam_wanted(&front);
    if (!wanted) lens = -1;
    else if (front >= 0 && front != lens) apply(VM_KEY_FACING, lens = front);
    if (wanted && !was_wanted && !extra[VM_KEY_CAMERA]) {
        apply(VM_KEY_CAMERA, 1);
        turned_on = 1;
    } else if (!wanted && was_wanted && turned_on) {
        apply(VM_KEY_CAMERA, 0);
        turned_on = 0;
    }
    was_wanted = wanted;
    if (!(enabled && extra[VM_KEY_CAMERA] && phone_connected()) && (frame || recording)) {
        video_clear();
        recording = 0;
        record_stop();
    }
}
