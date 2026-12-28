/* Recording and snapshots, in Pictures\VoXCam. A recording is a Motion JPEG AVI.
   Included once by video.h. */
static CRITICAL_SECTION record_lock;    /* guards the file and its index */
static volatile LONG recording;
static FILE *avi;
static uint32_t *avi_index;             /* offset and size of every frame */
static uint32_t avi_frames, avi_bytes, avi_largest;
static int avi_w, avi_h;
static DWORD avi_start;

static int media_path(wchar_t *path, const wchar_t *extension) {
    wchar_t folder[MAX_PATH];
    SYSTEMTIME t;
    if (SHGetFolderPathW(NULL, CSIDL_MYPICTURES, NULL, 0, folder)) return 0;
    wcsncat(folder, L"\\VoXCam", MAX_PATH - wcslen(folder) - 1);
    CreateDirectoryW(folder, NULL);
    GetLocalTime(&t);
    swprintf(path, MAX_PATH + 64, L"%ls\\VoXCam-%04d%02d%02d-%02d%02d%02d-%03d.%ls", folder, t.wYear,
             t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, extension);
    return 1;
}

#define FOURCC_(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

static void avi_header(uint32_t riff_size, uint32_t rate) {   /* rate: frames per 1000 s */
    uint32_t w = (uint32_t)avi_w, h = (uint32_t)avi_h;
    uint32_t head[56] = {
        FOURCC_('R','I','F','F'), riff_size, FOURCC_('A','V','I',' '),
        FOURCC_('L','I','S','T'), 192, FOURCC_('h','d','r','l'),
        FOURCC_('a','v','i','h'), 56,
        (uint32_t)(1000000000ULL / rate), 0, 0, 0x10, avi_frames, 0, 1, avi_largest, w, h, 0, 0, 0, 0,
        FOURCC_('L','I','S','T'), 116, FOURCC_('s','t','r','l'),
        FOURCC_('s','t','r','h'), 56,
        FOURCC_('v','i','d','s'), FOURCC_('M','J','P','G'), 0, 0, 0, 1000, rate, 0, avi_frames,
        avi_largest, 0xFFFFFFFF, 0, 0, w | h << 16,
        FOURCC_('s','t','r','f'), 40,
        40, w, h, 1 | 24 << 16, FOURCC_('M','J','P','G'), w * h * 3, 0, 0, 0, 0,
        FOURCC_('L','I','S','T'), 4 + avi_bytes, FOURCC_('m','o','v','i') };
    fseek(avi, 0, SEEK_SET);
    fwrite(head, 4, 56, avi);
}

static void avi_close(void) {          /* record_lock is held */
    if (!avi) return;
    uint32_t index[2] = { FOURCC_('i','d','x','1'), avi_frames * 16 };
    fwrite(index, 4, 2, avi);
    for (uint32_t i = 0; i < avi_frames; i++) {
        uint32_t entry[4] = { FOURCC_('0','0','d','c'), 0x10, avi_index[2 * i], avi_index[2 * i + 1] };
        fwrite(entry, 4, 4, avi);
    }
    DWORD ms = GetTickCount() - avi_start;
    uint32_t rate = ms && avi_frames > 1 ? (uint32_t)((uint64_t)avi_frames * 1000000 / ms) : 30000;
    avi_header(216 + avi_bytes + 8 + avi_frames * 16, rate ? rate : 30000);
    fclose(avi);
    avi = NULL;
    free(avi_index);
    avi_index = NULL;
}

static void record_stop(void) {
    EnterCriticalSection(&record_lock);
    avi_close();
    LeaveCriticalSection(&record_lock);
}

/* jpeg: the frame as received, or NULL to encode the changed pixels. */
static void record_frame(uint32_t *pixels, int w, int h, const uint8_t *jpeg, int size) {
    IStream *stream = NULL;
    HGLOBAL memory = NULL;
    if (!recording) return;
    if (!jpeg) {
        GpBitmap *bitmap = NULL;
        STATSTG stat;
        if (FAILED(CreateStreamOnHGlobal(NULL, TRUE, &stream))) return;
        size = 0;
        if (!GdipCreateBitmapFromScan0(w, h, w * 4, PixelFormat32bppRGB, (BYTE *)pixels, &bitmap)) {
            if (!GdipSaveImageToStream((GpImage *)bitmap, stream, &jpeg_encoder, NULL) &&
                SUCCEEDED(IStream_Stat(stream, &stat, STATFLAG_NONAME)) &&
                SUCCEEDED(GetHGlobalFromStream(stream, &memory))) {
                size = (int)stat.cbSize.LowPart;
                jpeg = GlobalLock(memory);
            }
            GdipDisposeImage((GpImage *)bitmap);
        }
    }
    EnterCriticalSection(&record_lock);
    /* a new size needs a new file; AVI files stay below 2 GB */
    if (avi && (w != avi_w || h != avi_h || avi_bytes > 1800u * 1024 * 1024)) avi_close();
    if (recording && jpeg && size) {
        wchar_t path[MAX_PATH + 64];
        if (!avi && media_path(path, L"avi") && (avi = _wfopen(path, L"wb"))) {
            avi_w = w;
            avi_h = h;
            avi_frames = avi_bytes = avi_largest = 0;
            avi_start = GetTickCount();
            avi_header(0, 30000);
        }
        uint32_t *grown = avi ? realloc(avi_index, (avi_frames + 1) * 8) : NULL;
        if (grown) {
            uint32_t chunk[2] = { FOURCC_('0','0','d','c'), (uint32_t)size };
            avi_index = grown;
            avi_index[2 * avi_frames] = 4 + avi_bytes;
            avi_index[2 * avi_frames + 1] = (uint32_t)size;
            avi_frames++;
            fwrite(chunk, 4, 2, avi);
            fwrite(jpeg, 1, (size_t)size, avi);
            if (size & 1) fputc(0, avi);
            avi_bytes += 8 + (uint32_t)size + (size & 1);
            if ((uint32_t)size > avi_largest) avi_largest = (uint32_t)size;
        }
    }
    LeaveCriticalSection(&record_lock);
    if (memory) GlobalUnlock(memory);
    if (stream) IStream_Release(stream);
}
