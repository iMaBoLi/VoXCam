/* Voice: receives the phone's microphone over UDP and plays it into an output
   device. With a virtual audio cable as that device, it becomes a microphone.
   This file: audio, network, settings. ui.h: the window and the tray icon. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <functiondiscoverykeys_devpkey.h>
#include <endpointvolume.h>
#include <process.h>
#include <math.h>
#include <wchar.h>
#include "jitter.h"
#include "protocol.h"
#include "dsp.h"

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

#define APP_KEY L"Software\\Voice"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define MAX_DEVICES 32

typedef struct { wchar_t id[128], name[128]; } Device;

static Jitter jitter;
static CRITICAL_SECTION lock;           /* guards jitter, selected_id, phone_name */
static wchar_t selected_id[128];        /* output device; empty = none */
static wchar_t selected_name[128];      /* UI thread only */
static volatile LONG generation = 1;    /* bumped to reopen the output */
static volatile LONG audio_ok;
static volatile LONG enabled = 1;       /* the power button */
static volatile DWORD last_seen_tick;   /* last packet from the phone; 0 = none */
static volatile LONG peak;
static volatile LONG muted;             /* from either side; not saved */
static volatile LONG loss;              /* lost audio packets, percent */
static volatile DWORD session_start;
static volatile LONG noise_level = DSP_MAX, boost_level = DSP_LOUDEST;
static volatile LONG ambient, voice_filter, output_mode;
static Dsp dsp;                         /* network thread only */
static wchar_t phone_name[VM_NAME_MAX + 1];

static int phone_connected(void) {
    DWORD t = last_seen_tick;
    return t && GetTickCount() - t < 2000;
}

/* ---- settings ---------------------------------------------------------- */

static DWORD load_dword(const wchar_t *name, DWORD fallback) {
    DWORD value, size = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER, APP_KEY, name, RRF_RT_REG_DWORD, NULL,
                        &value, &size) ? fallback : value;
}

static void save_dword(const wchar_t *name, DWORD value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, name, REG_DWORD, &value, sizeof value);
}

static int autostart_enabled(void) {
    return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"Voice", RRF_RT_REG_SZ, NULL, NULL, NULL);
}

/* Windows starts us minimised to the tray. */
static void set_autostart(int on) {
    if (on) {
        wchar_t path[MAX_PATH], command[MAX_PATH + 16];
        GetModuleFileNameW(NULL, path, MAX_PATH);
        swprintf(command, MAX_PATH + 16, L"\"%ls\" --tray", path);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Voice", REG_SZ, command,
                        (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Voice");
    }
}

/* A setting changed here or on the phone. */
static void apply(int key, int value) {
    if (key == VM_KEY_MUTE) {
        muted = value != 0;
        if (value) peak = 0;
    } else if (value >= 0 && value <= 2 && key == VM_KEY_NOISE) {
        noise_level = value;
        save_dword(L"Noise", value);
    } else if (value >= 0 && value <= 2 && key == VM_KEY_BOOST) {
        boost_level = value;
        save_dword(L"Boost", value);
    } else if (key == VM_KEY_AMBIENT) {
        ambient = value != 0;
        save_dword(L"Ambient", ambient);
    } else if (value >= 0 && value < FX_COUNT && key == VM_KEY_FILTER) {
        voice_filter = value;
        save_dword(L"Filter", value);
    }
}

/* ---- audio ------------------------------------------------------------- */

static IMMDeviceEnumerator *new_enumerator(void) {
    IMMDeviceEnumerator *e = NULL;
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                     &IID_IMMDeviceEnumerator, (void **)&e);
    return e;
}

static int list_devices(Device *out) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDeviceCollection *list = NULL;
    UINT n = 0;
    int count = 0;
    if (!e) return 0;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &list)))
        IMMDeviceCollection_GetCount(list, &n);
    for (UINT i = 0; i < n && count < MAX_DEVICES; i++) {
        IMMDevice *d = NULL;
        IPropertyStore *props = NULL;
        LPWSTR id = NULL;
        PROPVARIANT name;
        if (FAILED(IMMDeviceCollection_Item(list, i, &d))) continue;
        PropVariantInit(&name);
        if (SUCCEEDED(IMMDevice_GetId(d, &id)) &&
            SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &props)) &&
            SUCCEEDED(IPropertyStore_GetValue(props, &PKEY_Device_FriendlyName, &name)) &&
            name.vt == VT_LPWSTR) {
            lstrcpynW(out[count].id, id, 128);
            lstrcpynW(out[count].name, name.pwszVal, 128);
            count++;
        }
        CoTaskMemFree(id);
        PropVariantClear(&name);
        if (props) IPropertyStore_Release(props);
        IMMDevice_Release(d);
    }
    if (list) IMMDeviceCollection_Release(list);
    IMMDeviceEnumerator_Release(e);
    return count;
}

static void select_device(const Device *d) {
    EnterCriticalSection(&lock);
    lstrcpynW(selected_id, d ? d->id : L"", 128);
    LeaveCriticalSection(&lock);
    lstrcpynW(selected_name, d ? d->name : L"", 128);
    InterlockedIncrement(&generation);
}

/* The saved device, else a virtual cable. Never the speakers by default: that would echo. */
static void auto_select(void) {
    static Device devices[MAX_DEVICES];
    wchar_t saved[128] = L"";
    DWORD size = sizeof saved;
    int n = list_devices(devices);
    RegGetValueW(HKEY_CURRENT_USER, APP_KEY, L"Device", RRF_RT_REG_SZ, NULL, saved, &size);
    for (int i = 0; i < n; i++)
        if (!wcscmp(devices[i].id, saved)) { select_device(&devices[i]); return; }
    for (int i = 0; i < n; i++)
        if (wcsstr(devices[i].name, L"CABLE Input")) { select_device(&devices[i]); return; }
}

static void full_volume(IMMDevice *d) {
    IAudioEndpointVolume *v = NULL;
    if (SUCCEEDED(IMMDevice_Activate(d, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&v))) {
        IAudioEndpointVolume_SetMute(v, FALSE, NULL);
        IAudioEndpointVolume_SetMasterVolumeLevelScalar(v, 1.0f, NULL);
        IAudioEndpointVolume_Release(v);
    }
}

/* Windows often leaves a virtual cable below 100 %. Only the cable is touched:
   never the volume of real speakers. */
static void cable_to_full_volume(void) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDeviceCollection *list = NULL;
    UINT n = 0;
    if (!e) return;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eAll, DEVICE_STATE_ACTIVE, &list)))
        IMMDeviceCollection_GetCount(list, &n);
    for (UINT i = 0; i < n; i++) {
        IMMDevice *d = NULL;
        IPropertyStore *props = NULL;
        PROPVARIANT name;
        if (FAILED(IMMDeviceCollection_Item(list, i, &d))) continue;
        PropVariantInit(&name);
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &props)) &&
            SUCCEEDED(IPropertyStore_GetValue(props, &PKEY_Device_FriendlyName, &name)) &&
            name.vt == VT_LPWSTR &&
            (wcsstr(name.pwszVal, L"CABLE Input") || wcsstr(name.pwszVal, L"CABLE Output")))
            full_volume(d);
        PropVariantClear(&name);
        if (props) IPropertyStore_Release(props);
        IMMDevice_Release(d);
    }
    if (list) IMMDeviceCollection_Release(list);
    IMMDeviceEnumerator_Release(e);
}

/* Plays the jitter buffer into one device until the selection changes or fails. */
static void play(const wchar_t *id, LONG my_generation) {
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

    if (e && SUCCEEDED(IMMDeviceEnumerator_GetDevice(e, id, &d)) &&
        SUCCEEDED(IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client)) &&
        SUCCEEDED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags,
                                          400000 /* 40 ms */, 0, &f, NULL)) &&
        SUCCEEDED(IAudioClient_SetEventHandle(client, event)) &&
        SUCCEEDED(IAudioClient_GetBufferSize(client, &size)) &&
        SUCCEEDED(IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render)) &&
        SUCCEEDED(IAudioClient_Start(client))) {
        ISimpleAudioVolume *volume = NULL;    /* our slider in the volume mixer */
        if (SUCCEEDED(IAudioClient_GetService(client, &IID_ISimpleAudioVolume, (void **)&volume))) {
            ISimpleAudioVolume_SetMute(volume, FALSE, NULL);
            ISimpleAudioVolume_SetMasterVolume(volume, 1.0f, NULL);
            ISimpleAudioVolume_Release(volume);
        }
        cable_to_full_volume();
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
        wchar_t id[128];
        LONG g = generation;
        EnterCriticalSection(&lock);
        lstrcpynW(id, selected_id, 128);
        LeaveCriticalSection(&lock);
        if (id[0]) play(id, g);
        if (generation == g) Sleep(500);   /* nothing selected, or device lost: retry */
    }
    return 0;
}

/* ---- network ----------------------------------------------------------- */

static void reply(SOCKET s, const struct sockaddr_in *to, int type, int flags) {
    uint8_t p[VM_HEADER + VM_STATE + VM_NAME_MAX * 3] = { 'V', 'M', VM_VERSION };
    wchar_t name[VM_NAME_MAX + 1] = L"PC";
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &size);
    p[3] = (uint8_t)type;
    p[VM_HEADER] = (uint8_t)(flags | (enabled ? VM_ON : 0) | (audio_ok ? VM_READY : 0)
                             | (muted ? VM_MUTED : 0));
    p[VM_HEADER + 1] = (uint8_t)noise_level;
    p[VM_HEADER + 2] = (uint8_t)boost_level;
    p[VM_HEADER + 3] = (uint8_t)loss;
    p[VM_HEADER + 4] = (uint8_t)ambient;
    p[VM_HEADER + 5] = (uint8_t)voice_filter;
    p[VM_HEADER + 6] = (uint8_t)output_mode;
    int n = WideCharToMultiByte(CP_UTF8, 0, name, -1, (char *)p + VM_HEADER + VM_STATE,
                                VM_NAME_MAX * 3, NULL, NULL);
    sendto(s, (char *)p, VM_HEADER + VM_STATE + (n ? n - 1 : 0), 0, (const struct sockaddr *)to, sizeof *to);
}

static unsigned __stdcall net_thread(void *arg) {
    SOCKET s = (SOCKET)(UINT_PTR)arg;
    struct sockaddr_in from, owner = { 0 };
    uint16_t last_seq = 0;
    int have_seq = 0, received = 0, missed = 0;
    for (;;) {
        uint8_t p[VM_AUDIO_SIZE + 1];
        int fromlen = sizeof from;
        uint16_t seq = 0;
        int len = recvfrom(s, (char *)p, sizeof p, 0, (struct sockaddr *)&from, &fromlen);
        if (len == SOCKET_ERROR) { Sleep(10); continue; }
        int type = vm_parse(p, len, &seq);
        if (type == VM_DISCOVER) { reply(s, &from, VM_OFFER, 0); continue; }
        if (type != VM_AUDIO && type != VM_HELLO && type != VM_BYE && type != VM_SET) continue;

        int active = phone_connected();
        int same = from.sin_addr.s_addr == owner.sin_addr.s_addr && from.sin_port == owner.sin_port;
        if (active && !same) {                     /* one phone at a time */
            if (type == VM_HELLO) reply(s, &from, VM_STATUS, VM_BUSY);
            continue;
        }
        if (type == VM_BYE) {
            /* stopped on purpose: the next start is not muted */
            if (same) { last_seen_tick = 0; peak = 0; muted = 0; }
            continue;
        }
        if (!active) {                             /* a new session */
            owner = from;
            have_seq = 0;
            dsp_reset(&dsp);
            received = missed = 0;
            loss = 0;
            session_start = GetTickCount();
            EnterCriticalSection(&lock);
            jitter.count = jitter.head = jitter.playing = 0;
            phone_name[0] = 0;
            LeaveCriticalSection(&lock);
        }
        DWORD now = GetTickCount();
        last_seen_tick = now ? now : 1;

        if (type == VM_SET) {
            if (len >= VM_HEADER + 2) apply(p[VM_HEADER], p[VM_HEADER + 1]);
            reply(s, &from, VM_STATUS, 0);
            continue;
        }
        if (type == VM_HELLO) {
            wchar_t name[VM_NAME_MAX + 1] = { 0 };
            int n = len - VM_HEADER > VM_NAME_MAX ? VM_NAME_MAX : len - VM_HEADER;
            if (n > 0) MultiByteToWideChar(CP_UTF8, 0, (char *)p + VM_HEADER, n, name, VM_NAME_MAX);
            EnterCriticalSection(&lock);
            lstrcpynW(phone_name, name, VM_NAME_MAX + 1);
            LeaveCriticalSection(&lock);
            reply(s, &from, VM_STATUS, 0);
            continue;
        }

        if (!enabled || muted) { have_seq = 0; continue; }
        if (have_seq && !vm_seq_is_new(seq, last_seq)) continue;
        if (have_seq) {
            int gap = (uint16_t)(seq - last_seq) - 1;
            if (gap > 0 && gap < 500) missed += gap;
        }
        if (++received >= 200) {                   /* every 2 seconds */
            loss = missed * 100 / (received + missed);
            received = missed = 0;
        }
        have_seq = 1;
        last_seq = seq;
        int16_t samples[VM_SAMPLES];
        int max = 0;
        memcpy(samples, p + VM_HEADER, sizeof samples);
        dsp_process(&dsp, samples, noise_level, boost_level, ambient, voice_filter);
        for (int i = 0; i < VM_SAMPLES; i++) {
            int v = samples[i] < 0 ? -samples[i] : samples[i];
            if (v > max) max = v;
        }
        EnterCriticalSection(&lock);
        jb_push(&jitter, samples, VM_SAMPLES);
        LeaveCriticalSection(&lock);
        peak = max;
    }
    return 0;
}

#include "ui.h"

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev;
    WSADATA wsa;
    int in_tray = wcsstr(cmd, L"--tray") != NULL;

    CreateMutexW(NULL, TRUE, L"VoiceMicSingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {      /* show the running one */
        HWND other = FindWindowW(WINDOW_CLASS, NULL);
        if (other && !in_tray) {
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(other, WM_APP_SHOW, 0, 0);
        }
        return 0;
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitializeCriticalSection(&lock);
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons(VM_PORT);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr)) {
        MessageBoxW(NULL, L"UDP port 50005 is already in use by another program.",
                    L"Voice", MB_ICONERROR);
        return 1;
    }

    /* Start with Windows is on from the first run; later the user's choice wins.
       While on, the path is refreshed in case the exe was moved. */
    if (!load_dword(L"FirstRunDone", 0) || autostart_enabled()) set_autostart(1);
    save_dword(L"FirstRunDone", 1);
    enabled = load_dword(L"Enabled", 1);
    noise_level = load_dword(L"Noise", DSP_MAX) % 3;
    boost_level = load_dword(L"Boost", DSP_LOUDEST) % 3;
    ambient = load_dword(L"Ambient", 0) != 0;
    voice_filter = load_dword(L"Filter", FX_NONE) % FX_COUNT;
    auto_select();

    _beginthreadex(NULL, 0, audio_thread, NULL, 0, NULL);
    _beginthreadex(NULL, 0, net_thread, (void *)(UINT_PTR)s, 0, NULL);
    return run_ui(inst, in_tray ? SW_HIDE : show);
}
