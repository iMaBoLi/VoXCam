/* The window, its popup menus and the tray icon. Included once by main.c.
   Coordinates are logical pixels of a 860x580 canvas, scaled to the monitor.
   Left: power, status and mute. Right: tabs of controls described by one table. */
#define WINDOW_CLASS L"VoXCam"
#define MENU_CLASS   L"VoXCamMenu"
#define APP_VERSION  L"v1.0.6"
#define WM_APP_SHOW  (WM_APP + 1)
#define WM_APP_TRAY  (WM_APP + 2)
#define UI_W 860
#define UI_H 620
#define POWER_X 170
#define POWER_Y 176
#define WAVES 50
#define HOTKEY_MUTE 1
#define FRAME_MS 16

/* The palette shared with the Android app. */
static ARGB C_BG, C_CARD, C_TRACK, C_OFF, C_TEXT, C_MUTED, C_ACCENT, C_ACCENT2;
static int light;
/* see-through white on the dark theme, black on the light one */
#define INK(a) ((ARGB)(a) << 24 | (light ? 0u : 0x00FFFFFFu))

static void palette(void) {
    C_BG = light ? 0xFFF2F3F7 : 0xFF0A0B10;
    C_CARD = light ? 0xFFFFFFFF : 0xFF14161F;
    C_TRACK = light ? 0xFFE4E6EE : 0xFF0C0D13;
    C_OFF = light ? 0xFFD5D8E3 : 0xFF232634;
    C_TEXT = light ? 0xFF14161F : 0xFFF5F6FA;
    C_MUTED = light ? 0xFF5F667C : 0xFF8A90A6;
    C_ACCENT = 0xFF3B82F6;
    C_ACCENT2 = 0xFF22D3EE;
}

static void apply_theme(HWND w) {
    palette();
    BOOL dark = !light;
    COLORREF caption = light ? RGB(0xF2, 0xF3, 0xF7) : RGB(0x0A, 0x0B, 0x10);
    DwmSetWindowAttribute(w, 20 /* dark title bar */, &dark, sizeof dark);
    DwmSetWindowAttribute(w, 35 /* caption colour, Windows 11 */, &caption, sizeof caption);
}

#define C_BLUE   0xFF5AC8FA
#define C_GREEN  0xFF3DDC97
#define C_AMBER  0xFFFFC857
#define C_RED    0xFFFF5A5F

enum { TAB_AUDIO, TAB_CAMERA, TAB_IMAGE, TAB_SETTINGS, TABS };
static const wchar_t *const tab_names[TABS] = { L"Audio", L"Camera", L"Image", L"Settings" };

/* ---- the controls ------------------------------------------------------- */

enum { SEG, GRID, SWITCH, BUTTON, DEVICE, ACTIONS };
enum { UI_STARTUP = 100, UI_CABLE, UI_MIRROR, UI_ROTATE, UI_SNAPSHOT, UI_VCAM, UI_COLOR, UI_RECORD, UI_LINK, UI_THEME, UI_ACCENT, UI_ACTIONS };          /* settings of this window only */

typedef struct {
    int tab, kind, key;
    float x, y, w, h;
    const wchar_t *title;
    const wchar_t *const *labels;   /* SWITCH and BUTTON: the hint */
    int count;
} Control;

static const wchar_t *const mode_names[] = { L"Voice & calls", L"Speakers", L"Both" };
static const wchar_t *const noise_names[] = { L"Off", L"Normal", L"Max", L"Only my voice" };
static const wchar_t *const boost_names[] = { L"Low", L"Normal", L"Loud", L"Max" };
static const wchar_t *const filter_names[] = {
    L"Natural", L"Deep", L"Thin", L"Chipmunk", L"Monster", L"Robot", L"Radio", L"Echo",
    L"Megaphone", L"Cave", L"Alien",
    L"Helium", L"Giant", L"Underwater", L"Tremolo",
    L"Telephone", L"Whisper", L"8-bit", L"Chorus", L"Stadium" };
static const wchar_t *const facing_names[] = { L"Back", L"Front" };
static const wchar_t *const zoom_names[] = { L"1×", L"2×", L"4×" };
static const wchar_t *const res_names[] = { L"360p", L"480p", L"720p", L"1080p", L"1440p", L"4K" };
static const wchar_t *const fps_names[] = { L"15", L"24", L"30", L"60", L"90", L"120" };
static const wchar_t *const quality_names[] = { L"Low", L"Medium", L"High" };
static const wchar_t *const exposure_names[] = { L"−2", L"−1", L"0", L"+1", L"+2" };
static const wchar_t *const wb_names[] = { L"Auto", L"Warm", L"Neon", L"Sun", L"Cloudy" };
static const wchar_t *const color_names[] = {
    L"Normal", L"Mono", L"Sepia", L"Negative", L"Warm", L"Cool", L"Vivid", L"Vintage" };
static const wchar_t *const action_names[] = { L"Flashlight", L"Mirror", L"Rotate 90°", L"Photo", L"Record" };
static const wchar_t *const link_names[] = { L"Wi-Fi", L"USB cable" };
static const wchar_t *const startup_hint[] = { L"Runs quietly in the tray" };
static const wchar_t *const cable_hint[] = { L"The virtual microphone used by calls and chats" };

static const wchar_t *const theme_names[] = { L"Dark", L"Light" };

static const Control controls[] = {
    { -1, SEG, UI_LINK, 20, 454, 300, 58, L"CONNECTION", link_names, 2 },     /* on every tab */
    { TAB_AUDIO, SEG, VM_KEY_MODE, 340, 70, 500, 64, L"SEND VOICE TO", mode_names, 3 },
    { TAB_AUDIO, DEVICE, SINK_MIC, 340, 140, 500, 30, L"Cable", NULL, 1 },
    { TAB_AUDIO, DEVICE, SINK_SPEAKERS, 340, 174, 500, 30, L"Speakers", NULL, 1 },
    { TAB_AUDIO, SEG, VM_KEY_NOISE, 340, 214, 500, 64, L"NOISE REMOVAL  ·  AI", noise_names, 4 },
    { TAB_AUDIO, SEG, VM_KEY_BOOST, 340, 286, 500, 64, L"VOICE VOLUME", boost_names, 4 },
    { TAB_AUDIO, GRID, VM_KEY_FILTER, 340, 358, 500, 170, L"VOICE FILTER", filter_names, FX_COUNT },
    { TAB_CAMERA, SWITCH, VM_KEY_CAMERA, 340, 70, 500, 52, L"Camera",
      (const wchar_t *const[]){ L"Send video to the “VoXCam” camera" }, 1 },
    { TAB_CAMERA, SEG, VM_KEY_FACING, 340, 130, 246, 64, L"LENS", facing_names, 2 },
    { TAB_CAMERA, SEG, VM_KEY_ZOOM, 594, 130, 246, 64, L"ZOOM", zoom_names, 3 },
    { TAB_CAMERA, SEG, VM_KEY_RES, 340, 202, 500, 64, L"RESOLUTION", res_names, 6 },
    { TAB_CAMERA, SEG, VM_KEY_FPS, 340, 274, 500, 64, L"FRAME RATE  ·  as far as the phone camera can", fps_names, 6 },
    { TAB_CAMERA, SEG, VM_KEY_QUALITY, 340, 346, 500, 64, L"QUALITY", quality_names, 3 },
    { TAB_CAMERA, ACTIONS, UI_ACTIONS, 340, 418, 500, 64, L"TOOLS  ·  saved in Pictures\\VoXCam", action_names, 5 },
    { TAB_IMAGE, SEG, VM_KEY_EXPOSURE, 340, 70, 500, 64, L"BRIGHTNESS", exposure_names, 5 },
    { TAB_IMAGE, SEG, VM_KEY_WB, 340, 142, 500, 64, L"WHITE BALANCE", wb_names, 5 },
    { TAB_IMAGE, GRID, UI_COLOR, 340, 214, 500, 100, L"COLOR FILTER", color_names, 8 },
    { TAB_SETTINGS, SWITCH, UI_STARTUP, 340, 70, 500, 52, L"Start with Windows", startup_hint, 1 },
    { TAB_SETTINGS, BUTTON, UI_CABLE, 340, 130, 500, 52, L"Download VB-CABLE", cable_hint, 1 },
    { TAB_SETTINGS, SEG, UI_THEME, 340, 190, 500, 64, L"THEME", theme_names, 2 },
};
#define CONTROLS ((int)(sizeof controls / sizeof *controls))

/* Hit ids: below 32 the fixed buttons, above them control and item. */
enum { HIT_NONE, HIT_POWER, HIT_MUTE, HIT_TAB };
#define HIT(c, i) (((c) + 1) * 32 + (i))
#define HIT_COUNT HIT(CONTROLS, 0)

static HWND window;
static float scale = 1;
static int hover, held, tab;
static float power_on, burst = 1;      /* the power button's transitions */
static float hovering[HIT_COUNT], pressing[HIT_COUNT];  /* animations, 0..1 */
static int ripple_id;
static float ripple_x, ripple_y, ripple_t = 1;
static float slide_x[CONTROLS], slide_y[CONTROLS], slide_tab, slide_mute, intro, page = 1;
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
    if (id == HIT_POWER) return box(POWER_X - 70, POWER_Y - 70, 140, 140);
    if (id == HIT_MUTE) return box(20, 402, 300, 48);
    if (id < 32) return box(344 + (id - HIT_TAB) * (492.0f / TABS), 18, 492.0f / TABS, 34);
    const Control *c = &controls[id / 32 - 1];
    int i = id % 32;
    if (c->kind == SEG || c->kind == ACTIONS) {
        float w = (c->w - 16) / c->count;
        return box(c->x + 8 + i * w, c->y + 26, w, c->h - 32);
    }
    if (c->kind == GRID) {
        float w = (c->w - 32) / 5;
        return box(c->x + 8 + (i % 5) * (w + 4), c->y + 28 + (i / 5) * 34.0f, w, 30);
    }
    return box(c->x, c->y, c->w, c->h);
}

/* The chosen item of a control. */
static int value_of(int key) {
    switch (key) {
    case VM_KEY_MODE: return output_mode;
    case VM_KEY_NOISE: return ambient ? 3 : noise_level;
    case VM_KEY_BOOST: return extra[VM_KEY_GAIN] ? boost_level + 1 : 0;
    case VM_KEY_FILTER: return voice_filter;
    case UI_STARTUP: return starts_with_windows;
    case UI_LINK: return usb_mode;
    case UI_THEME: return light;
    case UI_COLOR: return color;
    }
    return key >= VM_KEY_CAMERA && key < VM_KEYS ? extra[key] : 0;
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
    GdipCreateLineBrush(&a, &b, C_ACCENT, C_ACCENT2, WrapModeTileFlipXY, &brush);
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
    if (GdipCreateFontFamilyFromName(L"Segoe UI Variable Text", NULL, &family) &&    /* Windows 11 */
        GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &family))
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

/* A title and hint, used by switches and buttons. */
static void row(GpGraphics *g, const Control *c) {
    fill_round(g, C_CARD, c->x, c->y, c->w, c->h, 16);
    text(g, c->title, 13.5f, 1, C_TEXT, c->x + 16, c->y + 8, c->w - 90, 0);
    const wchar_t *hint = c->labels[0];
    wchar_t live[64];
    if (c->key == VM_KEY_CAMERA && frame) {
        swprintf(live, 64, L"%d×%d · %ld fps%ls", frame_w, frame_h, video_fps,
                 recording ? L" · REC" : L"");
        hint = live;
    }
    text(g, hint, 11, 0, C_MUTED, c->x + 16, c->y + 28, c->w - 90, 0);
}

/* Buttons grow a little under the mouse and shrink while pressed. */
static GraphicsState begin_button(GpGraphics *g, int id) {
    GraphicsState state = 0;
    RectF r = rect_of(id);
    float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
    float grow = r.Width > 200 ? 0.01f : 0.035f;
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
        fill_circle(g, alpha(INK(0x55), 1 - ripple_t), ripple_x, ripple_y,
                    8 + ripple_t * (r.Width + r.Height) * 0.8f);
        GdipDeletePath(p);
    }
    GdipRestoreGraphics(g, state);
}

static void draw_control(GpGraphics *g, int n) {
    const Control *c = &controls[n];
    int chosen = value_of(c->key);
    GraphicsState state;
    if (c->kind == SEG || c->kind == GRID) {
        fill_round(g, C_CARD, c->x, c->y, c->w, c->h, 16);
        text(g, c->title, 10.5f, 1, C_MUTED, c->x + 14, c->y + 8, c->w - 28, 0);
        if (c->kind == SEG) fill_round(g, C_TRACK, c->x + 8, c->y + 26, c->w - 16, c->h - 32, 12);
        else for (int i = 0; i < c->count; i++) {
            RectF r = rect_of(HIT(n, i));
            fill_round(g, C_TRACK, r.X, r.Y, r.Width, r.Height, 10);
        }
        RectF first = rect_of(HIT(n, 0));
        float step_x = c->kind == GRID ? first.Width + 4 : first.Width;
        gradient_round(g, first.X + slide_x[n] * step_x, first.Y + slide_y[n] * 34,
                       first.Width, first.Height, 10);
        for (int i = 0; i < c->count; i++) {
            RectF r = rect_of(HIT(n, i));
            state = begin_button(g, HIT(n, i));
            fill_round(g, alpha(INK(0x18), hovering[HIT(n, i)]), r.X, r.Y, r.Width, r.Height, 10);
            text(g, c->labels[i], 12, i == chosen, i == chosen ? 0xFFFFFFFF : C_MUTED,
                 r.X, r.Y + (r.Height - 17) / 2, r.Width, 1);
            end_button(g, HIT(n, i), 10, state);
        }
        return;
    }
    if (c->kind == ACTIONS) {       /* a row of tools: lit while on, dim while unusable */
        fill_round(g, C_CARD, c->x, c->y, c->w, c->h, 16);
        text(g, c->title, 10.5f, 1, C_MUTED, c->x + 14, c->y + 8, c->w - 28, 0);
        for (int i = 0; i < c->count; i++) {
            RectF r = rect_of(HIT(n, i));
            int lit = i == 0 ? extra[VM_KEY_TORCH] : i == 1 ? mirror : i == 4 ? recording : 0;
            int usable = i < 3 || (i == 3 ? frame != NULL : phone_connected());
            state = begin_button(g, HIT(n, i));
            if (lit) gradient_round(g, r.X + 2, r.Y, r.Width - 4, r.Height, 10);
            else fill_round(g, C_TRACK, r.X + 2, r.Y, r.Width - 4, r.Height, 10);
            fill_round(g, alpha(INK(0x18), hovering[HIT(n, i)]), r.X + 2, r.Y, r.Width - 4, r.Height, 10);
            text(g, i == 4 && recording ? L"Stop" : c->labels[i], 12, lit,
                 lit ? 0xFFFFFFFF : alpha(C_TEXT, usable ? 1 : 0.4f),
                 r.X, r.Y + (r.Height - 17) / 2, r.Width, 1);
            end_button(g, HIT(n, i), 10, state);
        }
        return;
    }
    int id = HIT(n, 0);
    state = begin_button(g, id);
    if (c->kind == DEVICE) {
        int sink = c->key, used = sink_wanted(sink);
        const wchar_t *name = selected_name[sink][0] ? selected_name[sink]
                            : sink == SINK_MIC ? L"No virtual cable — install VB-CABLE" : L"Windows default";
        float dim = used ? 1 : 0.45f;
        fill_round(g, C_CARD, c->x, c->y, c->w, c->h, 15);
        fill_circle(g, alpha(!used ? C_MUTED : sink_ok[sink] ? C_GREEN : C_AMBER, dim), c->x + 16, c->y + 15, 4);
        text(g, c->title, 11.5f, 1, alpha(C_MUTED, dim), c->x + 28, c->y + 7, 80, 0);
        text(g, name, 12, 0, alpha(C_TEXT, dim), c->x + 112, c->y + 6, c->w - 148, 0);
        line(g, C_MUTED, 1.8f, c->x + c->w - 24, c->y + 13, c->x + c->w - 19, c->y + 18);
        line(g, C_MUTED, 1.8f, c->x + c->w - 19, c->y + 18, c->x + c->w - 14, c->y + 13);
    } else {
        row(g, c);
        if (c->kind == BUTTON) stroke_round(g, alpha(C_ACCENT, 0.55f + 0.45f * hovering[id]), 1.5f,
                                            c->x + 0.75f, c->y + 0.75f, c->w - 1.5f, c->h - 1.5f, 16);
        float x = c->x + c->w - 62, y = c->y + c->h / 2 - 12;
        if (c->kind == SWITCH) {
            float on = slide_x[n];
            fill_round(g, mix(C_OFF, C_ACCENT, on), x, y, 46, 24, 12);
            fill_circle(g, 0xFFFFFFFF, x + 12 + 22 * on, y + 12, 9);
        } else {
            line(g, C_ACCENT2, 2, x + 24, y + 6, x + 31, y + 12);
            line(g, C_ACCENT2, 2, x + 31, y + 12, x + 24, y + 18);
        }
    }
    fill_round(g, alpha(INK(0x0C), hovering[id]), c->x, c->y, c->w, c->h, 15);
    end_button(g, id, 15, state);
}

static void power_button(GpGraphics *g, int on, int live) {
    const float cx = POWER_X, cy = POWER_Y;
    GraphicsState state = begin_button(g, HIT_POWER);
    ARGB tint = muted && on ? C_RED : C_ACCENT, tint2 = muted && on ? C_AMBER : C_ACCENT2;
    /* rings leaving the button; one slow ring invites a click while off */
    for (int i = 0; i < (on ? 3 : 1); i++) {
        float t = fmodf(glow_phase * (on ? 0.22f : 0.12f) + i / 3.0f, 1.0f);
        arc(g, NULL, alpha(on ? tint : C_MUTED, (1 - t) * 0.55f), 2, cx, cy, 62 + t * 36, 0, 360);
    }
    /* voice bars */
    for (int i = 0; live && i < 48; i++) {
        float a = i * 3.14159265f / 24;
        float beat = shown_level * (0.5f + 0.5f * sinf(i * 1.9f + glow_phase * 7));
        line(g, mix(tint, tint2, 0.5f + 0.5f * sinf(a)), 3, cx + cosf(a) * 78, cy + sinf(a) * 78,
             cx + cosf(a) * (80 + beat * 20), cy + sinf(a) * (80 + beat * 20));
    }
    /* two comets circling the disc */
    for (int i = 0; on && i < 20; i++) {
        float from = glow_phase * 90 - i * 7;
        for (int half = 0; half < 2; half++)
            arc(g, NULL, alpha(half ? tint2 : tint, (1 - i / 20.0f) * power_on), 4, cx, cy, 70,
                from + half * 180, 5);
    }
    float breathe = on ? 2 * sinf(glow_phase * 2) : 0;
    fill_circle(g, C_CARD, cx, cy, 64);
    fill_circle(g, C_OFF, cx, cy, 56);
    if (power_on > 0.01f) {             /* the color grows out of the middle */
        GpBrush *disc = gradient(cx - 58, cy - 58, 116);
        float r = (56 + breathe) * power_on;
        GdipFillEllipse(g, disc, cx - r, cy - r, r * 2, r * 2);
        GdipDeleteBrush(disc);
    }
    if (burst < 1) arc(g, NULL, alpha(tint2, 1 - burst), 8 * (1 - burst) + 1, cx, cy, 56 + burst * 44, 0, 360);
    fill_circle(g, alpha(INK(0x1C), hovering[HIT_POWER]), cx, cy, 58);
    ARGB symbol = power_on > 0.5f ? 0xFFFFFFFF : C_MUTED;
    float pop = 1 + (burst < 1 ? 0.25f * sinf(burst * 3.14159265f) : 0);
    arc(g, NULL, symbol, 6, cx, cy + 2 * pop, 22 * pop, -55, 290);
    line(g, symbol, 6, cx, cy - 27 * pop, cx, cy - 4);
    end_button(g, HIT_POWER, 70, state);
}

static void paint(GpGraphics *g) {
    int on = enabled, connected = phone_connected(), ready = audio_ready();
    int live = on && connected && ready && !muted;

    /* soft lights behind the button */
    for (int i = 0; i < 6; i++)
        fill_circle(g, alpha(live ? C_ACCENT : C_BLUE, 0.012f), POWER_X, POWER_Y, 90 + i * 28);

    /* header: the lens of the app icon, name and state */
    gradient_round(g, 20, 16, 38, 38, 12);
    arc(g, NULL, 0xFFFFFFFF, 2.5f, 39, 35, 11, 0, 360);
    line(g, 0xFFFFFFFF, 2.5f, 34.5f, 33, 34.5f, 37);
    line(g, 0xFFFFFFFF, 2.5f, 39, 30.5f, 39, 39.5f);
    line(g, 0xFFFFFFFF, 2.5f, 43.5f, 33, 43.5f, 37);
    text(g, L"VoXCam", 19, 1, C_TEXT, 66, 13, 120, 0);
    text(g, APP_VERSION, 10.5f, 0, C_MUTED, 67, 37, 120, 0);
    const wchar_t *chip = !on ? L"OFF" : !connected ? L"WAITING" : muted ? L"MUTED" : L"CONNECTED";
    ARGB tone = !on ? C_MUTED : !connected ? C_BLUE : muted ? C_RED : C_GREEN;
    fill_round(g, (tone & 0x00FFFFFF) | 0x22000000, 210, 22, 110, 26, 13);
    fill_circle(g, tone, 225, 35, 4);
    text(g, chip, 10.5f, 1, tone, 232, 27, 84, 1);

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
    text(g, title, 24, 1, color, 20, 280, 300, 1);
    text(g, detail, 12, 0, C_MUTED, 20, 314, 300, 1);

    /* scrolling waveform */
    GpBrush *wave = gradient(20, 340, 300);
    for (int i = 0; i < WAVES; i++) {
        float h = 3 + history[i] * 46;
        float x = 20 + i * 6.0f, y = 364 - h / 2;
        if (history[i] > 0.02f) GdipFillRectangle(g, wave, x, y, 3.5f, h);
        else fill_round(g, INK(0x30), x, y, 3.5f, 3, 1.5f);
    }
    GdipDeleteBrush(wave);

    GraphicsState state = begin_button(g, HIT_MUTE);
    fill_round(g, mix(C_CARD, C_RED, slide_mute), 20, 402, 300, 48, 24);
    fill_round(g, alpha(INK(0x14), hovering[HIT_MUTE]), 20, 402, 300, 48, 24);
    stroke_round(g, alpha(muted ? C_RED : C_ACCENT, 0.7f), 1.5f, 20.75f, 402.75f, 298.5f, 46.5f, 23);
    text(g, muted ? L"Unmute   (Ctrl+Alt+M)" : L"Mute   (Ctrl+Alt+M)", 14, 1,
         muted ? 0xFF2A0A0A : C_TEXT, 20, 416, 300, 1);
    end_button(g, HIT_MUTE, 24, state);

    wchar_t host[VM_NAME_MAX + 1] = L"";
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &size);
    text(g, host, 12, 1, C_TEXT, 20, 516, 300, 1);
    static const wchar_t *const usb_text[] = {
        L"adb is missing: check the internet", L"Plug in the phone, allow USB debugging",
        L"Cable ready", L"Downloading adb…" };
    text(g, usb_mode ? usb_text[usb_state] : addresses, 11, 0, C_MUTED, 20, 536, 300, 1);
    for (int n = 0; n < CONTROLS; n++)
        if (controls[n].tab < 0) draw_control(g, n);

    /* tabs */
    fill_round(g, C_CARD, 340, 14, 500, 42, 21);
    gradient_round(g, 344 + slide_tab * (492.0f / TABS), 18, 492.0f / TABS, 34, 17);
    for (int i = 0; i < TABS; i++) {
        RectF r = rect_of(HIT_TAB + i);
        state = begin_button(g, HIT_TAB + i);
        text(g, tab_names[i], 13, 1, tab == i ? 0xFFFFFFFF : C_MUTED, r.X, r.Y + 8, r.Width, 1);
        end_button(g, HIT_TAB + i, 17, state);
    }

    /* the page slides in from the side */
    GraphicsState slide = 0;
    GdipSaveGraphics(g, &slide);
    GdipTranslateWorldTransform(g, (1 - page) * 40, 0, MatrixOrderPrepend);
    for (int n = 0; n < CONTROLS; n++)
        if (controls[n].tab == tab) draw_control(g, n);
    GdipRestoreGraphics(g, slide);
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
    GdipGraphicsClear(g, C_CARD);
    GdipFillRectangle(g, accent, 0, 0, menu.width, 3);
    GdipDeleteBrush(accent);
    stroke_round(g, INK(0x30), 1, 0.5f, 0.5f, menu.width - 1.0f, menu.height - 1.0f, 12);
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
            line(g, alpha(INK(0x28), t), 1, 16, y + SEPARATOR_H / 2.0f, menu.width - 16.0f, y + SEPARATOR_H / 2.0f);
            continue;
        }
        ARGB color = alpha(menu.hover == i ? 0xFFFFFFFF : C_TEXT, t);
        text(g, menu.items[i].label, 13, menu.items[i].checked, color, 34 + x, y + 6, menu.width - 50.0f, 0);
        if (menu.items[i].checked) fill_circle(g, menu.hover == i ? 0xFFFFFFFF : C_ACCENT2, 20 + x, y + 16, 4);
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
    if (!menu.done) PostQuitMessage((int)msg.wParam);    /* asked to quit meanwhile */
    DestroyWindow(popup);
    open = 0;
    return menu.chosen;
}

/* ---- actions ----------------------------------------------------------- */

static int inside(int id, float x, float y) {
    RectF r = rect_of(id);
    return x >= r.X && x < r.X + r.Width && y >= r.Y && y < r.Y + r.Height;
}

static int hit_test(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
    if (hypotf(x - POWER_X, y - POWER_Y) <= 72) return HIT_POWER;
    if (inside(HIT_MUTE, x, y)) return HIT_MUTE;
    for (int i = 0; i < TABS; i++)
        if (inside(HIT_TAB + i, x, y)) return HIT_TAB + i;
    for (int n = 0; n < CONTROLS; n++)
        for (int i = 0; (controls[n].tab == tab || controls[n].tab < 0) && i < controls[n].count; i++)
            if (inside(HIT(n, i), x, y)) return HIT(n, i);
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

static void choose_output(int sink, RectF r) {
    static Device devices[MAX_DEVICES];
    static Item items[MENU_ITEMS];
    int n = list_devices(eRender, devices), count = 0;
    if (sink == SINK_SPEAKERS)
        items[count++] = (Item){ 2, !selected_name[sink][0], L"Windows default" };
    for (int i = 0; i < n; i++) {
        if (sink == SINK_SPEAKERS && wcsstr(devices[i].name, L"CABLE")) continue;
        items[count++] = (Item){ 100 + i, !wcscmp(devices[i].name, selected_name[sink]), devices[i].name };
    }
    POINT at = { (LONG)(r.X * scale), (LONG)((r.Y + r.Height + 4) * scale) };
    ClientToScreen(window, &at);
    int chosen = popup_menu(sink == SINK_MIC ? L"VIRTUAL CABLE" : L"SPEAKERS", items, count, at, (int)r.Width);
    if (chosen == 2) {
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

static volatile LONG vcam_busy;

/* Installs the virtual camera without freezing the window. */
static unsigned __stdcall vcam_setup(void *owner) {
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (vcam_install(owner)) {
        vcam_installed = 1;
        save_dword(L"VirtualCamera", VCAM_VERSION);
        vcam_mf_start();
    }
    CoUninitialize();
    vcam_busy = 0;
    return 0;
}

static void vcam_begin(HWND owner) {
    if (!InterlockedExchange(&vcam_busy, 1))
        CloseHandle((HANDLE)_beginthreadex(NULL, 0, vcam_setup, owner, 0, NULL));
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
        { 6, ambient != 0, L"Only my voice" },
        { 7, extra[VM_KEY_CAMERA] != 0, L"Camera" },
        { 3, autostart_enabled(), L"Start with Windows" },
        { 8, 0, L"Repair virtual camera" },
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
    else if (chosen == 8) vcam_begin(window);
    else if (chosen == 7) change(VM_KEY_CAMERA, !extra[VM_KEY_CAMERA]);
    else if (chosen >= 10) change(VM_KEY_MODE, chosen - 10);
}

static void tool(int i) {
    if (i == 0) change(VM_KEY_TORCH, !extra[VM_KEY_TORCH]);
    else if (i == 1) save_dword(L"Mirror", mirror = !mirror);
    else if (i == 2) save_dword(L"Turns", turns = (turns + 1) & 3);
    else if (i == 3) video_snapshot();
    else if (recording) {
        recording = 0;
        record_stop();
    } else if (phone_connected() && enabled) {
        change(VM_KEY_CAMERA, 1);       /* recording needs the camera */
        recording = 1;
    }
}

static void click(int id) {
    if (id == HIT_POWER) toggle_power();
    else if (id == HIT_MUTE) change(VM_KEY_MUTE, !muted);
    else if (id < 32) {
        if (tab != id - HIT_TAB) { tab = id - HIT_TAB; page = 0; }
    } else {
        const Control *c = &controls[id / 32 - 1];
        if (c->kind == DEVICE) choose_output(c->key, rect_of(id));
        else if (c->key == UI_STARTUP) toggle_autostart();
        else if (c->key == UI_LINK) save_dword(L"Cable", usb_mode = id % 32);
        else if (c->kind == ACTIONS) tool(id % 32);
        else if (c->key == VM_KEY_NOISE) {      /* the last choice also removes ambient sound */
            apply(VM_KEY_AMBIENT, id % 32 == 3);
            change(VM_KEY_NOISE, id % 32 == 3 ? DSP_MAX : id % 32);
        }
        else if (c->key == VM_KEY_BOOST) {      /* low: a normal boost at half gain */
            apply(VM_KEY_GAIN, id % 32 != 0);
            change(VM_KEY_BOOST, id % 32 ? id % 32 - 1 : 0);
        }
        else if (c->key == UI_THEME) { save_dword(L"Light", light = id % 32); apply_theme(window); }
        else if (c->key == UI_COLOR) save_dword(L"Color", color = id % 32);
        else if (c->key == UI_CABLE)
            ShellExecuteW(window, L"open", L"https://vb-audio.com/Cable/", NULL, NULL, SW_SHOWNORMAL);
        else if (c->kind == SWITCH) change(c->key, !value_of(c->key));
        else change(c->key, id % 32);
    }
}

static void approach(float *value, float target, float speed) {
    *value += (target - *value) * speed;
}

/* Where the highlights and knobs belong. */
static void slide_controls(float speed) {
    for (int n = 0; n < CONTROLS; n++) {
        const Control *c = &controls[n];
        if (c->kind == BUTTON || c->kind == DEVICE || c->kind == ACTIONS) continue;
        int v = value_of(c->key);
        approach(&slide_x[n], (float)(c->kind == GRID ? v % 5 : v), speed);
        approach(&slide_y[n], (float)(c->kind == GRID ? v / 5 : 0), speed);
    }
}

/* One animation frame. Settings changed from the phone glide the same way. */
static void animate(void) {
    float target = phone_connected() && enabled && !muted ? sqrtf(peak / 32768.0f) : 0;
    approach(&shown_level, target, target > shown_level ? 0.4f : 0.08f);
    glow_phase += 0.035f;
    static int was_on = -1;
    if (was_on >= 0 && was_on != (enabled != 0)) burst = 0;
    was_on = enabled != 0;
    approach(&power_on, enabled != 0, 0.1f);
    if (burst < 1) burst += 0.03f;
    for (int id = 0; id < HIT_COUNT; id++) {
        approach(&hovering[id], hover == id, 0.18f);
        approach(&pressing[id], held == id && hover == id, 0.35f);
    }
    if (ripple_t < 1) ripple_t += 0.045f;
    approach(&intro, 1, 0.12f);
    approach(&page, 1, 0.2f);
    approach(&slide_tab, (float)tab, 0.22f);
    approach(&slide_mute, muted != 0, 0.22f);
    slide_controls(0.22f);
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
        slide_controls(1);
        RegisterHotKey(w, HOTKEY_MUTE, MOD_CONTROL | MOD_ALT | 0x4000 /* no repeat */, 'M');
        SetTimer(w, 1, FRAME_MS, NULL);
        return 0;
    case WM_TIMER: {
        /* 30 pictures a second in front, 15 behind other windows, none hidden */
        int shown = IsWindowVisible(w) && !IsIconic(w);
        UINT wait = !shown ? 160 : GetForegroundWindow() == w ? 33 : 66;
        static UINT waiting;
        if (wait != waiting) SetTimer(w, 1, waiting = wait, NULL);
        window_shown = shown && tab == TAB_CAMERA;
        /* everything below counts in steps of FRAME_MS */
        for (UINT passed = 0; passed < wait; passed += FRAME_MS) {
        if (shown) animate();
        if (++ticks % 4 == 0) {
            memmove(history, history + 1, (WAVES - 1) * sizeof *history);
            history[WAVES - 1] = shown_level;
        }
        if (ticks % 60 == 0) update_tray();
        if (ticks % 30 == 0) sync_microphone();
        if (ticks % 10 == 0) video_sync();
        if (ticks % 300 == 0) {
            local_addresses(addresses, 128);
            /* at boot the sound system may not be ready yet; also finds a new cable */
            if (!selected_name[SINK_MIC][0]) auto_select();
        }
        }
        if (shown) InvalidateRect(w, NULL, FALSE);
        return 0;
    }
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
        if (wp) {
            recording = 0;
            record_stop();
            route_microphone(0);
        }
        return 0;
    case WM_DESTROY:
        recording = 0;
        record_stop();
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
    light = load_dword(L"Light", 0) != 0;
    apply_theme(w);
    fit(w, (UINT)(scale * 96 + 0.5f));
    ShowWindow(w, show);
    if (!vcam_installed) vcam_begin(w);      /* by itself; Windows asks for permission */

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
