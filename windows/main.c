/* VoXCam: receives the phone's microphone over UDP and plays it into an output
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
#include <shlobj.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <functiondiscoverykeys_devpkey.h>
#include <endpointvolume.h>
#include <process.h>
#include <stdio.h>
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

#define APP_KEY L"Software\\VoXCam"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define MAX_DEVICES 32

typedef struct { wchar_t id[128], name[128]; } Device;

/* The voice can go to two places, each with its own thread and buffer. */
enum { SINK_MIC, SINK_SPEAKERS, SINKS };

static Jitter jitter[SINKS];
static CRITICAL_SECTION lock;           /* guards jitter, selected_id, phone_name */
static wchar_t selected_id[SINKS][128]; /* empty: no cable / the default speakers */
static wchar_t selected_name[SINKS][128];       /* UI thread only */
static volatile LONG generation = 1;    /* bumped to reopen the outputs */
static volatile LONG sink_ok[SINKS];
static volatile LONG enabled = 1;       /* the power button */
static volatile DWORD last_seen_tick;   /* last packet from the phone; 0 = none */
static volatile LONG peak;
static volatile LONG muted;             /* from either side; not saved */
static volatile LONG loss;              /* lost audio packets, percent */
static volatile DWORD session_start;
static volatile LONG noise_level = DSP_MAX, boost_level = DSP_LOUDEST;
static volatile LONG ambient, voice_filter, output_mode;
/* camera and gain settings, by VM_KEY_*; the camera and torch are never saved */
static volatile LONG extra[VM_KEYS];
static const int extra_max[VM_KEYS] = { 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 5, 5, 2, 3, 4, 4 };
static const int extra_default[VM_KEYS] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 1, 1, 2, 0 };
static const wchar_t *const extra_value[VM_KEYS] = { 0, 0, 0, 0, 0, 0, 0, 0,
    L"Facing", 0, L"Zoom", L"Resolution2", L"Fps2", L"Quality", L"Gain",
    L"Exposure", L"WhiteBalance" };
static volatile LONG owner_ip;          /* of the phone being served */
static Dsp dsp;                         /* network thread only */
static wchar_t phone_name[VM_NAME_MAX + 1];

static int sink_wanted(int sink) {
    return output_mode == VM_MODE_BOTH ||
           output_mode == (sink == SINK_MIC ? VM_MODE_MIC : VM_MODE_SPEAKERS);
}

/* Every output the mode needs is open. */
static int audio_ready(void) {
    for (int i = 0; i < SINKS; i++)
        if (sink_wanted(i) && !sink_ok[i]) return 0;
    return 1;
}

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
    return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"VoXCam", RRF_RT_REG_SZ, NULL, NULL, NULL);
}

/* Windows starts us minimised to the tray. */
static void set_autostart(int on) {
    if (on) {
        wchar_t path[MAX_PATH], command[MAX_PATH + 16];
        GetModuleFileNameW(NULL, path, MAX_PATH);
        swprintf(command, MAX_PATH + 16, L"\"%ls\" --tray", path);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"VoXCam", REG_SZ, command,
                        (DWORD)((wcslen(command) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"VoXCam");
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
    } else if (value >= 0 && value <= VM_MODE_BOTH && key == VM_KEY_MODE && value != output_mode) {
        output_mode = value;
        save_dword(L"Mode", value);
        InterlockedIncrement(&generation);
    } else if (key >= VM_KEY_CAMERA && key < VM_KEYS && value >= 0 && value <= extra_max[key]) {
        extra[key] = value;
        if (extra_value[key]) save_dword(extra_value[key], value);
    }
}

/* ---- audio ------------------------------------------------------------- */

static IMMDeviceEnumerator *new_enumerator(void) {
    IMMDeviceEnumerator *e = NULL;
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                     &IID_IMMDeviceEnumerator, (void **)&e);
    return e;
}

static int list_devices(EDataFlow flow, Device *out) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDeviceCollection *list = NULL;
    UINT n = 0;
    int count = 0;
    if (!e) return 0;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, flow, DEVICE_STATE_ACTIVE, &list)))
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

static void select_device(int sink, const Device *d) {
    EnterCriticalSection(&lock);
    lstrcpynW(selected_id[sink], d ? d->id : L"", 128);
    LeaveCriticalSection(&lock);
    lstrcpynW(selected_name[sink], d ? d->name : L"", 128);
    InterlockedIncrement(&generation);
}

static const wchar_t *const device_value[SINKS] = { L"Device", L"Speaker" };

/* The saved devices. Without one, the microphone uses a virtual cable (never real
   speakers: that would echo) and the speakers follow the Windows default. */
static void auto_select(void) {
    static Device devices[MAX_DEVICES];
    int n = list_devices(eRender, devices);
    for (int sink = 0; sink < SINKS; sink++) {
        wchar_t saved[128] = L"";
        DWORD size = sizeof saved;
        const Device *found = NULL;
        if (selected_id[sink][0]) continue;
        RegGetValueW(HKEY_CURRENT_USER, APP_KEY, device_value[sink], RRF_RT_REG_SZ, NULL, saved, &size);
        for (int i = 0; i < n; i++)
            if (!wcscmp(devices[i].id, saved)) found = &devices[i];
        for (int i = 0; i < n && !found && sink == SINK_MIC; i++)
            if (wcsstr(devices[i].name, L"CABLE Input")) found = &devices[i];
        if (found) select_device(sink, found);
    }
}

/* ---- the default microphone -------------------------------------------- */

/* Telegram and most chat apps record from the Windows default microphone. In the
   microphone modes, while the phone is connected, that is the cable. Windows has no
   documented call for this; IPolicyConfig is what sound switching tools use. */
typedef struct PolicyConfig PolicyConfig;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(PolicyConfig *, REFIID, void **);
    ULONG (WINAPI *AddRef)(PolicyConfig *);
    ULONG (WINAPI *Release)(PolicyConfig *);
    void *unused[10];
    HRESULT (WINAPI *SetDefaultEndpoint)(PolicyConfig *, LPCWSTR, ERole);
} PolicyConfigVtbl;
struct PolicyConfig { const PolicyConfigVtbl *v; };

static const GUID clsid_policy =
    { 0x870af99c, 0x171d, 0x4f9e, { 0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9 } };
static const GUID iid_policy =
    { 0xf8679f50, 0x850a, 0x41cf, { 0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8 } };
/* the user's own microphone for each role, kept in the registry in case we crash */
static const wchar_t *const previous_value[] = { L"PreviousMic0", L"PreviousMic1", L"PreviousMic2" };

static int default_device(EDataFlow flow, ERole role, wchar_t *id) {
    IMMDeviceEnumerator *e = new_enumerator();
    IMMDevice *d = NULL;
    LPWSTR found = NULL;
    id[0] = 0;
    if (e && SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, flow, role, &d)) &&
        SUCCEEDED(IMMDevice_GetId(d, &found)))
        lstrcpynW(id, found, 128);
    CoTaskMemFree(found);
    if (d) IMMDevice_Release(d);
    if (e) IMMDeviceEnumerator_Release(e);
    return id[0] != 0;
}

/* on: make the cable the default microphone; off: give the user's own one back.
   Returns 1 if the cable is now the default. UI thread only. */
static int route_microphone(int on) {
    static Device devices[MAX_DEVICES];
    const wchar_t *cable = NULL;
    PolicyConfig *policy = NULL;
    int n = list_devices(eCapture, devices), routed = 0;
    for (int i = 0; i < n; i++)
        if (wcsstr(devices[i].name, L"CABLE Output")) cable = devices[i].id;
    if (!cable || FAILED(CoCreateInstance(&clsid_policy, NULL, CLSCTX_ALL, &iid_policy,
                                          (void **)&policy)))
        return 0;
    for (int role = eConsole; role <= eCommunications; role++) {
        wchar_t current[128], previous[128] = L"";
        DWORD size = sizeof previous;
        default_device(eCapture, role, current);
        if (on) {
            if (!wcscmp(current, cable)) { routed = 1; continue; }
            if (current[0])
                RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, previous_value[role], REG_SZ, current,
                                (DWORD)((wcslen(current) + 1) * sizeof(wchar_t)));
            routed |= SUCCEEDED(policy->v->SetDefaultEndpoint(policy, cable, role));
        } else if (!RegGetValueW(HKEY_CURRENT_USER, APP_KEY, previous_value[role], RRF_RT_REG_SZ,
                                 NULL, previous, &size)) {
            /* leave it alone if the user picked something else meanwhile */
            if (!wcscmp(current, cable)) policy->v->SetDefaultEndpoint(policy, previous, role);
            RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, previous_value[role]);
        }
    }
    policy->v->Release(policy);
    return routed;
}

static int mic_routed;                  /* UI thread only */

/* Call regularly and after every change. */
static void sync_microphone(void) {
    static int applied = -1;
    int want = enabled && sink_wanted(SINK_MIC) && phone_connected();
    if (want == applied) return;
    applied = want;
    mic_routed = route_microphone(want);
}

/* The speakers to use when none was chosen: the default, but never the cable. */
static void default_speakers(wchar_t *id) {
    static Device devices[MAX_DEVICES];        /* speaker thread only */
    int n = list_devices(eRender, devices);
    default_device(eRender, eMultimedia, id);
    for (int i = 0; i < n; i++)
        if (!wcscmp(devices[i].id, id) && !wcsstr(devices[i].name, L"CABLE")) return;
    id[0] = 0;
    for (int i = 0; i < n; i++)
        if (!wcsstr(devices[i].name, L"CABLE")) { lstrcpynW(id, devices[i].id, 128); return; }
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

/* Plays a jitter buffer into one device until the selection changes or fails.
   follow: the device was picked as the default, so move when the default does. */
static void play(int sink, const wchar_t *id, int follow, LONG my_generation) {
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
        if (sink == SINK_MIC) cable_to_full_volume();
        sink_ok[sink] = 1;
        DWORD checked = GetTickCount();
        while (generation == my_generation) {
            UINT32 padding = 0;
            BYTE *buf = NULL;
            WaitForSingleObject(event, 200);
            if (FAILED(IAudioClient_GetCurrentPadding(client, &padding))) break;
            UINT32 n = size - padding;
            if (!n) continue;
            if (FAILED(IAudioRenderClient_GetBuffer(render, n, &buf))) break;
            EnterCriticalSection(&lock);
            jb_pop(&jitter[sink], (int16_t *)buf, (int)n);
            LeaveCriticalSection(&lock);
            IAudioRenderClient_ReleaseBuffer(render, n, 0);
            if (follow && GetTickCount() - checked > 5000) {
                wchar_t now[128];
                default_speakers(now);
                checked = GetTickCount();
                if (wcscmp(now, id)) break;
            }
        }
        IAudioClient_Stop(client);
    }
    sink_ok[sink] = 0;
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    if (d) IMMDevice_Release(d);
    if (e) IMMDeviceEnumerator_Release(e);
    CloseHandle(event);
}

static unsigned __stdcall audio_thread(void *arg) {
    int sink = (int)(INT_PTR)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        wchar_t id[128];
        LONG g = generation;
        int follow = 0;
        EnterCriticalSection(&lock);
        lstrcpynW(id, selected_id[sink], 128);
        LeaveCriticalSection(&lock);
        if (sink_wanted(sink)) {
            if (!id[0] && sink == SINK_SPEAKERS) {
                default_speakers(id);
                follow = 1;
            }
            if (id[0]) play(sink, id, follow, g);
        }
        if (generation == g) Sleep(500);   /* nothing to do, or device lost: retry */
    }
    return 0;
}

/* ---- network ----------------------------------------------------------- */

/* A phone on the network (UDP), or on the USB cable (TCP through adb). */
typedef struct { SOCKET s; struct sockaddr_in addr; int tcp; } Peer;

static void reply(const Peer *to, int type, int flags) {
    uint8_t buffer[2 + VM_HEADER + VM_STATE + VM_NAME_MAX * 3] = { 0, 0, 'V', 'M', VM_VERSION };
    uint8_t *p = buffer + 2;            /* room for the length on TCP */
    wchar_t name[VM_NAME_MAX + 1] = L"PC";
    DWORD size = VM_NAME_MAX + 1;
    GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &size);
    p[3] = (uint8_t)type;
    p[VM_HEADER] = (uint8_t)(flags | (enabled ? VM_ON : 0) | (audio_ready() ? VM_READY : 0)
                             | (muted ? VM_MUTED : 0));
    p[VM_HEADER + 1] = (uint8_t)noise_level;
    p[VM_HEADER + 2] = (uint8_t)boost_level;
    p[VM_HEADER + 3] = (uint8_t)loss;
    p[VM_HEADER + 4] = (uint8_t)ambient;
    p[VM_HEADER + 5] = (uint8_t)voice_filter;
    p[VM_HEADER + 6] = (uint8_t)output_mode;
    for (int key = VM_KEY_CAMERA; key < VM_KEYS; key++) p[VM_HEADER + key] = (uint8_t)extra[key];
    int n = WideCharToMultiByte(CP_UTF8, 0, name, -1, (char *)p + VM_HEADER + VM_STATE,
                                VM_NAME_MAX * 3, NULL, NULL);
    int length = VM_HEADER + VM_STATE + (n ? n - 1 : 0);
    if (to->tcp) {
        buffer[0] = (uint8_t)length;
        buffer[1] = (uint8_t)(length >> 8);
        send(to->s, (char *)buffer, length + 2, 0);
    } else {
        sendto(to->s, (char *)p, length, 0, (const struct sockaddr *)&to->addr, sizeof to->addr);
    }
}

/* One packet of either transport; net_lock is held. */
static void handle(const Peer *from, const uint8_t *p, int len) {
    static struct sockaddr_in owner;
    static uint16_t last_seq;
    static int have_seq, received, missed;
    uint16_t seq = 0;
    int type = vm_parse(p, len, &seq);
    if (type == VM_DISCOVER) { reply(from, VM_OFFER, 0); return; }
    if (type != VM_AUDIO && type != VM_HELLO && type != VM_BYE && type != VM_SET) return;

    int active = phone_connected();
    int same = from->addr.sin_addr.s_addr == owner.sin_addr.s_addr &&
               from->addr.sin_port == owner.sin_port;
    /* the same phone, restarted: take it back at once */
    if (active && !same && type == VM_HELLO && from->addr.sin_addr.s_addr == owner.sin_addr.s_addr)
        active = 0;
    if (active && !same) {                     /* one phone at a time */
        if (type == VM_HELLO) reply(from, VM_STATUS, VM_BUSY);
        return;
    }
    if (type == VM_BYE) {
        /* stopped on purpose: the next start is not muted */
        if (same) {
            last_seen_tick = 0;
            peak = 0;
            muted = 0;
            extra[VM_KEY_CAMERA] = extra[VM_KEY_TORCH] = 0;
        }
        return;
    }
    if (!active) {                             /* a new session */
        owner = from->addr;
        owner_ip = (LONG)from->addr.sin_addr.s_addr;
        have_seq = 0;
        dsp_reset(&dsp);
        received = missed = 0;
        loss = 0;
        session_start = GetTickCount();
        EnterCriticalSection(&lock);
        for (int i = 0; i < SINKS; i++) jitter[i].count = jitter[i].head = jitter[i].playing = 0;
        phone_name[0] = 0;
        LeaveCriticalSection(&lock);
    }
    DWORD now = GetTickCount();
    last_seen_tick = now ? now : 1;

    if (type == VM_SET) {
        if (len >= VM_HEADER + 2) apply(p[VM_HEADER], p[VM_HEADER + 1]);
        reply(from, VM_STATUS, 0);
        return;
    }
    if (type == VM_HELLO) {
        wchar_t name[VM_NAME_MAX + 1] = { 0 };
        int n = len - VM_HEADER > VM_NAME_MAX ? VM_NAME_MAX : len - VM_HEADER;
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, (char *)p + VM_HEADER, n, name, VM_NAME_MAX);
        EnterCriticalSection(&lock);
        lstrcpynW(phone_name, name, VM_NAME_MAX + 1);
        LeaveCriticalSection(&lock);
        reply(from, VM_STATUS, 0);
        return;
    }

    if (!enabled || muted) { have_seq = 0; return; }
    if (have_seq && !vm_seq_is_new(seq, last_seq)) return;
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
    dsp_process(&dsp, samples, noise_level, boost_level, ambient, voice_filter,
                    output_mode != VM_MODE_MIC);
    static const float gains[] = { 0.5f, 1, 1.5f, 2 };
    float gain = gains[extra[VM_KEY_GAIN]];
    for (int i = 0; gain != 1 && i < VM_SAMPLES; i++) {
        float x = samples[i] * gain;                   /* louder without hard clipping */
        samples[i] = (int16_t)(gain > 1 ? 32000 * tanhf(x / 32000) : x);
    }
    for (int i = 0; i < VM_SAMPLES; i++) {
        int v = samples[i] < 0 ? -samples[i] : samples[i];
        if (v > max) max = v;
    }
    EnterCriticalSection(&lock);
    for (int i = 0; i < SINKS; i++)
        if (sink_wanted(i)) jb_push(&jitter[i], samples, VM_SAMPLES);
    LeaveCriticalSection(&lock);
    peak = max;
}

static CRITICAL_SECTION net_lock;

static unsigned __stdcall net_thread(void *arg) {
    Peer from = { (SOCKET)(UINT_PTR)arg, { 0 }, 0 };
    for (;;) {
        uint8_t p[VM_AUDIO_SIZE + 1];
        int fromlen = sizeof from.addr;
        int len = recvfrom(from.s, (char *)p, sizeof p, 0, (struct sockaddr *)&from.addr, &fromlen);
        if (len == SOCKET_ERROR) { Sleep(10); continue; }
        EnterCriticalSection(&net_lock);
        handle(&from, p, len);
        LeaveCriticalSection(&net_lock);
    }
    return 0;
}

#include "video.h"
#include "usb.h"
#include "ui.h"

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev;
    WSADATA wsa;
    int in_tray = wcsstr(cmd, L"--tray") != NULL;

    CreateMutexW(NULL, TRUE, L"VoXCamSingleInstance");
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
    InitializeCriticalSection(&video_lock);
    InitializeCriticalSection(&record_lock);
    InitializeCriticalSection(&net_lock);
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_port = htons(VM_PORT);
    init_ui(inst);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr)) {
        show_error(L"UDP port 50005 is used by another program.");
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
    output_mode = load_dword(L"Mode", VM_MODE_MIC) % (VM_MODE_BOTH + 1);
    for (int key = VM_KEY_CAMERA; key < VM_KEYS; key++) {
        int v = extra_value[key] ? (int)load_dword(extra_value[key], extra_default[key]) : 0;
        extra[key] = v >= 0 && v <= extra_max[key] ? v : extra_default[key];
    }
    auto_select();
    route_microphone(0);        /* in case the last run ended without giving it back */

    for (int i = 0; i < SINKS; i++)
        _beginthreadex(NULL, 0, audio_thread, (void *)(INT_PTR)i, 0, NULL);
    mirror = load_dword(L"Mirror", 0) != 0;
    turns = load_dword(L"Turns", 0) & 3;
    usb_mode = load_dword(L"Cable", 0) != 0;
    vcam_installed = load_dword(L"VirtualCamera", 0) == VCAM_VERSION;
    if (vcam_installed) vcam_mf_start();
    color = load_dword(L"Color", 0) & 7;
    SOCKET video = listen_tcp(VM_VIDEO_PORT);
    if (video != INVALID_SOCKET)
        _beginthreadex(NULL, 0, video_thread, (void *)(UINT_PTR)video, 0, NULL);
    _beginthreadex(NULL, 0, net_thread, (void *)(UINT_PTR)s, 0, NULL);
    SOCKET cable = listen_tcp(VM_PORT);
    if (cable != INVALID_SOCKET)
        _beginthreadex(NULL, 0, cable_thread, (void *)(UINT_PTR)cable, 0, NULL);
    _beginthreadex(NULL, 0, adb_thread, NULL, 0, NULL);
    return run_ui(inst, in_tray ? SW_HIDE : show);
}
