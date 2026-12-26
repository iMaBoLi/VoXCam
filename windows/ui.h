/* The window and the tray icon. Included once by main.c. Coordinates are
   logical pixels of a 360x610 canvas, scaled to the monitor's DPI. */
#define WINDOW_CLASS L"VoiceMic"
#define WM_APP_SHOW  (WM_APP + 1)
#define WM_APP_TRAY  (WM_APP + 2)
#define UI_W 360
#define UI_H 610

/* The palette shared with the Android app. */
#define C_BG     0xFF0F1220
#define C_CARD   0xFF1A1E33
#define C_OFF    0xFF2A2F4A
#define C_TEXT   0xFFF1F3FF
#define C_MUTED  0xFF8B91B5
#define C_VIOLET 0xFF7C5CFF
#define C_CYAN   0xFF22D3EE
#define C_GREEN  0xFF34D399
#define C_AMBER  0xFFFBBF24

enum { HIT_NONE, HIT_POWER, HIT_OUTPUT, HIT_STARTUP };

static HWND window;
static float scale = 1;
static int hover;
static float glow_phase, shown_level;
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

/* The power symbol: a ring open at the top and a bar through the gap. */
static void power_symbol(GpGraphics *g, ARGB color, float cx, float cy) {
    GpPen *pen;
    GdipCreatePen1(color, 8, UnitPixel, &pen);
    GdipSetPenLineCap197819(pen, LineCapRound, LineCapRound, DashCapRound);
    GdipDrawArc(g, pen, cx - 30, cy - 28, 60, 60, -55, 290);
    GdipDrawLine(g, pen, cx, cy - 36, cx, cy - 4);
    GdipDeletePen(pen);
}

static void paint(GpGraphics *g) {
    const float cx = UI_W / 2.0f, cy = 190;
    int on = enabled, connected = phone_connected();
    int live = on && connected && audio_ok;

    GdipGraphicsClear(g, C_BG);
    text(g, L"Voice", 24, 1, C_TEXT, 24, 18, 200, 0);
    text(g, L"Your phone is your microphone", 12.5f, 0, C_MUTED, 24, 50, 300, 0);

    /* glow: breathes while on, follows the voice while live */
    if (on) {
        float breathe = 0.5f + 0.5f * sinf(glow_phase);
        float spread = live ? 6 + shown_level * 26 : 4 + breathe * 8;
        ARGB tint = live ? 0x0022D3EE : 0x007C5CFF;
        for (int i = 3; i >= 1; i--)
            fill_circle(g, tint | 0x16000000, cx, cy, 76 + spread * i / 2);
    }
    fill_circle(g, C_CARD, cx, cy, 82);
    if (on) {
        GpBrush *b = gradient(cx - 70, cy - 70, 140);
        GdipFillEllipse(g, b, cx - 70, cy - 70, 140, 140);
        GdipDeleteBrush(b);
    } else {
        fill_circle(g, C_OFF, cx, cy, 70);
    }
    if (hover == HIT_POWER) fill_circle(g, 0x1AFFFFFF, cx, cy, 70);
    power_symbol(g, on ? 0xFFFFFFFF : C_MUTED, cx, cy);

    wchar_t title[64], detail[160], name[VM_NAME_MAX + 1];
    ARGB color = C_TEXT;
    EnterCriticalSection(&lock);
    lstrcpynW(name, phone_name, VM_NAME_MAX + 1);
    LeaveCriticalSection(&lock);
    if (!on) {
        wcscpy(title, L"Off");
        wcscpy(detail, L"Click the button to turn on");
        color = C_MUTED;
    } else if (!audio_ok) {
        wcscpy(title, selected_name[0] ? L"Output unavailable" : L"Choose an output");
        wcscpy(detail, selected_name[0] ? L"Check the device below"
                                        : L"Install VB-CABLE, or pick a device below");
        color = C_AMBER;
    } else if (connected) {
        wcscpy(title, L"Live");
        swprintf(detail, 160, L"Connected to %ls", name[0] ? name : L"your phone");
        color = C_GREEN;
    } else {
        wcscpy(title, L"Ready");
        wcscpy(detail, L"Open Voice on your phone and tap the button");
    }
    text(g, title, 26, 1, color, 0, 298, UI_W, 1);
    text(g, detail, 13, 0, C_MUTED, 16, 336, UI_W - 32, 1);

    /* level meter */
    GpBrush *bars = gradient(60, 370, 240);
    for (int i = 0; i < 31; i++) {
        float wave = 0.35f + 0.65f * fabsf(sinf(i * 0.9f + glow_phase * 4));
        float h = 4 + (live ? shown_level * 30 * wave : 0);
        float x = 60 + i * 7.9f, y = 385 - h / 2;
        if (live && shown_level > 0.02f) GdipFillRectangle(g, bars, x, y, 4, h);
        else fill_round(g, C_OFF, x, y, 4, 4, 2);
    }
    GdipDeleteBrush(bars);

    /* output device */
    fill_round(g, hover == HIT_OUTPUT ? C_OFF : C_CARD, 20, 416, 320, 68, 16);
    text(g, L"OUTPUT DEVICE", 10.5f, 1, C_MUTED, 36, 429, 200, 0);
    text(g, selected_name[0] ? selected_name : L"Not selected", 14, 0, C_TEXT, 36, 449, 270, 0);
    GpPen *chevron;
    GdipCreatePen1(C_MUTED, 2, UnitPixel, &chevron);
    GdipDrawLine(g, chevron, 312, 447, 318, 453);
    GdipDrawLine(g, chevron, 318, 453, 324, 447);
    GdipDeletePen(chevron);

    /* start with Windows */
    int start = autostart_enabled();
    fill_round(g, hover == HIT_STARTUP ? C_OFF : C_CARD, 20, 496, 320, 56, 16);
    text(g, L"Start with Windows", 14, 0, C_TEXT, 36, 514, 220, 0);
    if (start) {
        GpBrush *b = gradient(276, 511, 48);
        GpPath *p;
        GdipCreatePath(FillModeAlternate, &p);
        round_path(p, 276, 511, 48, 26, 13);
        GdipFillPath(g, b, p);
        GdipDeletePath(p);
        GdipDeleteBrush(b);
    } else {
        fill_round(g, 0xFF3A4064, 276, 511, 48, 26, 13);
    }
    fill_circle(g, 0xFFFFFFFF, start ? 311 : 289, 524, 10);

    wchar_t host[VM_NAME_MAX + 1] = L"", footer[256];
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, host, &size);
    swprintf(footer, 256, L"%ls%ls%ls", addresses, addresses[0] ? L"  ·  " : L"", host);
    text(g, footer, 11.5f, 0, C_MUTED, 12, 574, UI_W - 24, 1);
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
    if (hypotf(x - UI_W / 2.0f, y - 190) <= 82) return HIT_POWER;
    if (x >= 20 && x <= 340 && y >= 416 && y <= 484) return HIT_OUTPUT;
    if (x >= 20 && x <= 340 && y >= 496 && y <= 552) return HIT_STARTUP;
    return HIT_NONE;
}

static void update_tray(void) {
    swprintf(tray.szTip, 128, L"Voice — %ls",
             !enabled ? L"off" : phone_connected() ? L"live" : L"ready");
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}

static void toggle_power(void) {
    enabled = !enabled;
    save_dword(L"Enabled", enabled);
    peak = 0;
    update_tray();
    InvalidateRect(window, NULL, FALSE);
}

static void choose_output(void) {
    static Device devices[MAX_DEVICES];
    int n = list_devices(devices);
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < n; i++)
        AppendMenuW(menu, MF_STRING | (wcscmp(devices[i].name, selected_name) ? 0 : MF_CHECKED),
                    100 + i, devices[i].name);
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 1, L"Get VB-CABLE (virtual microphone)…");
    POINT at = { (LONG)(20 * scale), (LONG)(486 * scale) };
    ClientToScreen(window, &at);
    int chosen = TrackPopupMenu(menu, TPM_RETURNCMD, at.x, at.y, 0, window, NULL);
    DestroyMenu(menu);
    if (chosen == 1) {
        ShellExecuteW(window, L"open", L"https://vb-audio.com/Cable/", NULL, NULL, SW_SHOWNORMAL);
    } else if (chosen >= 100) {
        const Device *d = &devices[chosen - 100];
        select_device(d);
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
        SetTimer(w, 1, 33, NULL);
        return 0;
    case WM_TIMER: {
        float target = phone_connected() && enabled ? sqrtf(peak / 32768.0f) : 0;
        shown_level += (target - shown_level) * (target > shown_level ? 0.6f : 0.15f);
        glow_phase += 0.07f;
        ticks++;
        if (ticks % 30 == 0) update_tray();
        if (ticks % 150 == 0) {
            local_addresses(addresses, 128);
            /* at boot the sound system may not be ready yet; also finds a new cable */
            if (!selected_name[0]) auto_select();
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
        switch (hit_test(lp)) {
        case HIT_POWER: toggle_power(); break;
        case HIT_OUTPUT: choose_output(); break;
        case HIT_STARTUP: set_autostart(!autostart_enabled()); InvalidateRect(w, NULL, FALSE); break;
        }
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
    case WM_DESTROY:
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
