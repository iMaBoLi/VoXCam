/* The virtual cameras named "VoXCam", carried inside the exe, installed once as
   administrator and fed through shared memory:
   - the DirectShow filter of UnityCapture (vcam/, MIT licence): Telegram, Zoom, ...
   - on Windows 11 also a Media Foundation camera (mfcam/), which the Windows
     Camera app needs.
   Included once by video.h. */
#include "mfcam/shared.h"
#define VCAM_VERSION 5          /* raise to make the app install again */
typedef struct {
    DWORD max_size;
    int width, height, stride, format, resize, mirror, timeout;
    uint8_t data[1];
} VcamShared;

static volatile DWORD dshow_read, mf_read;    /* when each camera was last read */
static HANDLE vcam_mutex, vcam_want, vcam_sent, vcam_map;
static VcamShared *vcam;

/* The objects exist once an app has opened the camera. */
static int vcam_open(void) {
    if (vcam) return 1;
    if (!vcam_mutex) vcam_mutex = OpenMutexA(SYNCHRONIZE, FALSE, "UnityCapture_Mutx");
    if (!vcam_mutex) return 0;
    if (!vcam_want) vcam_want = CreateEventA(NULL, FALSE, FALSE, "UnityCapture_Want");
    if (!vcam_sent) vcam_sent = OpenEventA(EVENT_MODIFY_STATE, FALSE, "UnityCapture_Sent");
    if (!vcam_map) vcam_map = OpenFileMappingA(FILE_MAP_WRITE, FALSE, "UnityCapture_Data");
    if (vcam_map) vcam = MapViewOfFile(vcam_map, FILE_MAP_WRITE, 0, 0, 0);
    return vcam_want && vcam_sent && vcam;
}

/* pixels: top-down BGRX. The filter wants bottom-up RGBA. A portrait picture is
   put between black bars, so that it is not stretched. */
static void vcam_send_dshow(const uint32_t *pixels, int w, int h) {
    if (!vcam_open()) return;
    int cw = w, ch = h, pw = w, ph = h;
    if (h > w) {
        cw = h & ~1;
        ch = (h * 9 / 16) & ~1;
        ph = ch;
        pw = w * ch / h;
    }
    size_t size = (size_t)cw * ch * 4;
    if (WaitForSingleObject(vcam_mutex, 100) != WAIT_OBJECT_0) return;
    if (size && size <= vcam->max_size) {
        int left = (cw - pw) / 2;
        uint32_t *out = (uint32_t *)vcam->data;
        vcam->width = cw;
        vcam->height = ch;
        vcam->stride = cw;
        vcam->format = 0;           /* 8 bits per channel */
        vcam->resize = 1;           /* to whatever size the app asked for */
        vcam->mirror = 0;
        vcam->timeout = 1000;
        for (int y = 0; y < ch; y++) {
            uint32_t *row = out + (size_t)(ch - 1 - y) * cw;
            const uint32_t *from = pixels + (size_t)(y * h / ph) * w;
            if (pw != cw) memset(row, 0, (size_t)cw * 4);
            for (int x = 0; x < pw; x++) {
                uint32_t c = from[pw == w ? x : x * w / pw];
                row[left + x] = 0xFF000000 | (c & 0x0000FF00) | ((c >> 16) & 255) | (c & 255) << 16;
            }
        }
    }
    ReleaseMutex(vcam_mutex);
    SetEvent(vcam_sent);
}

static HANDLE mf_mapping;
static VcamFrame *mf_frame;

/* The memory exists while an app uses the Media Foundation camera. */
static int vcam_open_mf(void) {
    if (!mf_frame) {
        if (!mf_mapping) mf_mapping = vcam_file_map();
        if (mf_mapping) mf_frame = MapViewOfFile(mf_mapping, FILE_MAP_WRITE, 0, 0, 0);
    }
    return mf_frame != NULL;
}

/* True while an app is reading either camera. */
static int vcam_wanted(int *front) {
    DWORD now = GetTickCount();
    if (vcam_open() && WaitForSingleObject(vcam_want, 0) == WAIT_OBJECT_0) dshow_read = now | 1;
    if (vcam_open_mf() && now - mf_frame->wanted < 2000) {
        *front = mf_frame->front != 0;
        mf_read = now | 1;
    }
    return (dshow_read && now - dshow_read < 2000) || (mf_read && now - mf_read < 2000);
}

static void vcam_send_mf(const uint32_t *pixels, int w, int h) {
    if (!vcam_open_mf()) return;
    if ((size_t)w * h > (size_t)VCAM_MAX_W * VCAM_MAX_H) return;
    memcpy(mf_frame->pixels, pixels, (size_t)w * h * 4);
    mf_frame->width = w;
    mf_frame->height = h;
    mf_frame->tick = GetTickCount();
}

/* pixels: top-down BGRX. */
static void vcam_send(const uint32_t *pixels, int w, int h) {
    /* nothing is converted or copied for a camera nobody has open */
    DWORD now = GetTickCount();
    if (dshow_read && now - dshow_read < 2000) vcam_send_dshow(pixels, w, h);
    if (mf_read && now - mf_read < 2000) vcam_send_mf(pixels, w, h);
}

/* Asks Windows 11 to show the camera while this program runs; does nothing on
   Windows 10, where the function does not exist. */
static unsigned __stdcall vcam_mf_thread(void *arg) {
    typedef HRESULT (WINAPI *Startup)(ULONG, DWORD);
    typedef HRESULT (WINAPI *Create)(int, int, int, LPCWSTR, LPCWSTR, const GUID *, ULONG, void **);
    HMODULE platform = LoadLibraryW(L"mfplat.dll"), sensors = LoadLibraryW(L"mfsensorgroup.dll");
    Startup startup = platform ? (Startup)(void *)GetProcAddress(platform, "MFStartup") : NULL;
    Create create = sensors ? (Create)(void *)GetProcAddress(sensors, "MFCreateVirtualCamera") : NULL;
    void **camera = NULL, **front = NULL;
    (void)arg;
    if (!startup || !create) return 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    /* software camera, for this session and this user */
    if (FAILED(startup(0x00020070, 0)) ||
        FAILED(create(0, 0, 0, L"VoXCam", VCAM_CLSID_TEXT, NULL, 0, (void **)&camera)) || !camera)
        return 0;
    /* IMFVirtualCamera::Start is entry 36: IUnknown, IMFAttributes, three methods */
    typedef HRESULT (STDMETHODCALLTYPE *Start)(void *, void *);
    if (SUCCEEDED(create(0, 0, 0, L"VoXCam Front", VCAM_FRONT_TEXT, NULL, 0, (void **)&front)) && front)
        ((Start)(*(void ***)front)[36])(front, NULL);
    if (SUCCEEDED(((Start)(*(void ***)camera)[36])(camera, NULL)))
        Sleep(INFINITE);        /* the camera goes away with the program */
    return 0;
}

static void vcam_mf_start(void) {
    static HANDLE thread;
    if (thread && WaitForSingleObject(thread, 0) == WAIT_TIMEOUT) return;
    if (thread) CloseHandle(thread);
    thread = (HANDLE)_beginthreadex(NULL, 0, vcam_mf_thread, NULL, 0, NULL);
}

/* Writes a DLL carried in the exe to a file. */
static int vcam_extract(int id, const wchar_t *path) {
    HRSRC found = FindResourceW(NULL, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL loaded = found ? LoadResource(NULL, found) : NULL;
    if (!loaded) return 0;
    FILE *f = _wfopen(path, L"wb");
    if (!f) return 0;
    DWORD size = SizeofResource(NULL, found);
    int ok = fwrite(LockResource(loaded), 1, size, f) == size;
    return !fclose(f) && ok;
}

/* Copies the filter to Program Files and registers it; Windows asks for permission
   once. Returns 1 on success. */
static int vcam_install(HWND owner) {
    wchar_t temp[MAX_PATH], files[MAX_PATH], system[MAX_PATH], cmd[MAX_PATH + 16];
    wchar_t path[3][MAX_PATH + 32], arguments[16 * MAX_PATH];
    wchar_t data[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp) || !GetSystemDirectoryW(system, MAX_PATH) ||
        SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, 0, files) ||
        SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, data))
        return 0;
    static const wchar_t *const names[] = {
        L"UnityCaptureFilter32.dll", L"UnityCaptureFilter64.dll", L"VoXCamMF5.dll" };
    for (int i = 0; i < 3; i++) {
        swprintf(path[i], MAX_PATH + 32, L"%ls%ls", temp, names[i]);
        if (!vcam_extract(101 + i, path[i])) return 0;
    }
    swprintf(cmd, MAX_PATH + 16, L"%ls\\cmd.exe", system);
    swprintf(arguments, 16 * MAX_PATH,
             L"/s /c \"(if not exist \"%ls\\VoXCam\" mkdir \"%ls\\VoXCam\")"
             L" & copy /y \"%ls\" \"%ls\\VoXCam\\\" & copy /y \"%ls\" \"%ls\\VoXCam\\\""
             L" & copy /y \"%ls\" \"%ls\\VoXCam\\\""
             L" & (if not exist \"%ls\\VoXCam\" mkdir \"%ls\\VoXCam\")"
             L" & icacls \"%ls\\VoXCam\" /grant \"*S-1-1-0:(OI)(CI)M\""
             L" & regsvr32 /s \"%ls\\VoXCam\\UnityCaptureFilter32.dll\" \"/i:UnityCaptureName=VoXCam\""
             L" && regsvr32 /s \"%ls\\VoXCam\\UnityCaptureFilter64.dll\" \"/i:UnityCaptureName=VoXCam\""
             L" && regsvr32 /s \"%ls\\VoXCam\\VoXCamMF5.dll\"\"",
             files, files, path[0], files, path[1], files, path[2], files, data, data, data,
             files, files, files);
    SHELLEXECUTEINFOW run = { .cbSize = sizeof run, .fMask = SEE_MASK_NOCLOSEPROCESS, .hwnd = owner,
                              .lpVerb = L"runas", .lpFile = cmd, .lpParameters = arguments,
                              .nShow = SW_HIDE };
    DWORD code = 1;
    if (!ShellExecuteExW(&run) || !run.hProcess) return 0;
    if (WaitForSingleObject(run.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(run.hProcess, &code);
    CloseHandle(run.hProcess);
    return code == 0;
}
