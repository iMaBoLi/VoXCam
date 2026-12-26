/* Receives the phone's microphone over UDP and plays it into a chosen output
   device. With a virtual audio cable as that device, it becomes a microphone. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <iphlpapi.h>
#include <commctrl.h>
#include <functiondiscoverykeys_devpkey.h>
#include <process.h>
#include <wchar.h>
#include "jitter.h"
#include "protocol.h"

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

#define MAX_DEVICES 64

static Jitter jitter;
static CRITICAL_SECTION lock;
static wchar_t *device_ids[MAX_DEVICES];
static int device_count;
static volatile LONG selected;          /* device index */
static volatile LONG generation = 1;    /* bumped to reopen the output */
static volatile LONG audio_ok;
static volatile DWORD last_audio_tick;  /* 0 = never */
static volatile LONG peak;
static wchar_t phone_ip[64];
static HWND combo, status, level;

static IMMDeviceEnumerator *new_enumerator(void) {
    IMMDeviceEnumerator *e = NULL;
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                     &IID_IMMDeviceEnumerator, (void **)&e);
    return e;
}

/* Fills the combo box and preselects a virtual cable if there is one. */
static void list_devices(void) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDeviceCollection *list = NULL;
    UINT n = 0;
    int cable = -1;
    if (!e) return;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &list)))
        IMMDeviceCollection_GetCount(list, &n);
    for (UINT i = 0; i < n && device_count < MAX_DEVICES; i++) {
        IMMDevice *d = NULL;
        IPropertyStore *props = NULL;
        PROPVARIANT name;
        if (FAILED(IMMDeviceCollection_Item(list, i, &d))) continue;
        PropVariantInit(&name);
        if (SUCCEEDED(IMMDevice_GetId(d, &device_ids[device_count])) &&
            SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &props)) &&
            SUCCEEDED(IPropertyStore_GetValue(props, &PKEY_Device_FriendlyName, &name)) &&
            name.vt == VT_LPWSTR) {
            SendMessage(combo, CB_ADDSTRING, 0, (LPARAM)name.pwszVal);
            if (cable < 0 && wcsstr(name.pwszVal, L"CABLE Input")) cable = device_count;
            device_count++;
        }
        PropVariantClear(&name);
        if (props) IPropertyStore_Release(props);
        IMMDevice_Release(d);
    }
    if (list) IMMDeviceCollection_Release(list);
    IMMDeviceEnumerator_Release(e);

    selected = cable;   /* never default to the speakers: that would echo */
    SendMessage(combo, CB_SETCURSEL, (WPARAM)cable, 0);
}

/* Plays the jitter buffer into one device until the selection changes or fails. */
static void play(int index, LONG my_generation) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDevice *d = NULL;
    IAudioClient *client = NULL;
    IAudioRenderClient *render = NULL;
    HANDLE event = CreateEvent(NULL, FALSE, FALSE, NULL);
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                  AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                  AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    UINT32 size = 0;

    if (e && SUCCEEDED(IMMDeviceEnumerator_GetDevice(e, device_ids[index], &d)) &&
        SUCCEEDED(IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client)) &&
        SUCCEEDED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags,
                                          400000 /* 40 ms */, 0, &f, NULL)) &&
        SUCCEEDED(IAudioClient_SetEventHandle(client, event)) &&
        SUCCEEDED(IAudioClient_GetBufferSize(client, &size)) &&
        SUCCEEDED(IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render)) &&
        SUCCEEDED(IAudioClient_Start(client))) {
        audio_ok = 1;
        while (generation == my_generation) {
            UINT32 padding = 0;
            BYTE *buf = NULL;
            WaitForSingleObject(event, 200);
            if (FAILED(IAudioClient_GetCurrentPadding(client, &padding))) break;
            UINT32 n = size - padding;
            if (!n) continue;
            if (FAILED(IAudioRenderClient_GetBuffer(render, n, &buf))) break;
            EnterCriticalSection(&lock);
            jb_pop(&jitter, (int16_t *)buf, (int)n);
            LeaveCriticalSection(&lock);
            IAudioRenderClient_ReleaseBuffer(render, n, 0);
        }
        IAudioClient_Stop(client);
    }
    audio_ok = 0;
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    if (d) IMMDevice_Release(d);
    if (e) IMMDeviceEnumerator_Release(e);
    CloseHandle(event);
}

static unsigned __stdcall audio_thread(void *arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        LONG g = generation;
        int index = selected;
        if (index >= 0 && index < device_count) play(index, g);
        if (generation == g) Sleep(500);   /* nothing selected, or device lost: retry */
    }
    return 0;
}

static unsigned __stdcall net_thread(void *arg) {
    SOCKET s = (SOCKET)(UINT_PTR)arg;
    struct sockaddr_in from, owner = { 0 };
    uint16_t last_seq = 0;
    unsigned packets = 0;
    for (;;) {
        uint8_t p[VM_AUDIO_SIZE + 1];
        int fromlen = sizeof from;
        uint16_t seq;
        int len = recvfrom(s, (char *)p, sizeof p, 0, (struct sockaddr *)&from, &fromlen);
        if (len == SOCKET_ERROR) { Sleep(10); continue; }
        int type = vm_parse(p, len, &seq);
        uint8_t reply[VM_HEADER] = { 'V', 'M', 1 };
        if (type == VM_DISCOVER) {
            reply[3] = VM_OFFER;
            sendto(s, (char *)reply, sizeof reply, 0, (struct sockaddr *)&from, fromlen);
            continue;
        }
        if (type != VM_AUDIO) continue;

        DWORD now = GetTickCount();
        int active = last_audio_tick && now - last_audio_tick < 2000;
        int same = from.sin_addr.s_addr == owner.sin_addr.s_addr && from.sin_port == owner.sin_port;
        if (active && !same) continue;
        if (active && !vm_seq_is_new(seq, last_seq)) continue;

        int16_t samples[VM_SAMPLES];
        int max = 0;
        memcpy(samples, p + VM_HEADER, sizeof samples);
        for (int i = 0; i < VM_SAMPLES; i++) {
            int v = samples[i] < 0 ? -samples[i] : samples[i];
            if (v > max) max = v;
        }
        EnterCriticalSection(&lock);
        if (!active) jitter.count = jitter.head = jitter.playing = 0;
        jb_push(&jitter, samples, VM_SAMPLES);
        if (!same) InetNtopW(AF_INET, &from.sin_addr, phone_ip, 64);
        LeaveCriticalSection(&lock);
        owner = from;
        last_seq = seq;
        last_audio_tick = now ? now : 1;
        peak = max;
        if (packets++ % 50 == 0) {
            reply[3] = VM_ACK;
            sendto(s, (char *)reply, sizeof reply, 0, (struct sockaddr *)&from, fromlen);
        }
    }
    return 0;
}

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
            if (used + wcslen(ip) + wcslen(a->FriendlyName) + 8 < cap)
                swprintf(out + used, cap - used, L"%ls   (%ls)\r\n", ip, a->FriendlyName);
        }
    }
    free(all);
}

static HWND child(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
                  int y, int h) {
    HWND w = CreateWindowEx(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                            16, y, 388, h, parent, NULL, NULL, NULL);
    SendMessage(w, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return w;
}

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static HWND addresses;
    static int ticks;
    switch (msg) {
    case WM_CREATE:
        child(w, L"STATIC", L"خروجی صدا (برای میکروفون: CABLE Input):", 0, 12, 20);
        combo = child(w, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 34, 240);
        status = child(w, L"STATIC", L"", 0, 70, 40);
        level = child(w, L"msctls_progress32", L"", 0, 114, 14);
        SendMessage(level, PBM_SETRANGE32, 0, 32767);
        child(w, L"STATIC", L"آدرس این کامپیوتر:", 0, 140, 20);
        addresses = child(w, L"EDIT", L"", ES_MULTILINE | ES_READONLY, 162, 80);
        list_devices();
        SetTimer(w, 1, 100, NULL);
        return 0;
    case WM_COMMAND:
        if ((HWND)lp == combo && HIWORD(wp) == CBN_SELCHANGE) {
            selected = (LONG)SendMessage(combo, CB_GETCURSEL, 0, 0);
            InterlockedIncrement(&generation);
        }
        return 0;
    case WM_TIMER: {
        int connected = last_audio_tick && GetTickCount() - last_audio_tick < 2000;
        SendMessage(level, PBM_SETPOS, connected ? peak : 0, 0);
        if (ticks % 5 == 0) {
            wchar_t text[200], old[200];
            if (selected < 0)
                wcscpy(text, L"کابل صوتی مجازی پیدا نشد. یک خروجی انتخاب کنید (راهنما: README).");
            else if (!audio_ok)
                wcscpy(text, L"خروجی صدا باز نشد.");
            else if (connected) {
                EnterCriticalSection(&lock);
                swprintf(text, 200, L"متصل به گوشی: %ls", phone_ip);
                LeaveCriticalSection(&lock);
            } else
                wcscpy(text, L"در انتظار گوشی…");
            GetWindowText(status, old, 200);
            if (wcscmp(text, old)) SetWindowText(status, text);
        }
        if (ticks++ % 50 == 0) {
            wchar_t text[1024], old[1024];
            local_addresses(text, 1024);
            GetWindowText(addresses, old, 1024);
            if (wcscmp(text, old)) SetWindowText(addresses, text);
        }
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(w, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev; (void)cmd;
    WSADATA wsa;
    MSG msg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitializeCriticalSection(&lock);
    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons(VM_PORT);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr)) {
        MessageBox(NULL, L"پورت 50005 در حال استفاده است. شاید برنامه از قبل باز است.",
                   L"Voice", MB_ICONERROR);
        return 1;
    }

    WNDCLASS wc = { 0 };
    wc.lpfnWndProc = window_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"VoiceMic";
    RegisterClass(&wc);
    InitCommonControls();           /* progress bar class */

    RECT r = { 0, 0, 420, 256 };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    HWND w = CreateWindow(wc.lpszClassName, L"Voice", style, CW_USEDEFAULT, CW_USEDEFAULT,
                          r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    ShowWindow(w, show);
    _beginthreadex(NULL, 0, audio_thread, NULL, 0, NULL);
    _beginthreadex(NULL, 0, net_thread, (void *)(UINT_PTR)s, 0, NULL);

    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessage(w, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return 0;
}
