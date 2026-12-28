/* What VoXCam.exe and the Media Foundation camera (mfcam.c) share. The DLL runs in
   the Windows camera service (another session), so it creates the memory and the
   app only opens it. */
#define VCAM_CLSID_TEXT L"{7B0E6C3A-5D2F-4C8E-9A41-2F6D1B8C4E57}"
#define VCAM_FRONT_TEXT L"{7B0E6C3A-5D2F-4C8E-9A41-2F6D1B8C4E58}"
#define VCAM_FILE       L"\\VoXCam\\frames.bin"      /* under ProgramData */
#define VCAM_MAX_W      3840
#define VCAM_MAX_H      2160

typedef struct {
    LONG width, height;
    DWORD tick;                 /* GetTickCount() of the picture */
    DWORD wanted;               /* GetTickCount() of the camera's last request */
    LONG front;                 /* the lens of the camera being read */
    uint32_t pixels[];          /* top-down BGRX */
} VcamFrame;

#define VCAM_BYTES (sizeof(VcamFrame) + (size_t)VCAM_MAX_W * VCAM_MAX_H * 4)

/* A file both sides map: the camera service runs in another session, where named
   Global\ memory did not reach the app. */
static HANDLE vcam_file_map(void) {
    wchar_t path[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"ProgramData", path, MAX_PATH);
    if (!n || n > MAX_PATH - 32) return NULL;
    wcscat(path, VCAM_FILE);
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    HANDLE map = CreateFileMappingW(file, NULL, PAGE_READWRITE, 0, (DWORD)VCAM_BYTES, NULL);
    CloseHandle(file);
    return map;
}
