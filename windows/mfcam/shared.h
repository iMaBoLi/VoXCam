/* What VoXCam.exe and the Media Foundation camera (mfcam.c) share. The DLL runs in
   the Windows camera service (another session), so it creates the memory and the
   app only opens it. */
#define VCAM_CLSID_TEXT L"{7B0E6C3A-5D2F-4C8E-9A41-2F6D1B8C4E57}"
#define VCAM_FRONT_TEXT L"{7B0E6C3A-5D2F-4C8E-9A41-2F6D1B8C4E58}"
#define VCAM_MEMORY     L"Global\\VoXCamFrames"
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
