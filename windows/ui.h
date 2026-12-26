/* The window and the tray icon. Included once by main.c. Coordinates are
   logical pixels of a 380x664 canvas, scaled to the monitor's DPI. */
#define WINDOW_CLASS L"VoiceMic"
#define WM_APP_SHOW  (WM_APP + 1)
#define WM_APP_TRAY  (WM_APP + 2)
#define UI_W 380
#define UI_H 664
#define POWER_Y 144
#define WAVES 48
#define HOTKEY_MUTE 1

/* The palette shared with the Android app. */
#define C_BG     0xFF0F1220
#define C_BG2    0xFF1B1440
#define C_CARD   0xFF1A1E33
#define C_OFF    0xFF2A2F4A
#define C_TEXT   0xFFF1F3FF
#define C_MUTED  0xFF8B91B5
#define C_VIOLET 0xFF7C5CFF
#define C_CYAN   0xFF22D3EE
#define C_GREEN  0xFF34D399
#define C_AMBER  0xFFFBBF24
#define C_RED    0xFFF87171

/* HIT_NOISE and HIT_BOOST are followed by one id per segment. */
enum { HIT_NONE, HIT_POWER, HIT_MUTE, HIT_OUTPUT, HIT_STARTUP, HIT_NOISE = 10, HIT_BOOST = 20 };

static HWND window;
static float scale = 1;
static int hover;
static float glow_phase, shown_level;
static float history[WAVES];          /* recent loudness, newest last */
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

/* ---- drawing ----------------------------------------------------------- */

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

/* align: 0 left, 1 centre, 2 right */
static void text(GpGraphics *g, const wchar_t *s, float size, int bold, ARGB color,
                 float x, float y, float w, int align) {
    GpFontFamily *family = NULL;
    GpFont *font = NULL;
    GpStringFormat *format = NULL;
    GpSolidFill *brush = NULL;
    RectF box = { x, y, w, size * 1.6f };
    if (GdipCreateFontFamilyFromName(L"Segoe UI", NULL, &family))
        GdipGetGenericFontFamilySansSerif(&family);
    GdipCreateFont(family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel, &font);
    GdipCreateStringFormat(StringFormatFlagsNoWrap, 0, &format);
    GdipSetStringFormatAlign(format, (StringAlignment)align);
    GdipSetStringFormatTrimming(format, StringTrimmingEllipsisCharacter);
    GdipCreateSolidFill(color, &brush);
    GdipDrawString(g, s, -1, font, &box, format, (GpBrush *)brush);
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

/* A translucent card with a hairline border. */
static void card(GpGraphics *g, float y, float h, int hovered) {
    GpPath *p;
    GpPen *pen;
    fill_round(g, hovered ? 0x1CFFFFFF : 0x0DFFFFFF, 20, y, 340, h, 18);
    GdipCreatePath(FillModeAlternate, &p);
    GdipCreatePen1(0x16FFFFFF, 1, UnitPixel, &pen);
    round_path(p, 20, y, 340, h, 18);
    GdipDrawPath(g, pen, p);
    GdipDeletePen(pen);
    GdipDeletePath(p);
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

/* A card with a title and three choices. */
static void segments(GpGraphics *g, float y, const wchar_t *title, const wchar_t *const *labels,
                     int chosen, int base) {
    card(g, y, 66, 0);
    text(g, title, 10.5f, 1, C_MUTED, 34, y + 9, 300, 0);
    fill_round(g, 0x40000000, 30, y + 28, 320, 30, 15);
    for (int i = 0; i < 3; i++) {
        float x = 30 + i * 320 / 3.0f;
        if (i == chosen) gradient_round(g, x + 2, y + 30, 320 / 3.0f - 4, 26, 13);
        else if (hover == base + i) fill_round(g, 0x1CFFFFFF, x + 2, y + 30, 320 / 3.0f - 4, 26, 13);
        text(g, labels[i], 12.5f, i == chosen, i == chosen ? 0xFFFFFFFF : C_MUTED,
             x, y + 34, 320 / 3.0f, 1);
    }
}

/* The app icon in small: a microphone on the gradient. */
static void logo(GpGraphics *g, float x, float y) {
    gradient_round(g, x, y, 36, 36, 10);
    fill_round(g, 0xFFFFFFFF, x + 14, y + 7, 8, 15, 4);
    GpPen *pen;
    GdipCreatePen1(0xFFFFFFFF, 2, UnitPixel, &pen);
    GdipSetPenLineCap197819(pen, LineCapRound, LineCapRound, DashCapRound);
    GdipDrawArc(g, pen, x + 10.5f, y + 10, 15, 16, 0, 180);
    GdipDrawLine(g, pen, x + 18, y + 26, x + 18, y + 29);
    GdipDrawLine(g, pen, x + 13.5f, y + 29, x + 22.5f, y + 29);
    GdipDeletePen(pen);
}

static void paint(GpGraphics *g) {
    static const wchar_t *const noise_names[] = { L"Off", L"Normal", L"Max" };
    static const wchar_t *const boost_names[] = { L"Normal", L"Loud", L"Max" };
    const float cx = UI_W / 2.0f, cy = POWER_Y;
    int on = enabled, connected = phone_connected();
    int live = on && connected && audio_ready() && !muted;

    GpPointF top = { 0, 0 }, bottom = { 0, UI_H };
    GpLineGradient *back = NULL;
    GdipCreateLineBrush(&top, &bottom, C_BG2, C_BG, WrapModeTileFlipXY, &back);
    GdipFillRectangle(g, (GpBrush *)back, 0, 0, UI_W, UI_H);
    GdipDeleteBrush((GpBrush *)back);

    /* header */
    logo(g, 20, 14);
    text(g, L"Voice", 19, 1, C_TEXT, 66, 11, 120, 0);
    text(g, L"v1.0.1", 11, 0, C_MUTED, 67, 34, 120, 0);

    const wchar_t *chip = !on ? L"OFF" : !connected ? L"WAITING" : muted ? L"MUTED" : L"CONNECTED";
    ARGB tone = !on ? C_MUTED : !connected ? C_CYAN : muted ? C_RED : C_GREEN;
    fill_round(g, (tone & 0x00FFFFFF) | 0x22000000, 248, 20, 112, 26, 13);
    fill_circle(g, tone, 263, 33, 4);
    text(g, chip, 11, 1, tone, 270, 25, 86, 1);

    /* power button: glow, turning ring, disc */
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
    if (hover == HIT_POWER) fill_circle(g, 0x1CFFFFFF, cx, cy, 62);
    ARGB symbol = on ? 0xFFFFFFFF : C_MUTED;
    arc(g, NULL, symbol, 7, cx, cy + 2, 26, -55, 290);
    line(g, symbol, 7, cx, cy - 32, cx, cy - 4);

    wchar_t title[64], detail[160], name[VM_NAME_MAX + 1];
    ARGB color = C_TEXT;
    EnterCriticalSection(&lock);
    lstrcpynW(name, phone_name, VM_NAME_MAX + 1);
    LeaveCriticalSection(&lock);
    if (!on) {
        wcscpy(title, L"Off");
        wcscpy(detail, L"Click the button to turn on");
        color = C_MUTED;
    } else if (!audio_ready()) {
        wcscpy(title, selected_name[SINK_MIC][0] ? L"Output unavailable" : L"Choose an output");
        wcscpy(detail, selected_name[SINK_MIC][0] ? L"Check the device below"
                                        : L"Install VB-CABLE, or pick a device below");
        color = C_AMBER;
    } else if (connected) {
        unsigned seconds = (GetTickCount() - session_start) / 1000;
        wcscpy(title, muted ? L"Muted" : L"Live");
        swprintf(detail, 160, L"%ls  ·  %02u:%02u%ls", name[0] ? name : L"Your phone",
                 seconds / 60, seconds % 60, loss > 3 ? L"  ·  weak network" : L"");
        color = muted ? C_RED : C_GREEN;
    } else {
        wcscpy(title, L"Ready");
        wcscpy(detail, L"Open Voice on your phone and tap the button");
    }
    text(g, title, 25, 1, color, 0, 232, UI_W, 1);
    text(g, detail, 12.5f, 0, C_MUTED, 16, 266, UI_W - 32, 1);

    /* scrolling waveform */
    GpBrush *wave = gradient(46, 270, 288);
    for (int i = 0; i < WAVES; i++) {
        float h = 3 + history[i] * 36;
        float x = 46 + i * 6.0f, y = 308 - h / 2;
        if (history[i] > 0.02f) GdipFillRectangle(g, wave, x, y, 3.5f, h);
        else fill_round(g, 0x30FFFFFF, x, y, 3.5f, 3, 1.5f);
    }
    GdipDeleteBrush(wave);

    /* mute */
    if (muted) fill_round(g, C_RED, 20, 334, 340, 40, 20);
    else card(g, 334, 40, 0);
    if (hover == HIT_MUTE) fill_round(g, 0x1CFFFFFF, 20, 334, 340, 40, 20);
    text(g, muted ? L"Unmute   (Ctrl+Alt+M)" : L"Mute   (Ctrl+Alt+M)", 13.5f, 1,
         muted ? 0xFF2A0A0A : C_TEXT, 20, 344, 340, 1);

    segments(g, 386, L"NOISE REMOVAL", noise_names, noise_level, HIT_NOISE);
    segments(g, 460, L"VOICE BOOST", boost_names, boost_level, HIT_BOOST);

    /* output device */
    card(g, 534, 54, hover == HIT_OUTPUT);
    text(g, L"OUTPUT DEVICE", 10.5f, 1, C_MUTED, 34, 542, 200, 0);
    text(g, selected_name[SINK_MIC][0] ? selected_name[SINK_MIC] : L"Not selected", 13, 0, C_TEXT, 34, 560, 286, 0);
    line(g, C_MUTED, 2, 332, 559, 338, 565);
    line(g, C_MUTED, 2, 338, 565, 344, 559);

    /* start with Windows */
    int start = autostart_enabled();
    card(g, 596, 42, hover == HIT_STARTUP);
    text(g, L"Start with Windows", 13, 0, C_TEXT, 34, 608, 220, 0);
    if (start) gradient_round(g, 300, 605, 46, 24, 12);
    else fill_round(g, 0xFF3A4064, 300, 605, 46, 24, 12);
    fill_circle(g, 0xFFFFFFFF, start ? 334 : 312, 617, 9);

    wchar_t host[VM_NAME_MAX + 1] = L"", footer[256];
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &size);
    swprintf(footer, 256, L"%ls%ls%ls", addresses, addresses[0] ? L"  ·  " : L"", host);
    text(g, footer, 11, 0, C_MUTED, 12, 643, UI_W - 24, 1);
}

/* Draws off screen first, so nothing flickers. */
static void on_paint(HWND w) {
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
        GdipSetTextRenderingHint(g, TextRenderingHintAntiAliasGridFit);
        GdipScaleWorldTransform(g, scale, scale, MatrixOrderPrepend);
        paint(g);
        GdipDeleteGraphics(g);
    }
    BitBlt(dc, 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    EndPaint(w, &ps);
}

/* ---- actions ----------------------------------------------------------- */

static int hit_test(LPARAM lp) {
    float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
    if (hypotf(x - UI_W / 2.0f, y - POWER_Y) <= 74) return HIT_POWER;
    if (x < 20 || x > 360) return HIT_NONE;
    if (y >= 334 && y <= 374) return HIT_MUTE;
    int column = (int)((x - 30) * 3 / 320);
    column = column < 0 ? 0 : column > 2 ? 2 : column;
    if (y >= 412 && y <= 448) return HIT_NOISE + column;
    if (y >= 486 && y <= 522) return HIT_BOOST + column;
    if (y >= 534 && y <= 588) return HIT_OUTPUT;
    if (y >= 596 && y <= 638) return HIT_STARTUP;
    return HIT_NONE;
}

static void update_tray(void) {
    swprintf(tray.szTip, 128, L"Voice — %ls",
             !enabled ? L"off" : muted ? L"muted" : phone_connected() ? L"live" : L"ready");
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}

static void toggle_power(void) {
    enabled = !enabled;
    save_dword(L"Enabled", enabled);
    peak = 0;
    update_tray();
    InvalidateRect(window, NULL, FALSE);
}

static void change(int key, int value) {
    apply(key, value);
    update_tray();
    InvalidateRect(window, NULL, FALSE);
}

static void choose_output(void) {
    static Device devices[MAX_DEVICES];
    int n = list_devices(eRender, devices);
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < n; i++)
        AppendMenuW(menu, MF_STRING | (wcscmp(devices[i].name, selected_name[SINK_MIC]) ? 0 : MF_CHECKED),
                    100 + i, devices[i].name);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 1, L"Get VB-CABLE (virtual microphone)…");
    POINT at = { (LONG)(20 * scale), (LONG)(590 * scale) };
    ClientToScreen(window, &at);
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD, at.x, at.y, 0, window, NULL);
    DestroyMenu(menu);
    if (chosen == 1) {
        ShellExecuteW(window, L"open", L"https://vb-audio.com/Cable/", NULL, NULL, SW_SHOWNORMAL);
    } else if (chosen >= 100) {
        const Device *d = &devices[chosen - 100];
        select_device(SINK_MIC, d);
        RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, L"Device", REG_SZ, d->id,
                        (DWORD)((wcslen(d->id) + 1) * sizeof(wchar_t)));
    }
    InvalidateRect(window, NULL, FALSE);
}

static void show_window(void) {
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
}

static void tray_menu(void) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Open Voice");
    AppendMenuW(menu, MF_STRING, 2, enabled ? L"Turn off" : L"Turn on");
    AppendMenuW(menu, MF_STRING | (muted ? MF_CHECKED : 0), 5, L"Mute\tCtrl+Alt+M");
    AppendMenuW(menu, MF_STRING | (autostart_enabled() ? MF_CHECKED : 0), 3, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 4, L"Exit");
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(window);
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window, NULL);
    DestroyMenu(menu);
    if (chosen == 1) show_window();
    else if (chosen == 2) toggle_power();
    else if (chosen == 3) { set_autostart(!autostart_enabled()); InvalidateRect(window, NULL, FALSE); }
    else if (chosen == 4) DestroyWindow(window);
    else if (chosen == 5) change(VM_KEY_MUTE, !muted);
}

/* Sizes the window for the monitor it is on. */
static void fit(HWND w, UINT dpi) {
    RECT r = { 0 };
    scale = dpi / 96.0f;
    r.right = (LONG)(UI_W * scale);
    r.bottom = (LONG)(UI_H * scale);
    AdjustWindowRect(&r, GetWindowLongW(w, GWL_STYLE), FALSE);
    SetWindowPos(w, NULL, 0, 0, r.right - r.left, r.bottom - r.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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
        wcscpy(tray.szTip, L"Voice");
        Shell_NotifyIconW(NIM_ADD, &tray);
        local_addresses(addresses, 128);
        RegisterHotKey(w, HOTKEY_MUTE, MOD_CONTROL | MOD_ALT | 0x4000 /* no repeat */, 'M');
        SetTimer(w, 1, 33, NULL);
        return 0;
    case WM_TIMER: {
        float target = phone_connected() && enabled && !muted ? sqrtf(peak / 32768.0f) : 0;
        shown_level += (target - shown_level) * (target > shown_level ? 0.6f : 0.15f);
        glow_phase += 0.07f;
        if (++ticks % 2 == 0) {
            memmove(history, history + 1, (WAVES - 1) * sizeof *history);
            history[WAVES - 1] = shown_level;
        }
        if (ticks % 30 == 0) update_tray();
        if (ticks % 15 == 0) sync_microphone();
        if (ticks % 150 == 0) {
            local_addresses(addresses, 128);
            /* at boot the sound system may not be ready yet; also finds a new cable */
            if (!selected_name[SINK_MIC][0]) auto_select();
        }
        if (IsWindowVisible(w) && !IsIconic(w)) InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    case WM_PAINT:
        on_paint(w);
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
    case WM_LBUTTONUP:
        {
            int hit = hit_test(lp);
            if (hit >= HIT_BOOST) change(VM_KEY_BOOST, hit - HIT_BOOST);
            else if (hit >= HIT_NOISE) change(VM_KEY_NOISE, hit - HIT_NOISE);
        }
        switch (hit_test(lp)) {
        case HIT_MUTE: change(VM_KEY_MUTE, !muted); break;
        case HIT_POWER: toggle_power(); break;
        case HIT_OUTPUT: choose_output(); break;
        case HIT_STARTUP: set_autostart(!autostart_enabled()); InvalidateRect(w, NULL, FALSE); break;
        }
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

static int run_ui(HINSTANCE inst, int show) {
    GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR token;
    MSG msg;
    GdiplusStartup(&token, &input, NULL);

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = window_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = WINDOW_CLASS;
    RegisterClassW(&wc);
    HWND w = CreateWindowW(WINDOW_CLASS, L"Voice", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                           CW_USEDEFAULT, CW_USEDEFAULT, UI_W, UI_H, NULL, NULL, inst, NULL);
    BOOL dark = TRUE;
    COLORREF caption = RGB(0x0F, 0x12, 0x20);
    DwmSetWindowAttribute(w, 20 /* dark title bar */, &dark, sizeof dark);
    DwmSetWindowAttribute(w, 35 /* caption colour, Windows 11 */, &caption, sizeof caption);
    HDC screen = GetDC(NULL);
    fit(w, GetDeviceCaps(screen, LOGPIXELSX));
    ReleaseDC(NULL, screen);
    ShowWindow(w, show);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    GdiplusShutdown(token);
    return 0;
}
