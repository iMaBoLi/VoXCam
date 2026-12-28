/* The virtual camera that Telegram, Zoom, browsers, ... see as "VoXCam": the
   DirectShow filter of UnityCapture (vcam/, MIT licence), carried inside the exe,
   installed once as administrator and fed through shared memory.
   Included once by video.h. */
typedef struct {
    DWORD max_size;
    int width, height, stride, format, resize, mirror, timeout;
    uint8_t data[1];
} VcamShared;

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
static void vcam_send(const uint32_t *pixels, int w, int h) {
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
    wchar_t path[2][MAX_PATH + 32], arguments[16 * MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp) || !GetSystemDirectoryW(system, MAX_PATH) ||
        SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, 0, files))
        return 0;
    for (int i = 0; i < 2; i++) {
        swprintf(path[i], MAX_PATH + 32, L"%lsUnityCaptureFilter%d.dll", temp, i ? 64 : 32);
        if (!vcam_extract(101 + i, path[i])) return 0;
    }
    swprintf(cmd, MAX_PATH + 16, L"%ls\\cmd.exe", system);
    swprintf(arguments, 16 * MAX_PATH,
             L"/s /c \"(if not exist \"%ls\\VoXCam\" mkdir \"%ls\\VoXCam\")"
             L" & copy /y \"%ls\" \"%ls\\VoXCam\\\" & copy /y \"%ls\" \"%ls\\VoXCam\\\""
             L" & regsvr32 /s \"%ls\\VoXCam\\UnityCaptureFilter32.dll\" \"/i:UnityCaptureName=VoXCam\""
             L" && regsvr32 /s \"%ls\\VoXCam\\UnityCaptureFilter64.dll\" \"/i:UnityCaptureName=VoXCam\"\"",
             files, files, path[0], files, path[1], files, files, files);
    SHELLEXECUTEINFOW run = { .cbSize = sizeof run, .fMask = SEE_MASK_NOCLOSEPROCESS, .hwnd = owner,
                              .lpVerb = L"runas", .lpFile = cmd, .lpParameters = arguments,
                              .nShow = SW_HIDE };
    DWORD code = 1;
    if (!ShellExecuteExW(&run) || !run.hProcess) return 0;
    if (WaitForSingleObject(run.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(run.hProcess, &code);
    CloseHandle(run.hProcess);
    return code == 0;
}
