/* VoXCamMF.dll: the "VoXCam" camera of Windows 11 (MFCreateVirtualCamera). The
   camera service loads it, asks the activation object for a media source with one
   video stream, and pulls NV12 pictures from it. The pictures come from VoXCam.exe
   through shared memory (shared.h). */
#define COBJMACROS
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <sddl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>
#include "shared.h"

DEFINE_GUID(CLSID_Camera, 0x7b0e6c3a, 0x5d2f, 0x4c8e, 0x9a, 0x41, 0x2f, 0x6d, 0x1b, 0x8c, 0x4e, 0x57);
DEFINE_GUID(IID_Stream2, 0xc5bc37d6, 0x75c7, 0x46a1, 0xa1, 0x32, 0x81, 0xb5, 0xf7, 0x23, 0xc2, 0x0f);
DEFINE_GUID(IID_Control, 0x28f54685, 0x06fd, 0x11d2, 0xb2, 0x7a, 0x00, 0xa0, 0xc9, 0x22, 0x31, 0x96);
DEFINE_GUID(STREAM_CATEGORY, 0x2939e7b8, 0xa62e, 0x4579, 0xb6, 0x74, 0xd4, 0x07, 0x3d, 0xfa, 0xbb, 0xba);
DEFINE_GUID(STREAM_ID, 0x11bd5120, 0xd124, 0x446b, 0x88, 0xe6, 0x17, 0x06, 0x02, 0x57, 0xff, 0xf9);
DEFINE_GUID(STREAM_SHARED, 0x1cb378e9, 0xb279, 0x41d4, 0xaf, 0x97, 0x34, 0xa2, 0x43, 0xe6, 0x83, 0x20);
DEFINE_GUID(STREAM_SOURCES, 0x17145fd1, 0x1b2b, 0x423c, 0x80, 0x01, 0x2b, 0x68, 0x33, 0xed, 0x35, 0x88);
DEFINE_GUID(CAPTURE_PIN, 0xfb6c4281, 0x0353, 0x11d1, 0x90, 0x5f, 0x00, 0x00, 0xc0, 0xcc, 0x16, 0xba);

DEFINE_GUID(PROFILES, 0x36ebdc44, 0xb12c, 0x441b, 0x89, 0xf4, 0x08, 0xb2, 0xf4, 0x1a, 0x9c, 0xfc);
DEFINE_GUID(PROFILE_LEGACY, 0xb4894d81, 0x62b7, 0x4eec, 0x87, 0x40, 0x80, 0x65, 0x8c, 0x4a, 0x9d, 0x3e);

DEFINE_GUID(CLSID_Front, 0x7b0e6c3a, 0x5d2f, 0x4c8e, 0x9a, 0x41, 0x2f, 0x6d, 0x1b, 0x8c, 0x4e, 0x58);

static const struct { UINT32 w, h, fps; } sizes[] = {
    { 1280, 720, 30 }, { 1920, 1080, 30 }, { 640, 360, 30 }, { 1280, 720, 60 }, { 1920, 1080, 60 },
    { 1280, 720, 120 }, { 1920, 1080, 120 }, { 2560, 1440, 30 }, { 3840, 2160, 30 } };
#define SIZES (sizeof sizes / sizeof *sizes)

static HINSTANCE instance;
static volatile LONG objects;

/* IKsControl: declared here; the camera has no properties of its own. */
typedef struct Control Control;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(Control *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(Control *);
    ULONG (STDMETHODCALLTYPE *Release)(Control *);
    HRESULT (STDMETHODCALLTYPE *KsProperty)(Control *, void *, ULONG, void *, ULONG, ULONG *);
    HRESULT (STDMETHODCALLTYPE *KsMethod)(Control *, void *, ULONG, void *, ULONG, ULONG *);
    HRESULT (STDMETHODCALLTYPE *KsEvent)(Control *, void *, ULONG, void *, ULONG, ULONG *);
} ControlVtbl;
struct Control { const ControlVtbl *v; };

/* IMFSampleAllocatorControl (not in MinGW's headers): the camera service hands over
   the allocator whose pictures its recorder can use. */
DEFINE_GUID(IID_AllocatorControl, 0xda62b958, 0x3a38, 0x4a97, 0xbd, 0x27, 0x14, 0x9c, 0x64, 0x0c, 0x07, 0x71);
typedef struct Allocation Allocation;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(Allocation *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(Allocation *);
    ULONG (STDMETHODCALLTYPE *Release)(Allocation *);
    HRESULT (STDMETHODCALLTYPE *SetDefaultAllocator)(Allocation *, DWORD, IUnknown *);
    HRESULT (STDMETHODCALLTYPE *GetAllocatorUsage)(Allocation *, DWORD, DWORD *, int *);
} AllocationVtbl;
struct Allocation { const AllocationVtbl *v; };

/* Which interfaces were asked for and are missing: ProgramData\VoXCam\log.txt */
static void log_missing(const char *where, REFIID i) {
    char path[MAX_PATH + 32], line[96];
    DWORD n = GetEnvironmentVariableA("ProgramData", path, MAX_PATH), done;
    if (!n || n >= MAX_PATH) return;
    strcat(path, "\\VoXCam\\log.txt");
    HANDLE f = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    int length = snprintf(line, sizeof line,
                          "%s {%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\r\n", where,
                          (unsigned long)i->Data1, i->Data2, i->Data3, i->Data4[0], i->Data4[1], i->Data4[2],
                          i->Data4[3], i->Data4[4], i->Data4[5], i->Data4[6], i->Data4[7]);
    if (GetFileSize(f, NULL) < 65536) WriteFile(f, line, (DWORD)length, &done, NULL);
    CloseHandle(f);
}

/* IMFMediaStream2 = IMFMediaStream and two methods. */
typedef struct {
    IMFMediaStreamVtbl base;
    HRESULT (STDMETHODCALLTYPE *SetStreamState)(IMFMediaStream *, int);
    HRESULT (STDMETHODCALLTYPE *GetStreamState)(IMFMediaStream *, int *);
} Stream2Vtbl;
enum { STOPPED, PAUSED, RUNNING };      /* MF_STREAM_STATE */

typedef struct {
    IMFMediaSourceEx source;            /* first: the object's identity */
    IMFGetService service;
    Control control;
    Allocation allocation;
    IMFVideoSampleAllocator *allocator;
    int allocating;                     /* the allocator is initialized */
    IMFMediaStream stream;
    volatile LONG refs;
    CRITICAL_SECTION lock;
    IMFMediaEventQueue *events, *stream_events;
    IMFAttributes *attributes, *stream_attributes;
    IMFPresentationDescriptor *presentation;
    IMFStreamDescriptor *descriptor;
    int shut, state, announced, front;
    UINT32 width, height, fps;
    LONGLONG due;                       /* when the next picture is wanted */
    HANDLE mapping;
    VcamFrame *frame;
    uint32_t *picture;                  /* a steady copy of the shared one */
} Camera;

#define FROM(p, member) ((Camera *)((char *)(p) - offsetof(Camera, member)))

/* ------------------------------------------------------------ the pictures */

static void open_memory(Camera *c) {
    if (!c->mapping) c->mapping = vcam_file_map();
    if (c->mapping) c->frame = MapViewOfFile(c->mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0);
}

/* Fills an NV12 picture of the chosen size: the phone's picture scaled to fit,
   black around it; all black when nothing arrives. */
static void draw(Camera *c, BYTE *to, LONG pitch) {
    int w = c->width, h = c->height, sw = 0, sh = 0;
    if (!c->frame) open_memory(c);
    VcamFrame *f = c->frame;
    if (f) {
        f->front = c->front;
        f->wanted = GetTickCount();
    }
    if (f && c->picture && GetTickCount() - f->tick < 2000) {
        sw = f->width;
        sh = f->height;
        if (sw > 0 && sh > 0 && (size_t)sw * sh <= (size_t)VCAM_MAX_W * VCAM_MAX_H)
            memcpy(c->picture, f->pixels, (size_t)sw * sh * 4);
        else
            sw = sh = 0;
        /* a torn picture is rare and gone 33 ms later; only the size must be sound */
    }
    int pw = 0, ph = 0;
    if (sw) {
        pw = w;
        ph = (int)((long long)sh * w / sw);
        if (ph > h) { ph = h; pw = (int)((long long)sw * h / sh); }
        pw &= ~1;
        ph &= ~1;
    }
    int left = ((w - pw) / 2) & ~1, top = ((h - ph) / 2) & ~1;
    BYTE *uv = to + (ptrdiff_t)pitch * h;
    for (int y = 0; y < h; y++) memset(to + (ptrdiff_t)pitch * y, 16, w);
    for (int y = 0; y < h / 2; y++) memset(uv + (ptrdiff_t)pitch * y, 128, w);
    for (int y = 0; y < ph; y++) {
        const uint32_t *from = c->picture + (size_t)(y * sh / ph) * sw;
        BYTE *luma = to + (ptrdiff_t)pitch * (top + y) + left;
        BYTE *chroma = uv + (ptrdiff_t)pitch * ((top + y) / 2) + left;
        for (int x = 0; x < pw; x++) {
            uint32_t p = from[x * sw / pw];
            int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            luma[x] = (BYTE)(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            if (!(y & 1) && !(x & 1)) {
                chroma[x] = (BYTE)(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                chroma[x + 1] = (BYTE)(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
            }
        }
    }
}

static HRESULT make_sample(Camera *c, IUnknown *token, IMFSample **out) {
    IMFSample *sample = NULL;
    IMFMediaBuffer *buffer = NULL;
    IMF2DBuffer *flat = NULL;
    BYTE *data;
    LONG pitch;
    DWORD length = 0;
    HRESULT hr = S_OK;
    if (c->allocating && SUCCEEDED(IMFVideoSampleAllocator_AllocateSample(c->allocator, &sample))) {
        hr = IMFSample_GetBufferByIndex(sample, 0, &buffer);
    } else {
        hr = MFCreate2DMediaBuffer(c->width, c->height, MFVideoFormat_NV12.Data1, FALSE, &buffer);
    }
    if (SUCCEEDED(hr)) hr = IMFMediaBuffer_QueryInterface(buffer, &IID_IMF2DBuffer, (void **)&flat);
    if (SUCCEEDED(hr)) hr = IMF2DBuffer_Lock2D(flat, &data, &pitch);
    if (SUCCEEDED(hr)) {
        draw(c, data, pitch);
        IMF2DBuffer_Unlock2D(flat);
        hr = IMF2DBuffer_GetContiguousLength(flat, &length);
    }
    if (SUCCEEDED(hr)) hr = IMFMediaBuffer_SetCurrentLength(buffer, length);
    if (SUCCEEDED(hr) && !sample) {
        hr = MFCreateSample(&sample);
        if (SUCCEEDED(hr)) hr = IMFSample_AddBuffer(sample, buffer);
    }
    if (SUCCEEDED(hr)) {
        IMFSample_SetSampleTime(sample, MFGetSystemTime());
        IMFSample_SetSampleDuration(sample, 10000000 / c->fps);
        if (token) IMFSample_SetUnknown(sample, &MFSampleExtension_Token, token);
        else IMFSample_DeleteItem(sample, &MFSampleExtension_Token);   /* a reused sample */
        *out = sample;
    } else if (sample) {
        IMFSample_Release(sample);
    }
    if (flat) IMF2DBuffer_Release(flat);
    if (buffer) IMFMediaBuffer_Release(buffer);
    return hr;
}

/* ------------------------------------------------------- the source object */

static HRESULT camera_query(Camera *c, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMFMediaEventGenerator) ||
        IsEqualIID(iid, &IID_IMFMediaSource) || IsEqualIID(iid, &IID_IMFMediaSourceEx))
        *out = &c->source;
    else if (IsEqualIID(iid, &IID_IMFGetService)) *out = &c->service;
    else if (IsEqualIID(iid, &IID_Control)) *out = &c->control;
    else if (IsEqualIID(iid, &IID_AllocatorControl)) *out = &c->allocation;
    else { log_missing("source", iid); *out = NULL; return E_NOINTERFACE; }
    InterlockedIncrement(&c->refs);
    return S_OK;
}

static ULONG camera_add(Camera *c) { return InterlockedIncrement(&c->refs); }

static ULONG camera_drop(Camera *c) {
    LONG left = InterlockedDecrement(&c->refs);
    if (left) return left;
    if (c->events) IMFMediaEventQueue_Release(c->events);
    if (c->stream_events) IMFMediaEventQueue_Release(c->stream_events);
    if (c->presentation) IMFPresentationDescriptor_Release(c->presentation);
    if (c->descriptor) IMFStreamDescriptor_Release(c->descriptor);
    if (c->attributes) IMFAttributes_Release(c->attributes);
    if (c->stream_attributes) IMFAttributes_Release(c->stream_attributes);
    if (c->allocator) IMFVideoSampleAllocator_Release(c->allocator);
    if (c->frame) UnmapViewOfFile(c->frame);
    if (c->mapping) CloseHandle(c->mapping);
    free(c->picture);
    DeleteCriticalSection(&c->lock);
    free(c);
    InterlockedDecrement(&objects);
    return 0;
}

/* The event queue of the source or the stream, with a reference; NULL after Shutdown. */
static IMFMediaEventQueue *queue_of(Camera *c, int stream) {
    EnterCriticalSection(&c->lock);
    IMFMediaEventQueue *q = c->shut ? NULL : stream ? c->stream_events : c->events;
    if (q) IMFMediaEventQueue_AddRef(q);
    LeaveCriticalSection(&c->lock);
    return q;
}

#define WITH_QUEUE(c, stream, call) do {                      \
        IMFMediaEventQueue *q = queue_of(c, stream);          \
        if (!q) return MF_E_SHUTDOWN;                         \
        HRESULT hr = call;                                    \
        IMFMediaEventQueue_Release(q);                        \
        return hr;                                            \
    } while (0)

#define SELF FROM(This, source)
static HRESULT STDMETHODCALLTYPE source_query(IMFMediaSourceEx *This, REFIID iid, void **out) { return camera_query(SELF, iid, out); }
static ULONG STDMETHODCALLTYPE source_add(IMFMediaSourceEx *This) { return camera_add(SELF); }
static ULONG STDMETHODCALLTYPE source_release(IMFMediaSourceEx *This) { return camera_drop(SELF); }

static HRESULT STDMETHODCALLTYPE source_get_event(IMFMediaSourceEx *This, DWORD flags, IMFMediaEvent **e) {
    WITH_QUEUE(SELF, 0, IMFMediaEventQueue_GetEvent(q, flags, e));
}
static HRESULT STDMETHODCALLTYPE source_begin(IMFMediaSourceEx *This, IMFAsyncCallback *cb, IUnknown *state) {
    WITH_QUEUE(SELF, 0, IMFMediaEventQueue_BeginGetEvent(q, cb, state));
}
static HRESULT STDMETHODCALLTYPE source_end(IMFMediaSourceEx *This, IMFAsyncResult *r, IMFMediaEvent **e) {
    WITH_QUEUE(SELF, 0, IMFMediaEventQueue_EndGetEvent(q, r, e));
}
static HRESULT STDMETHODCALLTYPE source_queue(IMFMediaSourceEx *This, MediaEventType type, REFGUID ext,
                                              HRESULT status, const PROPVARIANT *value) {
    WITH_QUEUE(SELF, 0, IMFMediaEventQueue_QueueEventParamVar(q, type, ext, status, value));
}

static HRESULT STDMETHODCALLTYPE source_characteristics(IMFMediaSourceEx *This, DWORD *out) {
    if (!out) return E_POINTER;
    *out = MFMEDIASOURCE_IS_LIVE;
    return SELF->shut ? MF_E_SHUTDOWN : S_OK;
}

static HRESULT STDMETHODCALLTYPE source_presentation(IMFMediaSourceEx *This, IMFPresentationDescriptor **out) {
    Camera *c = SELF;
    if (!out) return E_POINTER;
    EnterCriticalSection(&c->lock);
    HRESULT hr = c->shut ? MF_E_SHUTDOWN : IMFPresentationDescriptor_Clone(c->presentation, out);
    LeaveCriticalSection(&c->lock);
    return hr;
}

static HRESULT STDMETHODCALLTYPE source_start(IMFMediaSourceEx *This, IMFPresentationDescriptor *pd,
                                              const GUID *format, const PROPVARIANT *position) {
    Camera *c = SELF;
    BOOL selected = FALSE;
    IMFStreamDescriptor *sd = NULL;
    IMFMediaTypeHandler *handler = NULL;
    IMFMediaType *type = NULL;
    PROPVARIANT time;
    (void)position;
    if (!pd) return E_INVALIDARG;
    if (format && !IsEqualGUID(format, &GUID_NULL)) return MF_E_UNSUPPORTED_TIME_FORMAT;
    EnterCriticalSection(&c->lock);
    HRESULT hr = c->shut ? MF_E_SHUTDOWN
                         : IMFPresentationDescriptor_GetStreamDescriptorByIndex(pd, 0, &selected, &sd);
    if (SUCCEEDED(hr) && selected) {
        if (SUCCEEDED(IMFStreamDescriptor_GetMediaTypeHandler(sd, &handler)) &&
            SUCCEEDED(IMFMediaTypeHandler_GetCurrentMediaType(handler, &type))) {
            UINT64 size = 0;
            if (SUCCEEDED(IMFMediaType_GetUINT64(type, &MF_MT_FRAME_SIZE, &size))) {
                c->width = (UINT32)(size >> 32);
                c->height = (UINT32)size;
            }
            if (SUCCEEDED(IMFMediaType_GetUINT64(type, &MF_MT_FRAME_RATE, &size)) && (UINT32)size && (size >> 32) / (UINT32)size)
                c->fps = (UINT32)((size >> 32) / (UINT32)size);
        }
        IMFPresentationDescriptor_SelectStream(c->presentation, 0);
        if (c->allocator && type) {
            IMFVideoSampleAllocator_UninitializeSampleAllocator(c->allocator);
            c->allocating = SUCCEEDED(IMFVideoSampleAllocator_InitializeSampleAllocator(c->allocator, 10, type));
        }
        IMFMediaEventQueue_QueueEventParamUnk(c->events, c->announced ? MEUpdatedStream : MENewStream,
                                              &GUID_NULL, S_OK, (IUnknown *)&c->stream);
        c->announced = 1;
        c->state = RUNNING;
        c->due = 0;
    }
    if (SUCCEEDED(hr)) {
        PropVariantInit(&time);
        time.vt = VT_I8;
        time.hVal.QuadPart = MFGetSystemTime();
        IMFMediaEventQueue_QueueEventParamVar(c->events, MESourceStarted, &GUID_NULL, S_OK, &time);
        if (selected)
            IMFMediaEventQueue_QueueEventParamVar(c->stream_events, MEStreamStarted, &GUID_NULL, S_OK, &time);
    }
    if (type) IMFMediaType_Release(type);
    if (handler) IMFMediaTypeHandler_Release(handler);
    if (sd) IMFStreamDescriptor_Release(sd);
    LeaveCriticalSection(&c->lock);
    return hr;
}

static HRESULT STDMETHODCALLTYPE source_stop(IMFMediaSourceEx *This) {
    Camera *c = SELF;
    EnterCriticalSection(&c->lock);
    HRESULT hr = c->shut ? MF_E_SHUTDOWN : S_OK;
    if (SUCCEEDED(hr)) {
        c->state = STOPPED;
        if (c->allocator) IMFVideoSampleAllocator_UninitializeSampleAllocator(c->allocator);
        c->allocating = 0;
        IMFMediaEventQueue_QueueEventParamVar(c->stream_events, MEStreamStopped, &GUID_NULL, S_OK, NULL);
        IMFMediaEventQueue_QueueEventParamVar(c->events, MESourceStopped, &GUID_NULL, S_OK, NULL);
    }
    LeaveCriticalSection(&c->lock);
    return hr;
}

static HRESULT STDMETHODCALLTYPE source_pause(IMFMediaSourceEx *This) {
    (void)This;
    return MF_E_INVALID_STATE_TRANSITION;      /* a live source */
}

static HRESULT STDMETHODCALLTYPE source_shutdown(IMFMediaSourceEx *This) {
    Camera *c = SELF;
    EnterCriticalSection(&c->lock);
    if (!c->shut) {
        c->shut = 1;
        c->state = STOPPED;
        IMFMediaEventQueue_Shutdown(c->events);
        IMFMediaEventQueue_Shutdown(c->stream_events);
    }
    LeaveCriticalSection(&c->lock);
    return S_OK;
}

static HRESULT give(IMFAttributes *a, IMFAttributes **out) {
    if (!out) return E_POINTER;
    IMFAttributes_AddRef(a);
    *out = a;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE source_attributes(IMFMediaSourceEx *This, IMFAttributes **out) {
    return give(SELF->attributes, out);
}
static HRESULT STDMETHODCALLTYPE source_stream_attributes(IMFMediaSourceEx *This, DWORD id, IMFAttributes **out) {
    return id ? MF_E_INVALIDSTREAMNUMBER : give(SELF->stream_attributes, out);
}
static HRESULT STDMETHODCALLTYPE source_d3d(IMFMediaSourceEx *This, IUnknown *manager) {
    Camera *c = FROM(This, source);
    EnterCriticalSection(&c->lock);
    HRESULT hr = c->allocator && manager
                     ? IMFVideoSampleAllocator_SetDirectXManager(c->allocator, manager) : S_OK;
    LeaveCriticalSection(&c->lock);
    return hr;
}

static IMFMediaSourceExVtbl source_vtbl = {
    source_query, source_add, source_release, source_get_event, source_begin, source_end, source_queue,
    source_characteristics, source_presentation, source_start, source_stop, source_pause, source_shutdown,
    source_attributes, source_stream_attributes, source_d3d,
};
#undef SELF

#define SELF FROM(This, service)
static HRESULT STDMETHODCALLTYPE service_query(IMFGetService *This, REFIID iid, void **out) { return camera_query(SELF, iid, out); }
static ULONG STDMETHODCALLTYPE service_add(IMFGetService *This) { return camera_add(SELF); }
static ULONG STDMETHODCALLTYPE service_release(IMFGetService *This) { return camera_drop(SELF); }
static HRESULT STDMETHODCALLTYPE service_get(IMFGetService *This, REFGUID service, REFIID iid, void **out) {
    (void)This;
    log_missing("service", service);
    log_missing("service-iid", iid);
    *out = NULL;
    return MF_E_UNSUPPORTED_SERVICE;
}
static IMFGetServiceVtbl service_vtbl = { service_query, service_add, service_release, service_get };
#undef SELF

#define SELF FROM(This, control)
static HRESULT STDMETHODCALLTYPE control_query(Control *This, REFIID iid, void **out) { return camera_query(SELF, iid, out); }
static ULONG STDMETHODCALLTYPE control_add(Control *This) { return camera_add(SELF); }
static ULONG STDMETHODCALLTYPE control_release(Control *This) { return camera_drop(SELF); }
static HRESULT STDMETHODCALLTYPE control_none(Control *This, void *p, ULONG n, void *data, ULONG size, ULONG *got) {
    (void)This; (void)p; (void)n; (void)data; (void)size;
    if (got) *got = 0;
    return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
}
static const ControlVtbl control_vtbl = { control_query, control_add, control_release,
                                          control_none, control_none, control_none };
#undef SELF

#define SELF FROM(This, allocation)
static HRESULT STDMETHODCALLTYPE alloc_query(Allocation *This, REFIID iid, void **out) { return camera_query(SELF, iid, out); }
static ULONG STDMETHODCALLTYPE alloc_add(Allocation *This) { return camera_add(SELF); }
static ULONG STDMETHODCALLTYPE alloc_release(Allocation *This) { return camera_drop(SELF); }
static HRESULT STDMETHODCALLTYPE alloc_set(Allocation *This, DWORD id, IUnknown *allocator) {
    Camera *c = SELF;
    if (id) return MF_E_INVALIDSTREAMNUMBER;
    if (!allocator) return E_POINTER;
    EnterCriticalSection(&c->lock);
    if (c->allocator) IMFVideoSampleAllocator_Release(c->allocator);
    c->allocator = NULL;
    c->allocating = 0;
    HRESULT hr = IUnknown_QueryInterface(allocator, &IID_IMFVideoSampleAllocator, (void **)&c->allocator);
    LeaveCriticalSection(&c->lock);
    return hr;
}
static HRESULT STDMETHODCALLTYPE alloc_usage(Allocation *This, DWORD id, DWORD *input, int *usage) {
    (void)This;
    if (!input || !usage) return E_POINTER;
    *input = id;
    *usage = 0;                 /* MFSampleAllocatorUsage_UsesProvidedAllocator */
    return S_OK;
}
static const AllocationVtbl allocation_vtbl = { alloc_query, alloc_add, alloc_release, alloc_set, alloc_usage };
#undef SELF

/* -------------------------------------------------------------- the stream */

#define SELF FROM(This, stream)
static HRESULT STDMETHODCALLTYPE stream_query(IMFMediaStream *This, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMFMediaEventGenerator) ||
        IsEqualIID(iid, &IID_IMFMediaStream) || IsEqualIID(iid, &IID_Stream2)) {
        *out = This;
        camera_add(SELF);
        return S_OK;
    }
    log_missing("stream", iid);
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE stream_add(IMFMediaStream *This) { return camera_add(SELF); }
static ULONG STDMETHODCALLTYPE stream_release(IMFMediaStream *This) { return camera_drop(SELF); }
static HRESULT STDMETHODCALLTYPE stream_get_event(IMFMediaStream *This, DWORD flags, IMFMediaEvent **e) {
    WITH_QUEUE(SELF, 1, IMFMediaEventQueue_GetEvent(q, flags, e));
}
static HRESULT STDMETHODCALLTYPE stream_begin(IMFMediaStream *This, IMFAsyncCallback *cb, IUnknown *state) {
    WITH_QUEUE(SELF, 1, IMFMediaEventQueue_BeginGetEvent(q, cb, state));
}
static HRESULT STDMETHODCALLTYPE stream_end(IMFMediaStream *This, IMFAsyncResult *r, IMFMediaEvent **e) {
    WITH_QUEUE(SELF, 1, IMFMediaEventQueue_EndGetEvent(q, r, e));
}
static HRESULT STDMETHODCALLTYPE stream_queue(IMFMediaStream *This, MediaEventType type, REFGUID ext,
                                              HRESULT status, const PROPVARIANT *value) {
    WITH_QUEUE(SELF, 1, IMFMediaEventQueue_QueueEventParamVar(q, type, ext, status, value));
}
static HRESULT STDMETHODCALLTYPE stream_source(IMFMediaStream *This, IMFMediaSource **out) {
    Camera *c = SELF;
    if (!out) return E_POINTER;
    if (c->shut) return MF_E_SHUTDOWN;
    camera_add(c);
    *out = (IMFMediaSource *)&c->source;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE stream_descriptor(IMFMediaStream *This, IMFStreamDescriptor **out) {
    Camera *c = SELF;
    if (!out) return E_POINTER;
    if (c->shut) return MF_E_SHUTDOWN;
    IMFStreamDescriptor_AddRef(c->descriptor);
    *out = c->descriptor;
    return S_OK;
}
/* Sleep() is too coarse above 60 pictures a second. */
static void pause_for(LONGLONG hundred_ns) {
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 2 /* high resolution */, TIMER_ALL_ACCESS);
    LARGE_INTEGER due;
    due.QuadPart = -hundred_ns;
    if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(timer, INFINITE);
    else Sleep((DWORD)(hundred_ns / 10000));
    if (timer) CloseHandle(timer);
}
static HRESULT STDMETHODCALLTYPE stream_request(IMFMediaStream *This, IUnknown *token) {
    Camera *c = SELF;
    IMFSample *sample = NULL;
    EnterCriticalSection(&c->lock);
    HRESULT hr = c->shut ? MF_E_SHUTDOWN : c->state != RUNNING ? MF_E_INVALIDREQUEST : S_OK;
    LONGLONG now = MFGetSystemTime(), wait = c->due - now;
    LONGLONG period = 10000000 / c->fps;
    if (wait < 0 || wait > period) wait = 0;
    c->due = now + wait + period;
    LeaveCriticalSection(&c->lock);
    if (FAILED(hr)) return hr;
    if (wait) pause_for(wait);                  /* no faster than the frame rate */
    EnterCriticalSection(&c->lock);
    hr = c->shut ? MF_E_SHUTDOWN : make_sample(c, token, &sample);
    if (SUCCEEDED(hr))
        hr = IMFMediaEventQueue_QueueEventParamUnk(c->stream_events, MEMediaSample, &GUID_NULL, S_OK,
                                                   (IUnknown *)sample);
    LeaveCriticalSection(&c->lock);
    if (sample) IMFSample_Release(sample);
    return hr;
}
static HRESULT STDMETHODCALLTYPE stream_set_state(IMFMediaStream *This, int state) {
    Camera *c = SELF;
    if (c->shut) return MF_E_SHUTDOWN;
    c->state = state;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE stream_get_state(IMFMediaStream *This, int *state) {
    Camera *c = SELF;
    if (!state) return E_POINTER;
    if (c->shut) return MF_E_SHUTDOWN;
    *state = c->state;
    return S_OK;
}
static Stream2Vtbl stream_vtbl = {
    { stream_query, stream_add, stream_release, stream_get_event, stream_begin, stream_end, stream_queue,
      stream_source, stream_descriptor, stream_request },
    stream_set_state, stream_get_state,
};
#undef SELF

/* ---------------------------------------------------------------- creation */

static HRESULT add_stream_attributes(IMFAttributes *a) {
    IMFAttributes_SetGUID(a, &STREAM_CATEGORY, &CAPTURE_PIN);
    IMFAttributes_SetUINT32(a, &STREAM_ID, 0);
    IMFAttributes_SetUINT32(a, &STREAM_SHARED, 1);
    return IMFAttributes_SetUINT32(a, &STREAM_SOURCES, 1 /* colour */);
}

static HRESULT make_type(UINT32 w, UINT32 h, UINT32 fps, IMFMediaType **out) {
    IMFMediaType *t = NULL;
    HRESULT hr = MFCreateMediaType(&t);
    if (FAILED(hr)) return hr;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
    IMFMediaType_SetUINT64(t, &MF_MT_FRAME_SIZE, (UINT64)w << 32 | h);
    IMFMediaType_SetUINT64(t, &MF_MT_FRAME_RATE, (UINT64)fps << 32 | 1);
    IMFMediaType_SetUINT64(t, &MF_MT_PIXEL_ASPECT_RATIO, (UINT64)1 << 32 | 1);
    IMFMediaType_SetUINT32(t, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    IMFMediaType_SetUINT32(t, &MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    IMFMediaType_SetUINT32(t, &MF_MT_FIXED_SIZE_SAMPLES, TRUE);
    IMFMediaType_SetUINT32(t, &MF_MT_DEFAULT_STRIDE, w);
    IMFMediaType_SetUINT32(t, &MF_MT_SAMPLE_SIZE, w * h * 3 / 2);
    IMFMediaType_SetUINT32(t, &MF_MT_AVG_BITRATE, w * h * 3 / 2 * 8 * fps);
    *out = t;
    return S_OK;
}

/* The Camera app looks for a sensor profile before it records. */
static void add_profile(IMFAttributes *a) {
    typedef HRESULT (WINAPI *NewCollection)(IUnknown **);
    typedef HRESULT (WINAPI *NewProfile)(REFGUID, UINT32, LPCWSTR, IUnknown **);
    typedef HRESULT (STDMETHODCALLTYPE *AddFilter)(IUnknown *, UINT32, LPCWSTR);
    typedef HRESULT (STDMETHODCALLTYPE *AddProfile)(IUnknown *, IUnknown *);
    HMODULE dll = LoadLibraryW(L"mfsensorgroup.dll");
    if (!dll) return;
    NewCollection new_collection = (NewCollection)(void *)GetProcAddress(dll, "MFCreateSensorProfileCollection");
    NewProfile new_profile = (NewProfile)(void *)GetProcAddress(dll, "MFCreateSensorProfile");
    IUnknown *all = NULL, *one = NULL;
    if (new_collection && new_profile && SUCCEEDED(new_collection(&all)) &&
        SUCCEEDED(new_profile(&PROFILE_LEGACY, 0, NULL, &one)) &&
        /* IMFSensorProfile::AddProfileFilter is entry 4, IMFSensorProfileCollection::AddProfile 5 */
        SUCCEEDED(((AddFilter)(*(void ***)one)[4])(one, 0, L"((RES==;FRT<=120,1;SUT==))")) &&
        SUCCEEDED(((AddProfile)(*(void ***)all)[5])(all, one)))
        IMFAttributes_SetUnknown(a, &PROFILES, all);
    if (one) IUnknown_Release(one);
    if (all) IUnknown_Release(all);
}

static HRESULT camera_create(IMFAttributes *from, Camera **out) {
    IMFMediaType *types[SIZES] = { 0 };
    IMFMediaTypeHandler *handler = NULL;
    Camera *c = calloc(1, sizeof *c);
    if (!c) return E_OUTOFMEMORY;
    c->source.lpVtbl = &source_vtbl;
    c->service.lpVtbl = &service_vtbl;
    c->control.v = &control_vtbl;
    c->allocation.v = &allocation_vtbl;
    c->stream.lpVtbl = &stream_vtbl.base;
    c->refs = 1;
    c->width = sizes[0].w;
    c->height = sizes[0].h;
    c->fps = sizes[0].fps;
    InitializeCriticalSection(&c->lock);
    InterlockedIncrement(&objects);

    HRESULT hr = MFCreateEventQueue(&c->events);
    if (SUCCEEDED(hr)) hr = MFCreateEventQueue(&c->stream_events);
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&c->attributes, 4);
    if (SUCCEEDED(hr)) hr = IMFAttributes_CopyAllItems(from, c->attributes);
    if (SUCCEEDED(hr)) add_profile(c->attributes);
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&c->stream_attributes, 4);
    if (SUCCEEDED(hr)) hr = add_stream_attributes(c->stream_attributes);
    for (int i = 0; SUCCEEDED(hr) && i < (int)SIZES; i++) hr = make_type(sizes[i].w, sizes[i].h, sizes[i].fps, &types[i]);
    if (SUCCEEDED(hr)) hr = MFCreateStreamDescriptor(0, SIZES, types, &c->descriptor);
    if (SUCCEEDED(hr)) hr = add_stream_attributes((IMFAttributes *)c->descriptor);
    if (SUCCEEDED(hr)) hr = IMFStreamDescriptor_GetMediaTypeHandler(c->descriptor, &handler);
    if (SUCCEEDED(hr)) hr = IMFMediaTypeHandler_SetCurrentMediaType(handler, types[0]);
    if (SUCCEEDED(hr)) hr = MFCreatePresentationDescriptor(1, &c->descriptor, &c->presentation);
    if (SUCCEEDED(hr)) hr = IMFPresentationDescriptor_SelectStream(c->presentation, 0);
    if (handler) IMFMediaTypeHandler_Release(handler);
    for (int i = 0; i < (int)SIZES; i++)
        if (types[i]) IMFMediaType_Release(types[i]);
    if (FAILED(hr)) {
        camera_drop(c);
        return hr;
    }
    c->picture = malloc((size_t)VCAM_MAX_W * VCAM_MAX_H * 4);
    open_memory(c);
    *out = c;
    return S_OK;
}

/* ---------------------------------------------------- the activation object */

/* IMFActivate is IMFAttributes and three methods; the attributes are passed on. */
typedef struct {
    IMFActivate iface;
    volatile LONG refs;
    IMFAttributes *a;
    Camera *camera;
    int front;
} Activate;

#define SELF ((Activate *)This)
static HRESULT STDMETHODCALLTYPE act_query(IMFActivate *This, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMFAttributes) || IsEqualIID(iid, &IID_IMFActivate)) {
        *out = This;
        InterlockedIncrement(&SELF->refs);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE act_add(IMFActivate *This) { return InterlockedIncrement(&SELF->refs); }
static ULONG STDMETHODCALLTYPE act_release(IMFActivate *This) {
    LONG left = InterlockedDecrement(&SELF->refs);
    if (!left) {
        if (SELF->camera) camera_drop(SELF->camera);
        IMFAttributes_Release(SELF->a);
        free(This);
        InterlockedDecrement(&objects);
    }
    return left;
}
#define PASS(name, params, ...) \
    static HRESULT STDMETHODCALLTYPE act_##name params { return IMFAttributes_##name(SELF->a, ##__VA_ARGS__); }
PASS(GetItem, (IMFActivate *This, REFGUID k, PROPVARIANT *v), k, v)
PASS(GetItemType, (IMFActivate *This, REFGUID k, MF_ATTRIBUTE_TYPE *t), k, t)
PASS(CompareItem, (IMFActivate *This, REFGUID k, REFPROPVARIANT v, BOOL *r), k, v, r)
PASS(Compare, (IMFActivate *This, IMFAttributes *o, MF_ATTRIBUTES_MATCH_TYPE t, BOOL *r), o, t, r)
PASS(GetUINT32, (IMFActivate *This, REFGUID k, UINT32 *v), k, v)
PASS(GetUINT64, (IMFActivate *This, REFGUID k, UINT64 *v), k, v)
PASS(GetDouble, (IMFActivate *This, REFGUID k, double *v), k, v)
PASS(GetGUID, (IMFActivate *This, REFGUID k, GUID *v), k, v)
PASS(GetStringLength, (IMFActivate *This, REFGUID k, UINT32 *n), k, n)
PASS(GetString, (IMFActivate *This, REFGUID k, LPWSTR s, UINT32 size, UINT32 *n), k, s, size, n)
PASS(GetAllocatedString, (IMFActivate *This, REFGUID k, LPWSTR *s, UINT32 *n), k, s, n)
PASS(GetBlobSize, (IMFActivate *This, REFGUID k, UINT32 *n), k, n)
PASS(GetBlob, (IMFActivate *This, REFGUID k, UINT8 *b, UINT32 size, UINT32 *n), k, b, size, n)
PASS(GetAllocatedBlob, (IMFActivate *This, REFGUID k, UINT8 **b, UINT32 *n), k, b, n)
PASS(GetUnknown, (IMFActivate *This, REFGUID k, REFIID iid, LPVOID *out), k, iid, out)
PASS(SetItem, (IMFActivate *This, REFGUID k, REFPROPVARIANT v), k, v)
PASS(DeleteItem, (IMFActivate *This, REFGUID k), k)
PASS(DeleteAllItems, (IMFActivate *This))
PASS(SetUINT32, (IMFActivate *This, REFGUID k, UINT32 v), k, v)
PASS(SetUINT64, (IMFActivate *This, REFGUID k, UINT64 v), k, v)
PASS(SetDouble, (IMFActivate *This, REFGUID k, double v), k, v)
PASS(SetGUID, (IMFActivate *This, REFGUID k, REFGUID v), k, v)
PASS(SetString, (IMFActivate *This, REFGUID k, LPCWSTR v), k, v)
PASS(SetBlob, (IMFActivate *This, REFGUID k, const UINT8 *b, UINT32 n), k, b, n)
PASS(SetUnknown, (IMFActivate *This, REFGUID k, IUnknown *v), k, v)
PASS(LockStore, (IMFActivate *This))
PASS(UnlockStore, (IMFActivate *This))
PASS(GetCount, (IMFActivate *This, UINT32 *n), n)
PASS(GetItemByIndex, (IMFActivate *This, UINT32 i, GUID *k, PROPVARIANT *v), i, k, v)
PASS(CopyAllItems, (IMFActivate *This, IMFAttributes *to), to)

static HRESULT STDMETHODCALLTYPE act_activate(IMFActivate *This, REFIID iid, void **out) {
    if (SELF->camera && SELF->camera->shut) {
        camera_drop(SELF->camera);
        SELF->camera = NULL;
    }
    if (!SELF->camera) {
        HRESULT hr = camera_create(SELF->a, &SELF->camera);
        if (FAILED(hr)) return hr;
        SELF->camera->front = SELF->front;
    }
    return camera_query(SELF->camera, iid, out);
}
static HRESULT STDMETHODCALLTYPE act_shutdown(IMFActivate *This) { (void)This; return S_OK; }
static HRESULT STDMETHODCALLTYPE act_detach(IMFActivate *This) {
    if (SELF->camera) camera_drop(SELF->camera);
    SELF->camera = NULL;
    return S_OK;
}
static IMFActivateVtbl act_vtbl = {
    act_query, act_add, act_release,
    act_GetItem, act_GetItemType, act_CompareItem, act_Compare, act_GetUINT32, act_GetUINT64, act_GetDouble,
    act_GetGUID, act_GetStringLength, act_GetString, act_GetAllocatedString, act_GetBlobSize, act_GetBlob,
    act_GetAllocatedBlob, act_GetUnknown, act_SetItem, act_DeleteItem, act_DeleteAllItems, act_SetUINT32,
    act_SetUINT64, act_SetDouble, act_SetGUID, act_SetString, act_SetBlob, act_SetUnknown, act_LockStore,
    act_UnlockStore, act_GetCount, act_GetItemByIndex, act_CopyAllItems,
    act_activate, act_shutdown, act_detach,
};
#undef SELF

/* ------------------------------------------------------------------ the DLL */

static HRESULT STDMETHODCALLTYPE factory_query(IClassFactory *This, REFIID iid, void **out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory)) {
        *out = This;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE factory_ref(IClassFactory *This) { (void)This; return 1; }
static IClassFactory factory, front_factory;
static HRESULT STDMETHODCALLTYPE factory_create(IClassFactory *This, IUnknown *outer, REFIID iid, void **out) {
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    Activate *a = calloc(1, sizeof *a);
    if (!a) return E_OUTOFMEMORY;
    a->iface.lpVtbl = &act_vtbl;
    a->refs = 1;
    a->front = This != &factory;
    HRESULT hr = MFCreateAttributes(&a->a, 8);
    if (FAILED(hr)) { free(a); return hr; }
    InterlockedIncrement(&objects);
    hr = act_query(&a->iface, iid, out);
    act_release(&a->iface);
    return hr;
}
static HRESULT STDMETHODCALLTYPE factory_lock(IClassFactory *This, BOOL lock) {
    (void)This;
    if (lock) InterlockedIncrement(&objects);
    else InterlockedDecrement(&objects);
    return S_OK;
}
static IClassFactoryVtbl factory_vtbl = { factory_query, factory_ref, factory_ref, factory_create, factory_lock };
static IClassFactory factory = { &factory_vtbl }, front_factory = { &factory_vtbl };

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) {
    if (IsEqualCLSID(clsid, &CLSID_Camera)) return factory_query(&factory, iid, out);
    if (IsEqualCLSID(clsid, &CLSID_Front)) return factory_query(&front_factory, iid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void) { return objects ? S_FALSE : S_OK; }

#define KEY(id) L"SOFTWARE\\Classes\\CLSID\\" id
#define SERVER(id) KEY(id) L"\\InprocServer32"

HRESULT WINAPI DllRegisterServer(void) {
    static const wchar_t *const keys[] = { SERVER(VCAM_CLSID_TEXT), SERVER(VCAM_FRONT_TEXT) };
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(instance, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return E_FAIL;
    for (int i = 0; i < 2; i++)
        if (RegSetKeyValueW(HKEY_LOCAL_MACHINE, keys[i], NULL, REG_SZ, path, (n + 1) * sizeof(wchar_t)) ||
            RegSetKeyValueW(HKEY_LOCAL_MACHINE, keys[i], L"ThreadingModel", REG_SZ, L"Both", sizeof L"Both"))
            return E_ACCESSDENIED;
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void) {
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, KEY(VCAM_CLSID_TEXT));
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, KEY(VCAM_FRONT_TEXT));
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) instance = h;
    return TRUE;
}
