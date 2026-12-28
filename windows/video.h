/* The camera: JPEG frames arrive over TCP and are shown in their own window.
   A frame is: length of the JPEG (uint32, little-endian), rotation in quarter
   turns clockwise (1 byte), the JPEG. Included once by main.c. */
#define VIDEO_CLASS  L"VoXCamVideo"
#define WM_APP_FRAME (WM_APP + 3)
#define VIDEO_MAX    (8 * 1024 * 1024)

static void change(int key, int value);        /* ui.h */

static CRITICAL_SECTION video_lock;     /* guards frame, frame_w, frame_h */
static uint32_t *frame;
static int frame_w, frame_h;
static HWND video_window;
static volatile LONG frame_posted;
static volatile LONG mirror, turns, on_top, color;   /* chosen on the PC */
static volatile LONG frames_shown;      /* for the frame rate in the title */

static const GUID jpeg_encoder =
    { 0x557cf401, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };

#include "record.h"

/* Black and white, sepia or negative. */
static void video_color(uint32_t *p, size_t n, int kind) {
    for (size_t i = 0; kind && i < n; i++) {
        uint32_t c = p[i];
        if (kind == 3) { p[i] = ~c; continue; }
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
                EnterCriticalSection(&video_lock);
                free(frame);
                frame = out;
                frame_w = ow;
                frame_h = oh;
                LeaveCriticalSection(&video_lock);
                if (!InterlockedExchange(&frame_posted, 1))
                    PostMessageW(video_window, WM_APP_FRAME, 0, 0);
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

static void video_paint(HWND w) {
    PAINTSTRUCT ps;
    RECT r;
    HDC dc = BeginPaint(w, &ps);
    GetClientRect(w, &r);
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    EnterCriticalSection(&video_lock);
    if (frame) {
        float k = (float)r.right / frame_w, ky = (float)r.bottom / frame_h;
        if (ky < k) k = ky;
        int dw = (int)(frame_w * k), dh = (int)(frame_h * k);
        int x = (r.right - dw) / 2, y = (r.bottom - dh) / 2;
        BITMAPINFO info = { .bmiHeader = { sizeof(BITMAPINFOHEADER), frame_w, -frame_h, 1, 32, BI_RGB } };
        SetStretchBltMode(dc, COLORONCOLOR);  /* HALFTONE is too slow for live video */
        StretchDIBits(dc, x, y, dw, dh, 0, 0, frame_w, frame_h, frame, &info, DIB_RGB_COLORS, SRCCOPY);
        ExcludeClipRect(dc, x, y, x + dw, y + dh);
    }
    LeaveCriticalSection(&video_lock);
    FillRect(dc, &r, black);
    EndPaint(w, &ps);
}

static void video_fullscreen(HWND w) {
    static WINDOWPLACEMENT before = { .length = sizeof before };
    LONG style = GetWindowLongW(w, GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW) {
        MONITORINFO mi = { .cbSize = sizeof mi };
        GetWindowPlacement(w, &before);
        GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongW(w, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(w, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(w, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(w, &before);
        SetWindowPos(w, on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED);
    }
}

static LRESULT CALLBACK video_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_APP_FRAME:
        InterlockedExchange(&frame_posted, 0);
        InvalidateRect(w, NULL, FALSE);
        UpdateWindow(w);                 /* show it now, not when the queue is empty */
        return 0;
    case WM_PAINT:
        video_paint(w);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_LBUTTONDBLCLK:
        video_fullscreen(w);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_F11 || (wp == VK_ESCAPE && !(GetWindowLongW(w, GWL_STYLE) & WS_OVERLAPPEDWINDOW)))
            video_fullscreen(w);
        return 0;
    case WM_CLOSE:                       /* closing the window turns the camera off */
        change(VM_KEY_CAMERA, 0);
        ShowWindow(w, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static void video_init(HINSTANCE inst) {
    WNDCLASSW wc = { 0 };
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = video_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = VIDEO_CLASS;
    RegisterClassW(&wc);
    video_window = CreateWindowW(VIDEO_CLASS, L"VoXCam Camera", WS_OVERLAPPEDWINDOW,
                                 CW_USEDEFAULT, CW_USEDEFAULT, 960, 580, NULL, NULL, inst, NULL);
}

static void video_topmost(void) {
    SetWindowPos(video_window, on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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

/* Size, frame rate and recording state, once a second. */
static void video_title(void) {
    static DWORD last;
    DWORD now = GetTickCount(), passed = now - last;
    wchar_t title[128];
    if (passed < 1000 || !IsWindowVisible(video_window)) return;
    last = now;
    int fps = (int)(InterlockedExchange(&frames_shown, 0) * 1000 / passed);
    swprintf(title, 128, L"VoXCam Camera — %d×%d · %d fps%ls", frame_w, frame_h, fps,
             recording ? L" · REC" : L"");
    SetWindowTextW(video_window, title);
}

/* Called regularly by the UI: shows the window while there is a picture. */
static void video_sync(void) {
    int want = enabled && extra[VM_KEY_CAMERA] && phone_connected();
    if (want && frame && !IsWindowVisible(video_window)) ShowWindow(video_window, SW_SHOWNOACTIVATE);
    if (!want && (frame || IsWindowVisible(video_window))) {
        ShowWindow(video_window, SW_HIDE);
        video_clear();
        record_stop();
        recording = 0;
    }
    video_title();
}
