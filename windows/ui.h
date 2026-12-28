/* The window, its popup menus and the tray icon. Included once by main.c.
   Coordinates are logical pixels of a 780x576 canvas, scaled to the monitor. */
#define WINDOW_CLASS L"VoXCam"
#define MENU_CLASS   L"VoXCamMenu"
#define APP_VERSION  L"v1.0.0"
#define WM_APP_SHOW  (WM_APP + 1)
#define WM_APP_TRAY  (WM_APP + 2)
#define UI_W 780
#define UI_H 576
#define POWER_X 195
#define POWER_Y 172
#define WAVES 48
#define HOTKEY_MUTE 1
#define FRAME_MS 16

/* The palette shared with the Android app. */
#define C_BG     0xFF0B0D1A
#define C_BG2    0xFF1B1440
#define C_CARD   0xFF1A1E33
#define C_OFF    0xFF2A2F4A
#define C_TEXT   0xFFF1F3FF
#define C_MUTED  0xFF8B91B5
#define C_VIOLET 0xFF7C5CFF
#define C_CYAN   0xFF22D3EE
#define C_PINK   0xFFF472B6
#define C_GREEN  0xFF34D399
#define C_AMBER  0xFFFBBF24
#define C_RED    0xFFF87171

/* Everything clickable. Groups are followed by one id per choice. */
enum {
    HIT_NONE, HIT_POWER, HIT_MUTE, HIT_STARTUP, HIT_AMBIENT, HIT_DEV_MIC, HIT_DEV_SPEAKERS,
    HIT_MODE, HIT_NOISE = HIT_MODE + 3, HIT_BOOST = HIT_NOISE + 3,
    HIT_FILTER = HIT_BOOST + 3, HIT_COUNT = HIT_FILTER + FX_COUNT
};

static HWND window;
static float scale = 1;
static int hover, held;
static float hovering[HIT_COUNT], pressing[HIT_COUNT];  /* animations, 0..1 */
static int ripple_id;
static float ripple_x, ripple_y, ripple_t = 1;
/* sliding highlights and switch knobs */
static float slide_mode, slide_noise, slide_boost, slide_filter_x, slide_filter_y;
static float slide_ambient, slide_startup, slide_mute, intro;
static float glow_phase, shown_level;
static float history[WAVES];          /* recent loudness, newest last */
static int starts_with_windows;
static wchar_t addresses[128];
static NOTIFYICONDATAW tray;

static void local_addresses(wchar_t *out, size_t cap) {
    ULONG size = 32768;
    IP_ADAPTER_ADDRESSES *all = malloc(size);
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG r = all ? GetAdaptersAddresses(AF_INET, flags, NULL, all, &size) : 1;
    if (r == ERROR_BUFFER_OVERFLOW) {
        free(all);
        all = malloc(size);
        r = all ? GetAdaptersAddresses(AF_INET, flags, NULL, all, &size) : 1;
    }
    out[0] = 0;
    for (IP_ADAPTER_ADDRESSES *a = r ? NULL : all; a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) {
            wchar_t ip[64];
            struct sockaddr_in *sa = (struct sockaddr_in *)u->Address.lpSockaddr;
            InetNtopW(AF_INET, &sa->sin_addr, ip, 64);
            size_t used = wcslen(out);
            if (used + wcslen(ip) + 6 < cap)
                swprintf(out + used, cap - used, L"%ls%ls", used ? L"  ·  " : L"", ip);
        }
    }
    free(all);
}

/* ---- layout: one place for drawing and clicking ------------------------- */

static RectF box(float x, float y, float w, float h) {
    RectF r = { x, y, w, h };
    return r;
}

static RectF rect_of(int id) {
    if (id >= HIT_FILTER) {
        int i = id - HIT_FILTER;
        return box(402 + (i % 4) * 88.5f, 432 + (i / 4) * 36.0f, 80.5f, 31);
    }
    if (id >= HIT_BOOST) return box(402 + (id - HIT_BOOST) * 115.3f, 358, 115.3f, 28);
    if (id >= HIT_NOISE) return box(402 + (id - HIT_NOISE) * 115.3f, 230, 115.3f, 28);
    if (id >= HIT_MODE) return box(402 + (id - HIT_MODE) * 118.0f, 44, 110, 80);
    switch (id) {
    case HIT_POWER: return box(POWER_X - 72, POWER_Y - 72, 144, 144);
    case HIT_MUTE: return box(40, 396, 310, 46);
    case HIT_STARTUP: return box(390, 518, 370, 42);
    case HIT_AMBIENT: return box(390, 276, 370, 46);
    case HIT_DEV_MIC: return box(402, 132, 346, 26);
    case HIT_DEV_SPEAKERS: return box(402, 161, 346, 26);
    }
    return box(0, 0, 0, 0);
}

/* ---- drawing ----------------------------------------------------------- */

static ARGB alpha(ARGB color, float a) {
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return (color & 0x00FFFFFF) | (ARGB)((color >> 24) * a) << 24;
}

static ARGB mix(ARGB a, ARGB b, float t) {
    ARGB out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        float x = (a >> shift) & 255, y = (b >> shift) & 255;
        out |= (ARGB)(x + (y - x) * t + 0.5f) << shift;
    }
    return out;
}

static void round_path(GpPath *p, float x, float y, float w, float h, float r) {
    float d = r * 2;
    GdipAddPathArc(p, x, y, d, d, 180, 90);
    GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
    GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90);
    GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
    GdipClosePathFigure(p);
}

static void fill_round(GpGraphics *g, ARGB color, float x, float y, float w, float h, float r) {
    GpPath *p;
    GpSolidFill *b;
    GdipCreatePath(FillModeAlternate, &p);
    GdipCreateSolidFill(color, &b);
    round_path(p, x, y, w, h, r);
    GdipFillPath(g, (GpBrush *)b, p);
    GdipDeleteBrush((GpBrush *)b);
    GdipDeletePath(p);
}

static void stroke_round(GpGraphics *g, ARGB color, float width, float x, float y, float w, float h, float r) {
    GpPath *p;
    GpPen *pen;
    GdipCreatePath(FillModeAlternate, &p);
    GdipCreatePen1(color, width, UnitPixel, &pen);
    round_path(p, x, y, w, h, r);
    GdipDrawPath(g, pen, p);
    GdipDeletePen(pen);
    GdipDeletePath(p);
}

static void fill_circle(GpGraphics *g, ARGB color, float cx, float cy, float r) {
    GpSolidFill *b;
    GdipCreateSolidFill(color, &b);
    GdipFillEllipse(g, (GpBrush *)b, cx - r, cy - r, r * 2, r * 2);
    GdipDeleteBrush((GpBrush *)b);
}

static GpBrush *gradient(float x, float y, float size) {
    GpPointF a = { x, y }, b = { x + size, y + size };
    GpLineGradient *brush = NULL;
    GdipCreateLineBrush(&a, &b, C_VIOLET, C_CYAN, WrapModeTileFlipXY, &brush);
    return (GpBrush *)brush;
}

static void gradient_round(GpGraphics *g, float x, float y, float w, float h, float r) {
    GpBrush *b = gradient(x, y, w);
    GpPath *p;
    GdipCreatePath(FillModeAlternate, &p);
    round_path(p, x, y, w, h, r);
    GdipFillPath(g, b, p);
    GdipDeletePath(p);
    GdipDeleteBrush(b);
}

/* align: 0 left, 1 centre, 2 right */
static void text(GpGraphics *g, const wchar_t *s, float size, int bold, ARGB color,
                 float x, float y, float w, int align) {
    GpFontFamily *family = NULL;
    GpFont *font = NULL;
    GpStringFormat *format = NULL;
    GpSolidFill *brush = NULL;
    RectF at = { x, y, w, size * 1.6f };
    if (GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &family))
        GdipGetGenericFontFamilySansSerif(&family);
    GdipCreateFont(family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel, &font);
    GdipCreateStringFormat(StringFormatFlagsNoWrap, 0, &format);
    GdipSetStringFormatAlign(format, (StringAlignment)align);
    GdipSetStringFormatTrimming(format, StringTrimmingEllipsisCharacter);
    GdipCreateSolidFill(color, &brush);
    GdipDrawString(g, s, -1, font, &at, format, (GpBrush *)brush);
    GdipDeleteBrush((GpBrush *)brush);
    GdipDeleteStringFormat(format);
    GdipDeleteFont(font);
    GdipDeleteFontFamily(family);
}

static void line(GpGraphics *g, ARGB color, float width, float x1, float y1, float x2, float y2) {
    GpPen *pen;
    GdipCreatePen1(color, width, UnitPixel, &pen);
    GdipSetPenLineCap197819(pen, LineCapRound, LineCapRound, DashCapRound);
    GdipDrawLine(g, pen, x1, y1, x2, y2);
    GdipDeletePen(pen);
}

static void arc(GpGraphics *g, GpBrush *brush, ARGB color, float width,
                float cx, float cy, float r, float start, float sweep) {
    GpPen *pen;
    if (brush) GdipCreatePen2(brush, width, UnitPixel, &pen);
    else GdipCreatePen1(color, width, UnitPixel, &pen);
    GdipSetPenLineCap197819(pen, LineCapRound, LineCapRound, DashCapRound);
    GdipDrawArc(g, pen, cx - r, cy - r, r * 2, r * 2, start, sweep);
    GdipDeletePen(pen);
}

/* A translucent card with a hairline border and an optional title. */
static void card(GpGraphics *g, float x, float y, float w, float h, const wchar_t *title) {
    fill_round(g, 0x0EFFFFFF, x, y, w, h, 18);
    stroke_round(g, 0x18FFFFFF, 1, x, y, w, h, 18);
    if (title) text(g, title, 10.5f, 1, C_MUTED, x + 14, y + 8, w - 28, 0);
}

/* Buttons grow a little under the mouse and shrink while pressed. */
static GraphicsState begin_button(GpGraphics *g, int id) {
    GraphicsState state = 0;
    RectF r = rect_of(id);
    float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
    float grow = r.Width > 200 ? 0.015f : 0.045f;
    float s = 1 + grow * hovering[id] - 2 * grow * pressing[id];
    GdipSaveGraphics(g, &state);
    GdipTranslateWorldTransform(g, cx, cy, MatrixOrderPrepend);
    GdipScaleWorldTransform(g, s, s, MatrixOrderPrepend);
    GdipTranslateWorldTransform(g, -cx, -cy, MatrixOrderPrepend);
    return state;
}

/* The wave that spreads from where the button was clicked. */
static void end_button(GpGraphics *g, int id, float radius, GraphicsState state) {
    if (ripple_id == id && ripple_t < 1) {
        RectF r = rect_of(id);
        GpPath *p;
        GdipCreatePath(FillModeAlternate, &p);
        round_path(p, r.X, r.Y, r.Width, r.Height, radius);
        GdipSetClipPath(g, p, CombineModeIntersect);
        fill_circle(g, alpha(0x55FFFFFF, 1 - ripple_t), ripple_x, ripple_y,
                    8 + ripple_t * (r.Width + r.Height) * 0.8f);
        GdipDeletePath(p);
    }
    GdipRestoreGraphics(g, state);
}

/* A title and a row of choices; the highlight slides to the chosen one. */
static void segments(GpGraphics *g, float y, const wchar_t *title, const wchar_t *const *labels,
                     float slide, int chosen, int base) {
    card(g, 390, y, 370, 64, title);
    fill_round(g, 0x50000000, 398, y + 26, 354, 32, 16);
    float w = rect_of(base).Width;
    gradient_round(g, 402 + slide * w + 1, y + 28, w - 2, 28, 14);
    for (int i = 0; i < 3; i++) {
        RectF r = rect_of(base + i);
        GraphicsState state = begin_button(g, base + i);
        fill_round(g, alpha(0x20FFFFFF, hovering[base + i]), r.X + 1, r.Y, r.Width - 2, r.Height, 14);
        text(g, labels[i], 12.5f, i == chosen, i == chosen ? 0xFFFFFFFF : C_MUTED, r.X, r.Y + 5, r.Width, 1);
        end_button(g, base + i, 14, state);
    }
}

static void toggle_switch(GpGraphics *g, float x, float y, float on) {
    fill_round(g, mix(0xFF3A4064, C_VIOLET, on), x, y, 46, 24, 12);
    fill_round(g, alpha(C_CYAN, on * 0.45f), x + 23, y, 23, 24, 12);
    fill_circle(g, 0xFFFFFFFF, x + 12 + 22 * on, y + 12, 9);
}

static void icon_mic(GpGraphics *g, ARGB color, float cx, float cy) {
    fill_round(g, color, cx - 4, cy - 11, 8, 15, 4);
    arc(g, NULL, color, 2, cx, cy - 1, 8, 0, 180);
    line(g, color, 2, cx, cy + 7, cx, cy + 10);
    line(g, color, 2, cx - 4, cy + 10, cx + 4, cy + 10);
}

static void icon_speaker(GpGraphics *g, ARGB color, float cx, float cy) {
    fill_round(g, color, cx - 10, cy - 4, 6, 8, 1);
    for (int i = 0; i < 9; i++) line(g, color, 2, cx - 5, cy, cx + 1, cy - 9 + i * 2.25f);
    arc(g, NULL, color, 2, cx + 1, cy, 6, -50, 100);
    arc(g, NULL, color, 2, cx + 1, cy, 10.5f, -50, 100);
}

/* The app icon in small: a microphone on the gradient. */
static void logo(GpGraphics *g, float x, float y) {
    gradient_round(g, x, y, 36, 36, 10);
    icon_mic(g, 0xFFFFFFFF, x + 18, y + 18);
}

/* The three places the voice can go. */
static void mode_tiles(GpGraphics *g) {
    static const wchar_t *const names[] = { L"Voice & calls", L"Speakers", L"Both" };
    static const wchar_t *const hints[] = { L"Telegram, Discord", L"Play out loud", L"Mic + speakers" };
    card(g, 390, 16, 370, 178, L"OUTPUT MODE");
    float x = 402 + slide_mode * 118;
    for (int i = 3; i >= 1; i--)        /* glow */
        fill_round(g, alpha(C_VIOLET, 0.09f), x - i * 2, 44 - i * 2, 110 + i * 4, 80 + i * 4, 16 + i * 2);
    for (int i = 0; i < 3; i++) {
        RectF r = rect_of(HIT_MODE + i);
        fill_round(g, 0x50000000, r.X, r.Y, r.Width, r.Height, 14);
    }
    gradient_round(g, x, 44, 110, 80, 14);
    for (int i = 0; i < 3; i++) {
        RectF r = rect_of(HIT_MODE + i);
        int chosen = output_mode == i;
        ARGB color = chosen ? 0xFFFFFFFF : C_MUTED;
        float cx = r.X + r.Width / 2;
        GraphicsState state = begin_button(g, HIT_MODE + i);
        fill_round(g, alpha(0x1CFFFFFF, hovering[HIT_MODE + i]), r.X, r.Y, r.Width, r.Height, 14);
        float bounce = 3 * hovering[HIT_MODE + i];
        if (i == VM_MODE_MIC) icon_mic(g, color, cx, r.Y + 22 - bounce);
        else if (i == VM_MODE_SPEAKERS) icon_speaker(g, color, cx, r.Y + 22 - bounce);
        else {
            icon_mic(g, color, cx - 13, r.Y + 22 - bounce);
            icon_speaker(g, color, cx + 12, r.Y + 22 - bounce);
        }
        text(g, names[i], 12.5f, 1, chosen ? 0xFFFFFFFF : C_TEXT, r.X, r.Y + 39, r.Width, 1);
        text(g, hints[i], 10.5f, 0, chosen ? 0xDDFFFFFF : C_MUTED, r.X, r.Y + 57, r.Width, 1);
        end_button(g, HIT_MODE + i, 14, state);
    }

    for (int sink = 0; sink < SINKS; sink++) {
        int id = HIT_DEV_MIC + sink, used = sink_wanted(sink);
        RectF r = rect_of(id);
        const wchar_t *name = selected_name[sink][0] ? selected_name[sink]
                            : sink == SINK_MIC ? L"No virtual cable — install VB-CABLE" : L"Windows default";
        float dim = used ? 1 : 0.45f;
        GraphicsState state = begin_button(g, id);
        fill_round(g, alpha(mix(0x30000000, 0x40FFFFFF, hovering[id] * 0.5f), 1), r.X, r.Y, r.Width, r.Height, 13);
        fill_circle(g, alpha(!used ? C_MUTED : sink_ok[sink] ? C_GREEN : C_AMBER, dim), r.X + 14, r.Y + 13, 3.5f);
        text(g, sink == SINK_MIC ? L"Cable" : L"Speakers", 11, 1, alpha(C_MUTED, dim), r.X + 24, r.Y + 5, 70, 0);
        text(g, name, 11.5f, 0, alpha(C_TEXT, dim), r.X + 92, r.Y + 4, r.Width - 118, 0);
        line(g, C_MUTED, 1.8f, r.X + r.Width - 20, r.Y + 11, r.X + r.Width - 15, r.Y + 16);
        line(g, C_MUTED, 1.8f, r.X + r.Width - 15, r.Y + 16, r.X + r.Width - 10, r.Y + 11);
        end_button(g, id, 13, state);
    }
}

static void power_button(GpGraphics *g, int on, int live) {
    const float cx = POWER_X, cy = POWER_Y;
    GraphicsState state = begin_button(g, HIT_POWER);
    GpBrush *ring = gradient(cx - 86, cy - 86, 172);
    if (on) {
        float breathe = 0.5f + 0.5f * sinf(glow_phase);
        float spread = live ? 4 + shown_level * 22 : 2 + breathe * 6;
        ARGB tint = muted ? 0x00F87171 : live ? 0x0022D3EE : 0x007C5CFF;
        for (int i = 3; i >= 1; i--)
            fill_circle(g, tint | 0x12000000, cx, cy, 68 + spread * i);
        float turn = fmodf(glow_phase * 24, 360);
        arc(g, ring, 0, 3, cx, cy, 80, turn, 110);
        arc(g, ring, 0, 3, cx, cy, 80, turn + 180, 110);
        arc(g, NULL, alpha(C_PINK, 0.6f), 1.5f, cx, cy, 87, -turn * 1.5f, 50);
    } else {
        arc(g, NULL, 0x22FFFFFF, 2, cx, cy, 80, 0, 360);
    }
    fill_circle(g, C_CARD, cx, cy, 72);
    if (on) {
        GpBrush *disc = gradient(cx - 62, cy - 62, 124);
        GdipFillEllipse(g, disc, cx - 62, cy - 62, 124, 124);
        GdipDeleteBrush(disc);
    } else {
        fill_circle(g, C_OFF, cx, cy, 62);
    }
    GdipDeleteBrush(ring);
    fill_circle(g, alpha(0x1CFFFFFF, hovering[HIT_POWER]), cx, cy, 62);
    ARGB symbol = on ? 0xFFFFFFFF : C_MUTED;
    arc(g, NULL, symbol, 7, cx, cy + 2, 26, -55, 290);
    line(g, symbol, 7, cx, cy - 32, cx, cy - 4);
    end_button(g, HIT_POWER, 72, state);
}

static void paint(GpGraphics *g) {
    static const wchar_t *const noise_names[] = { L"Off", L"Normal", L"Max" };
    static const wchar_t *const boost_names[] = { L"Normal", L"Loud", L"Max" };
    static const wchar_t *const filter_names[] = {
        L"Natural", L"Deep", L"Thin", L"Chipmunk", L"Monster", L"Robot", L"Radio", L"Echo" };
    int on = enabled, connected = phone_connected(), ready = audio_ready();
    int live = on && connected && ready && !muted;

    GpPointF top = { 0, 0 }, bottom = { UI_W * 0.4f, UI_H };
    GpLineGradient *back = NULL;
    GdipCreateLineBrush(&top, &bottom, C_BG2, C_BG, WrapModeTileFlipXY, &back);
    GdipFillRectangle(g, (GpBrush *)back, 0, 0, UI_W, UI_H);
    GdipDeleteBrush((GpBrush *)back);
    /* two soft lights drifting in the background */
    for (int i = 0; i < 6; i++) {
        fill_circle(g, alpha(C_VIOLET, 0.018f), 90 + 30 * sinf(glow_phase * 0.23f), 120, 60 + i * 24);
        fill_circle(g, alpha(C_CYAN, 0.010f), 700, 480 + 30 * cosf(glow_phase * 0.19f), 50 + i * 22);
    }

    /* header */
    logo(g, 20, 14);
    text(g, L"VoXCam", 19, 1, C_TEXT, 66, 11, 120, 0);
    text(g, APP_VERSION, 11, 0, C_MUTED, 67, 34, 120, 0);
    const wchar_t *chip = !on ? L"OFF" : !connected ? L"WAITING" : muted ? L"MUTED" : L"CONNECTED";
    ARGB tone = !on ? C_MUTED : !connected ? C_CYAN : muted ? C_RED : C_GREEN;
    fill_round(g, (tone & 0x00FFFFFF) | 0x22000000, 258, 20, 112, 26, 13);
    fill_circle(g, tone, 273, 33, 4 + (connected ? shown_level * 2 : 0));
    text(g, chip, 11, 1, tone, 280, 25, 86, 1);

    power_button(g, on, live);

    wchar_t title[64], detail[160], name[VM_NAME_MAX + 1];
    ARGB color = C_TEXT;
    EnterCriticalSection(&lock);
    lstrcpynW(name, phone_name, VM_NAME_MAX + 1);
    LeaveCriticalSection(&lock);
    if (!on) {
        wcscpy(title, L"Off");
        wcscpy(detail, L"Click the button to turn on");
        color = C_MUTED;
    } else if (!ready) {
        wcscpy(title, L"Check the output");
        wcscpy(detail, sink_wanted(SINK_MIC) && !selected_name[SINK_MIC][0]
                       ? L"Install VB-CABLE, or pick a device" : L"The chosen device is not available");
        color = C_AMBER;
    } else if (connected) {
        unsigned seconds = (GetTickCount() - session_start) / 1000;
        wcscpy(title, muted ? L"Muted" : L"Live");
        swprintf(detail, 160, L"%ls  ·  %02u:%02u%ls", name[0] ? name : L"Your phone",
                 seconds / 60, seconds % 60, loss > 3 ? L"  ·  weak network" : L"");
        color = muted ? C_RED : C_GREEN;
    } else {
        wcscpy(title, L"Ready");
        wcscpy(detail, L"Open VoXCam on your phone and tap the button");
    }
    text(g, title, 25, 1, color, 10, 268, 370, 1);
    text(g, detail, 12.5f, 0, C_MUTED, 20, 304, 350, 1);

    /* scrolling waveform */
    GpBrush *wave = gradient(51, 320, 288);
    for (int i = 0; i < WAVES; i++) {
        float h = 3 + history[i] * 48;
        float x = 51 + i * 6.0f, y = 358 - h / 2;
        if (history[i] > 0.02f) GdipFillRectangle(g, wave, x, y, 3.5f, h);
        else fill_round(g, 0x30FFFFFF, x, y, 3.5f, 3, 1.5f);
    }
    GdipDeleteBrush(wave);

    /* mute */
    GraphicsState state = begin_button(g, HIT_MUTE);
    fill_round(g, mix(0x12FFFFFF, C_RED, slide_mute), 40, 396, 310, 46, 23);
    stroke_round(g, mix(0x22FFFFFF, C_RED, slide_mute), 1, 40, 396, 310, 46, 23);
    fill_round(g, alpha(0x18FFFFFF, hovering[HIT_MUTE]), 40, 396, 310, 46, 23);
    text(g, muted ? L"Unmute   (Ctrl+Alt+M)" : L"Mute   (Ctrl+Alt+M)", 14, 1,
         muted ? 0xFF2A0A0A : C_TEXT, 40, 408, 310, 1);
    end_button(g, HIT_MUTE, 23, state);

    /* what the chosen mode means right now */
    const wchar_t *note, *note2;
    if (output_mode == VM_MODE_SPEAKERS) {
        note = L"Playing through your speakers.";
        note2 = L"Keep the phone away from them to avoid echo.";
    } else if (mic_routed) {
        note = L"Voice messages and calls now record this voice.";
        note2 = L"Your own microphone returns when the phone leaves.";
    } else {
        note = L"While the phone is connected, it becomes";
        note2 = L"the default microphone of Windows.";
    }
    text(g, note, 11.5f, 0, C_MUTED, 20, 462, 350, 1);
    text(g, note2, 11.5f, 0, C_MUTED, 20, 480, 350, 1);

    mode_tiles(g);
    segments(g, 202, L"NOISE REMOVAL  ·  AI", noise_names, slide_noise, noise_level, HIT_NOISE);

    state = begin_button(g, HIT_AMBIENT);
    card(g, 390, 276, 370, 46, NULL);
    fill_round(g, alpha(0x10FFFFFF, hovering[HIT_AMBIENT]), 390, 276, 370, 46, 18);
    text(g, L"Remove ambient sound", 13, 1, C_TEXT, 404, 281, 260, 0);
    text(g, L"Only the voice close to the phone", 10.5f, 0, C_MUTED, 404, 299, 260, 0);
    toggle_switch(g, 700, 287, slide_ambient);
    end_button(g, HIT_AMBIENT, 18, state);

    segments(g, 330, L"VOICE BOOST", boost_names, slide_boost, boost_level, HIT_BOOST);

    card(g, 390, 404, 370, 106, L"VOICE FILTER");
    for (int i = 0; i < FX_COUNT; i++) {
        RectF r = rect_of(HIT_FILTER + i);
        fill_round(g, 0x50000000, r.X, r.Y, r.Width, r.Height, 12);
    }
    gradient_round(g, 402 + slide_filter_x * 88.5f, 432 + slide_filter_y * 36, 80.5f, 31, 12);
    for (int i = 0; i < FX_COUNT; i++) {
        int id = HIT_FILTER + i, chosen = voice_filter == i;
        RectF r = rect_of(id);
        state = begin_button(g, id);
        fill_round(g, alpha(0x20FFFFFF, hovering[id]), r.X, r.Y, r.Width, r.Height, 12);
        text(g, filter_names[i], 12, chosen, chosen ? 0xFFFFFFFF : C_MUTED, r.X, r.Y + 6, r.Width, 1);
        end_button(g, id, 12, state);
    }

    state = begin_button(g, HIT_STARTUP);
    card(g, 390, 518, 370, 42, NULL);
    fill_round(g, alpha(0x10FFFFFF, hovering[HIT_STARTUP]), 390, 518, 370, 42, 18);
    text(g, L"Start with Windows", 13, 0, C_TEXT, 404, 529, 220, 0);
    toggle_switch(g, 700, 527, slide_startup);
    end_button(g, HIT_STARTUP, 18, state);

    wchar_t host[VM_NAME_MAX + 1] = L"";
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &size);
    text(g, host, 11.5f, 1, C_MUTED, 12, 522, 366, 1);
    text(g, addresses, 11, 0, C_MUTED, 12, 541, 366, 1);
}

/* Draws off screen first, so nothing flickers. */
static void buffered_paint(HWND w, void (*draw)(GpGraphics *)) {
    PAINTSTRUCT ps;
    RECT r;
    HDC dc = BeginPaint(w, &ps);
    GetClientRect(w, &r);
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
    HGDIOBJ old = SelectObject(memory, bitmap);
    GpGraphics *g = NULL;
    if (!GdipCreateFromHDC(memory, &g)) {
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
        GdipSetTextRenderingHint(g, TextRenderingHintAntiAlias);
        GdipScaleWorldTransform(g, scale, scale, MatrixOrderPrepend);
        draw(g);
        GdipDeleteGraphics(g);
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    EndPaint(w, &ps);
}

/* ---- popup menus ------------------------------------------------------- */

#define MENU_ITEMS (MAX_DEVICES + 4)
#define ROW_H 34
#define SEPARATOR_H 9

typedef struct { int id, checked; const wchar_t *label; } Item;   /* id 0: separator */

static struct {
    const wchar_t *title;
    const Item *items;
    int count, width, height, hover, chosen, done;
    float age, glide;
} menu;

static int menu_row_y(int index) {
    int y = 40;
    for (int i = 0; i < index; i++) y += menu.items[i].id ? ROW_H : SEPARATOR_H;
    return y;
}

static void paint_menu(GpGraphics *g) {
    GpBrush *accent = gradient(0, 0, (float)menu.width);
    GdipGraphicsClear(g, 0xFF151829);
    GdipFillRectangle(g, accent, 0, 0, menu.width, 3);
    GdipDeleteBrush(accent);
    stroke_round(g, 0x30FFFFFF, 1, 0.5f, 0.5f, menu.width - 1.0f, menu.height - 1.0f, 12);
    text(g, menu.title, 11, 1, C_MUTED, 16, 14, menu.width - 32.0f, 0);
    if (menu.hover >= 0)
        gradient_round(g, 6, menu.glide, menu.width - 12.0f, ROW_H - 2, 10);
    for (int i = 0; i < menu.count; i++) {
        float y = (float)menu_row_y(i);
        /* the rows slide in one after the other */
        float t = menu.age * 2 - i * 0.12f;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float x = 18 * (1 - t) * (1 - t);
        if (!menu.items[i].id) {
            line(g, alpha(0x28FFFFFF, t), 1, 16, y + SEPARATOR_H / 2.0f, menu.width - 16.0f, y + SEPARATOR_H / 2.0f);
            continue;
        }
        ARGB color = alpha(menu.hover == i ? 0xFFFFFFFF : C_TEXT, t);
        text(g, menu.items[i].label, 13, menu.items[i].checked, color, 34 + x, y + 6, menu.width - 50.0f, 0);
        if (menu.items[i].checked) fill_circle(g, menu.hover == i ? 0xFFFFFFFF : C_CYAN, 20 + x, y + 16, 4);
    }
}

static int menu_at(LPARAM lp) {
    float y = GET_Y_LPARAM(lp) / scale;
    for (int i = 0; i < menu.count; i++) {
        float top = (float)menu_row_y(i);
        if (menu.items[i].id && y >= top && y < top + ROW_H) return i;
    }
    return -1;
}

static void menu_move(HWND w, int to) {
    if (to >= 0 && menu.hover < 0) menu.glide = (float)menu_row_y(to);
    if (to != menu.hover) InvalidateRect(w, NULL, FALSE);
    menu.hover = to;
}

static LRESULT CALLBACK menu_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER: {
        /* stop repainting once everything is in place, so the window behind keeps moving */
        float to = menu.hover >= 0 ? (float)menu_row_y(menu.hover) : menu.glide;
        if (menu.age > 0.995f && fabsf(to - menu.glide) < 0.5f) return 0;
        menu.age += (1 - menu.age) * 0.16f;
        menu.glide += (to - menu.glide) * 0.35f;
        SetLayeredWindowAttributes(w, 0, (BYTE)(255 * (menu.age > 0.6f ? 1 : menu.age / 0.6f)), LWA_ALPHA);
        InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    case WM_PAINT:
        buffered_paint(w, paint_menu);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        menu_move(w, menu_at(lp));
        SetCursor(LoadCursor(NULL, menu.hover >= 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) return TRUE;
        break;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP: {
        int i = menu_at(lp);
        if (i >= 0) { menu.chosen = menu.items[i].id; menu.done = 1; }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) menu.done = 1;
        else if (wp == VK_RETURN && menu.hover >= 0) { menu.chosen = menu.items[menu.hover].id; menu.done = 1; }
        else if (wp == VK_UP || wp == VK_DOWN) {
            int i = menu.hover;
            for (int tries = 0; tries < menu.count; tries++) {
                i = i < 0 ? (wp == VK_DOWN ? 0 : menu.count - 1)
                          : (i + (wp == VK_DOWN ? 1 : menu.count - 1)) % menu.count;
                if (menu.items[i].id) break;
            }
            menu_move(w, i);
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) menu.done = 1;
        return 0;
    case WM_CLOSE:
        menu.done = 1;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* A themed replacement for TrackPopupMenu: returns the chosen id, or 0.
   at is in screen pixels; the menu stays inside that monitor. */
static int popup_menu(const wchar_t *title, const Item *items, int count, POINT at, int width) {
    static int open;
    if (open) return 0;
    open = 1;
    memset(&menu, 0, sizeof menu);
    menu.title = title;
    menu.items = items;
    menu.count = count;
    menu.width = width;
    menu.hover = -1;
    menu.height = menu_row_y(count) + 8;

    int w = (int)(width * scale), h = (int)(menu.height * scale);
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
    if (at.x + w > mi.rcWork.right) at.x = mi.rcWork.right - w;
    if (at.y + h > mi.rcWork.bottom) at.y -= h;
    if (at.x < mi.rcWork.left) at.x = mi.rcWork.left;
    if (at.y < mi.rcWork.top) at.y = mi.rcWork.top;

    HWND popup = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED, MENU_CLASS,
                                 title, WS_POPUP, at.x, at.y, w, h, window, NULL,
                                 GetModuleHandleW(NULL), NULL);
    int corner = (int)(24 * scale);
    SetWindowRgn(popup, CreateRoundRectRgn(0, 0, w + 1, h + 1, corner, corner), FALSE);
    SetLayeredWindowAttributes(popup, 0, 0, LWA_ALPHA);
    ShowWindow(popup, SW_SHOW);
    SetForegroundWindow(popup);
    SetTimer(popup, 1, FRAME_MS, NULL);

    MSG msg;
    while (!menu.done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DestroyWindow(popup);
    open = 0;
    return menu.chosen;
}

/* ---- actions ----------------------------------------------------------- */

static int hit_test(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
    if (hypotf(x - POWER_X, y - POWER_Y) <= 74) return HIT_POWER;
    for (int id = HIT_MUTE; id < HIT_COUNT; id++) {
        RectF r = rect_of(id);
        if (x >= r.X && x < r.X + r.Width && y >= r.Y && y < r.Y + r.Height) return id;
    }
    return HIT_NONE;
}

static void update_tray(void) {
    swprintf(tray.szTip, 128, L"VoXCam — %ls",
             !enabled ? L"off" : muted ? L"muted" : phone_connected() ? L"live" : L"ready");
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}

static void refresh(void) {
    sync_microphone();
    update_tray();
    InvalidateRect(window, NULL, FALSE);
}

static void toggle_power(void) {
    enabled = !enabled;
    save_dword(L"Enabled", enabled);
    peak = 0;
    refresh();
}

static void change(int key, int value) {
    apply(key, value);
    refresh();
}

static void toggle_autostart(void) {
    set_autostart(!autostart_enabled());
    starts_with_windows = autostart_enabled();
}

static void choose_output(int sink) {
    static Device devices[MAX_DEVICES];
    static Item items[MENU_ITEMS];
    int n = list_devices(eRender, devices), count = 0;
    if (sink == SINK_SPEAKERS)
        items[count++] = (Item){ 2, !selected_name[sink][0], L"Windows default" };
    for (int i = 0; i < n; i++) {
        if (sink == SINK_SPEAKERS && wcsstr(devices[i].name, L"CABLE")) continue;
        items[count++] = (Item){ 100 + i, !wcscmp(devices[i].name, selected_name[sink]), devices[i].name };
    }
    if (sink == SINK_MIC) {
        items[count++] = (Item){ 0, 0, NULL };
        items[count++] = (Item){ 1, 0, L"Get VB-CABLE (virtual microphone)…" };
    }
    RectF r = rect_of(HIT_DEV_MIC + sink);
    POINT at = { (LONG)(r.X * scale), (LONG)((r.Y + r.Height + 4) * scale) };
    ClientToScreen(window, &at);
    int chosen = popup_menu(sink == SINK_MIC ? L"VIRTUAL CABLE" : L"SPEAKERS", items, count, at, (int)r.Width);
    if (chosen == 1) {
        ShellExecuteW(window, L"open", L"https://vb-audio.com/Cable/", NULL, NULL, SW_SHOWNORMAL);
    } else if (chosen == 2) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, device_value[sink]);
        select_device(sink, NULL);
    } else if (chosen >= 100) {
        const Device *d = &devices[chosen - 100];
        select_device(sink, d);
        RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, device_value[sink], REG_SZ, d->id,
                        (DWORD)((wcslen(d->id) + 1) * sizeof(wchar_t)));
    }
    refresh();
}

static void show_window(void) {
    if (!IsWindowVisible(window)) intro = 0;
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
}

static void tray_menu(void) {
    Item items[] = {
        { 1, 0, L"Open VoXCam" },
        { 2, 0, enabled ? L"Turn off" : L"Turn on" },
        { 5, muted != 0, L"Mute   (Ctrl+Alt+M)" },
        { 0, 0, NULL },
        { 10 + VM_MODE_MIC, output_mode == VM_MODE_MIC, L"Voice & calls" },
        { 10 + VM_MODE_SPEAKERS, output_mode == VM_MODE_SPEAKERS, L"Speakers" },
        { 10 + VM_MODE_BOTH, output_mode == VM_MODE_BOTH, L"Both" },
        { 0, 0, NULL },
        { 6, ambient != 0, L"Remove ambient sound" },
        { 3, autostart_enabled(), L"Start with Windows" },
        { 0, 0, NULL },
        { 4, 0, L"Exit" },
    };
    POINT at;
    GetCursorPos(&at);
    int chosen = popup_menu(L"VOXCAM", items, sizeof items / sizeof *items, at, 250);
    if (chosen == 1) show_window();
    else if (chosen == 2) toggle_power();
    else if (chosen == 3) toggle_autostart();
    else if (chosen == 4) DestroyWindow(window);
    else if (chosen == 5) change(VM_KEY_MUTE, !muted);
    else if (chosen == 6) change(VM_KEY_AMBIENT, !ambient);
    else if (chosen >= 10) change(VM_KEY_MODE, chosen - 10);
}

static void click(int id) {
    if (id >= HIT_FILTER) change(VM_KEY_FILTER, id - HIT_FILTER);
    else if (id >= HIT_BOOST) change(VM_KEY_BOOST, id - HIT_BOOST);
    else if (id >= HIT_NOISE) change(VM_KEY_NOISE, id - HIT_NOISE);
    else if (id >= HIT_MODE) change(VM_KEY_MODE, id - HIT_MODE);
    else if (id == HIT_POWER) toggle_power();
    else if (id == HIT_MUTE) change(VM_KEY_MUTE, !muted);
    else if (id == HIT_STARTUP) toggle_autostart();
    else if (id == HIT_AMBIENT) change(VM_KEY_AMBIENT, !ambient);
    else if (id == HIT_DEV_MIC) choose_output(SINK_MIC);
    else if (id == HIT_DEV_SPEAKERS) choose_output(SINK_SPEAKERS);
}

static void approach(float *value, float target, float speed) {
    *value += (target - *value) * speed;
}

/* One animation frame. Settings changed from the phone glide the same way. */
static void animate(void) {
    float target = phone_connected() && enabled && !muted ? sqrtf(peak / 32768.0f) : 0;
    approach(&shown_level, target, target > shown_level ? 0.4f : 0.08f);
    glow_phase += 0.035f;
    for (int id = 0; id < HIT_COUNT; id++) {
        approach(&hovering[id], hover == id, 0.18f);
        approach(&pressing[id], held == id && hover == id, 0.35f);
    }
    if (ripple_t < 1) ripple_t += 0.045f;
    approach(&intro, 1, 0.12f);
    approach(&slide_mode, (float)output_mode, 0.2f);
    approach(&slide_noise, (float)noise_level, 0.22f);
    approach(&slide_boost, (float)boost_level, 0.22f);
    approach(&slide_filter_x, (float)(voice_filter % 4), 0.22f);
    approach(&slide_filter_y, (float)(voice_filter / 4), 0.22f);
    approach(&slide_ambient, ambient != 0, 0.22f);
    approach(&slide_startup, (float)starts_with_windows, 0.22f);
    approach(&slide_mute, muted != 0, 0.22f);
}

/* Sizes the window for the monitor it is on, smaller if the screen is too low. */
static void fit(HWND w, UINT dpi) {
    RECT r = { 0 }, frame = { 0, 0, 100, 100 };
    MONITORINFO mi = { .cbSize = sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
    AdjustWindowRect(&frame, GetWindowLongW(w, GWL_STYLE), FALSE);
    float room = (float)(mi.rcWork.bottom - mi.rcWork.top - (frame.bottom - frame.top - 100));
    scale = dpi / 96.0f;
    if (room > 0 && UI_H * scale > room) scale = room / UI_H;
    r.right = (LONG)(UI_W * scale);
    r.bottom = (LONG)(UI_H * scale);
    AdjustWindowRect(&r, GetWindowLongW(w, GWL_STYLE), FALSE);
    SetWindowPos(w, NULL, 0, 0, r.right - r.left, r.bottom - r.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void paint_window(GpGraphics *g) {
    /* the content rises into place when the window opens */
    GdipGraphicsClear(g, C_BG);
    GdipTranslateWorldTransform(g, 0, (1 - intro) * 24, MatrixOrderPrepend);
    paint(g);
}

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static UINT taskbar_created;
    static int ticks;
    if (msg == taskbar_created && taskbar_created) {   /* Explorer (re)started */
        Shell_NotifyIconW(NIM_ADD, &tray);
        return 0;
    }
    switch (msg) {
    case WM_CREATE:
        window = w;
        taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
        tray.cbSize = sizeof tray;
        tray.hWnd = w;
        tray.uID = 1;
        tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        tray.uCallbackMessage = WM_APP_TRAY;
        tray.hIcon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON,
                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        wcscpy(tray.szTip, L"VoXCam");
        Shell_NotifyIconW(NIM_ADD, &tray);
        local_addresses(addresses, 128);
        starts_with_windows = autostart_enabled();
        slide_mode = (float)output_mode;
        slide_noise = (float)noise_level;
        slide_boost = (float)boost_level;
        slide_filter_x = (float)(voice_filter % 4);
        slide_filter_y = (float)(voice_filter / 4);
        slide_ambient = ambient != 0;
        slide_startup = (float)starts_with_windows;
        RegisterHotKey(w, HOTKEY_MUTE, MOD_CONTROL | MOD_ALT | 0x4000 /* no repeat */, 'M');
        SetTimer(w, 1, FRAME_MS, NULL);
        return 0;
    case WM_TIMER:
        animate();
        if (++ticks % 4 == 0) {
            memmove(history, history + 1, (WAVES - 1) * sizeof *history);
            history[WAVES - 1] = shown_level;
        }
        if (ticks % 60 == 0) update_tray();
        if (ticks % 30 == 0) sync_microphone();
        if (ticks % 300 == 0) {
            local_addresses(addresses, 128);
            /* at boot the sound system may not be ready yet; also finds a new cable */
            if (!selected_name[SINK_MIC][0]) auto_select();
        }
        if (IsWindowVisible(w) && !IsIconic(w)) InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_PAINT:
        buffered_paint(w, paint_window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT leave = { sizeof leave, TME_LEAVE, w, 0 };
        TrackMouseEvent(&leave);
        hover = hit_test(lp);
        SetCursor(LoadCursor(NULL, hover ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        hover = HIT_NONE;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) return TRUE;
        break;
    case WM_LBUTTONDOWN:
        held = hover = hit_test(lp);
        if (held) {
            ripple_id = held;
            ripple_x = GET_X_LPARAM(lp) / scale;
            ripple_y = GET_Y_LPARAM(lp) / scale;
            ripple_t = 0;
            SetCapture(w);
        }
        return 0;
    case WM_LBUTTONUP: {
        int id = hit_test(lp), was = held;
        held = HIT_NONE;
        ReleaseCapture();
        if (id && id == was) click(id);
        return 0;
    }
    case WM_CAPTURECHANGED:
        held = HIT_NONE;
        return 0;
    case WM_HOTKEY:
        if (wp == HOTKEY_MUTE) change(VM_KEY_MUTE, !muted);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_SPACE || wp == VK_RETURN) toggle_power();
        return 0;
    case 0x02E0 /* WM_DPICHANGED */:
        fit(w, HIWORD(wp));
        return 0;
    case WM_CLOSE:                       /* keep working in the tray */
        ShowWindow(w, SW_HIDE);
        return 0;
    case WM_APP_SHOW:
        show_window();
        return 0;
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP) show_window();
        else if (LOWORD(lp) == WM_RBUTTONUP) tray_menu();
        return 0;
    case WM_ENDSESSION:
        if (wp) route_microphone(0);
        return 0;
    case WM_DESTROY:
        route_microphone(0);
        Shell_NotifyIconW(NIM_DELETE, &tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* GDI+ and the popup menu, needed even for an error before the window exists. */
static void init_ui(HINSTANCE inst) {
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token;
    GdiplusStartup(&token, &input, NULL);
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = menu_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = MENU_CLASS;
    RegisterClassW(&wc);
    HDC screen = GetDC(NULL);
    scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(NULL, screen);
}

static void show_error(const wchar_t *message) {
    Item items[] = { { 1, 0, message }, { 0, 0, NULL }, { 2, 0, L"Close" } };
    POINT at = { GetSystemMetrics(SM_CXSCREEN) / 2 - (int)(210 * scale),
                 GetSystemMetrics(SM_CYSCREEN) / 3 };
    popup_menu(L"VOXCAM  ·  CANNOT START", items, 3, at, 420);
}

static int run_ui(HINSTANCE inst, int show) {
    MSG msg;
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = window_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = WINDOW_CLASS;
    RegisterClassW(&wc);
    HWND w = CreateWindowW(WINDOW_CLASS, L"VoXCam", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT, CW_USEDEFAULT, UI_W, UI_H, NULL, NULL, inst, NULL);
    BOOL dark = TRUE;
    COLORREF caption = RGB(0x1B, 0x14, 0x40);
    DwmSetWindowAttribute(w, 20 /* dark title bar */, &dark, sizeof dark);
    DwmSetWindowAttribute(w, 35 /* caption colour, Windows 11 */, &caption, sizeof caption);
    fit(w, (UINT)(scale * 96 + 0.5f));
    ShowWindow(w, show);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
