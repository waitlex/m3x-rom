/*
 * libshim_hwc_gfx.so — Android 10 compatibility shim for the Flyme Android 6
 * hwcomposer.mt6757.so blob (shipped for both 32- and 64-bit).
 *
 * The blob was compiled against pre-Android-10 libui/libgui and references
 * symbols that no longer exist (or changed signature) in LineageOS 17.1:
 *
 *   android::GraphicBuffer::lock(uint32_t, void**)                  (2-arg)
 *   android::GraphicBuffer::lockAsync(uint32_t, void**, int)        (3-arg)
 *   android::GraphicBufferMapper::lock(const native_handle_t*,
 *       uint32_t, const Rect&, void**)                              (4-arg)
 *   android::Fence::Fence()                     (implicit in A10)
 *   android::Fence::~Fence()                    (implicit in A10)
 *   android::BufferQueue::createBufferQueue(sp<IGraphicBufferProducer>*,
 *       sp<IGraphicBufferConsumer>*,
 *       const sp<IGraphicBufferAlloc>&)                             (3-arg)
 *
 * Every entry point forwards to the matching Android 10 overload, resolved
 * lazily with dlsym(RTLD_DEFAULT, ...) so it is looked up in the namespace
 * of the library being fixed up (libui/libgui are already loaded there).
 * Where A10 has no exported equivalent (Fence ctor/dtor are inline) the
 * Android 6 behaviour is reproduced.
 */
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <unistd.h>

#define LOG_TAG "m3x_hwc_gfx"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define SHIM_EXPORT __attribute__((visibility("default")))

/* ---- android::Fence ---- */

/* Fence::Fence() -> Fence::Fence(int fenceFd) with -1 gives the same state
 * (LightRefBase::mRefs = 0, mFenceFd = -1) as the defaulted A10 ctor. */
SHIM_EXPORT void _ZN7android5FenceC1Ev(void* self) {
    typedef void (*fence_ctor_t)(void*, int);
    static fence_ctor_t ctor;
    if (ctor == 0) {
        ctor = (fence_ctor_t)dlsym(RTLD_DEFAULT, "_ZN7android5FenceC1Ei");
        if (ctor == 0) {
            LOGE("Fence(int) not found; initialising fields manually");
            *(int32_t*)self = 0;               /* LightRefBase::mRefs */
            *(int32_t*)((char*)self + 4) = -1; /* mFenceFd */
            return;
        }
    }
    ctor(self, -1);
}

SHIM_EXPORT void _ZN7android5FenceC2Ev(void* self) {
    _ZN7android5FenceC1Ev(self);
}

/* A10 defines ~Fence() inline: it just closes mFenceFd when valid.
 * Fence layout on both 32- and 64-bit: [0] = mRefs, [4] = int mFenceFd. */
SHIM_EXPORT void _ZN7android5FenceD1Ev(void* self) {
    int fd = *(int32_t*)((char*)self + 4);
    if (fd != -1) close(fd);
}

SHIM_EXPORT void _ZN7android5FenceD2Ev(void* self) {
    _ZN7android5FenceD1Ev(self);
}

/* ---- android::GraphicBuffer ---- */

SHIM_EXPORT int32_t _ZN7android13GraphicBuffer4lockEjPPv(
        void* self, uint32_t inUsage, void** vaddr) {
    typedef int32_t (*lock_t)(void*, uint32_t, void**, int32_t*, int32_t*);
    static lock_t fn;
    if (fn == 0) {
        fn = (lock_t)dlsym(RTLD_DEFAULT,
                "_ZN7android13GraphicBuffer4lockEjPPvPiS3_");
    }
    if (fn == 0) {
        LOGE("GraphicBuffer::lock A10 overload not found");
        return -1;
    }
    return fn(self, inUsage, vaddr, 0, 0);
}

SHIM_EXPORT int32_t _ZN7android13GraphicBuffer9lockAsyncEjPPvi(
        void* self, uint32_t inUsage, void** vaddr, int fenceFd) {
    typedef int32_t (*lockasync_t)(void*, uint32_t, void**, int,
                                   int32_t*, int32_t*);
    static lockasync_t fn;
    if (fn == 0) {
        fn = (lockasync_t)dlsym(RTLD_DEFAULT,
                "_ZN7android13GraphicBuffer9lockAsyncEjPPviPiS3_");
    }
    if (fn == 0) {
        LOGE("GraphicBuffer::lockAsync A10 overload not found");
        return -1;
    }
    return fn(self, inUsage, vaddr, fenceFd, 0, 0);
}

/* ---- android::GraphicBufferMapper ---- */

SHIM_EXPORT int32_t _ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPv(
        const void* handle, uint32_t usage, const void* bounds, void** vaddr) {
    typedef void* (*getinst_t)(void);
    typedef int32_t (*lock6_t)(void*, const void*, uint32_t, const void*,
                               void**, int32_t*, int32_t*);
    static getinst_t getinst;
    static lock6_t lock6;
    if (lock6 == 0 || getinst == 0) {
        getinst = (getinst_t)dlsym(RTLD_DEFAULT,
                "_ZN7android9SingletonINS_19GraphicBufferMapperEE11getInstanceEv");
        lock6 = (lock6_t)dlsym(RTLD_DEFAULT,
                "_ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPvPiS9_");
    }
    if (lock6 == 0 || getinst == 0) {
        LOGE("GraphicBufferMapper::lock A10 overload not found");
        return -1;
    }
    int32_t bytesPerPixel = 0, bytesPerStride = 0;
    return lock6(getinst(), handle, usage, bounds, vaddr,
                 &bytesPerPixel, &bytesPerStride);
}

/* ---- android::BufferQueue ---- */

SHIM_EXPORT void _ZN7android11BufferQueue17createBufferQueueEPNS_2spINS_22IGraphicBufferProducerEEEPNS1_INS_22IGraphicBufferConsumerEEERKNS1_INS_19IGraphicBufferAllocEEE(
        void** producer, void** consumer, const void* alloc) {
    typedef void (*create_t)(void**, void**, int);
    static create_t fn;
    if (fn == 0) {
        fn = (create_t)dlsym(RTLD_DEFAULT,
                "_ZN7android11BufferQueue17createBufferQueueEPNS_2spINS_22IGraphicBufferProducerEEEPNS1_INS_22IGraphicBufferConsumerEEEb");
    }
    if (fn == 0) {
        LOGE("BufferQueue::createBufferQueue A10 overload not found");
        return;
    }
    (void)alloc; /* allocator is created internally by A10 BufferQueue */
    fn(producer, consumer, 0); /* consumerIsSurfaceFlinger = false */
}

/* ---- android::IDumpTunnel (Flyme/MT6580-era binder hook) ---- */

/* returns sp<IDumpTunnel> by value -> single pointer register.  No tunnel
 * service exists on LineageOS 17.1, so return null. */
SHIM_EXPORT void* _ZN7android11IDumpTunnel11asInterfaceERKNS_2spINS_7IBinderEEE(
        const void* binder) {
    (void)binder;
    return 0;
}

/* ---- android::SurfaceComposerClient::getBuiltInDisplay(int) ---- */

/* A6 static returning sp<IBinder>; forward to A10 getInternalDisplayToken(). */
SHIM_EXPORT void* _ZN7android21SurfaceComposerClient17getBuiltInDisplayEi(int32_t id) {
    (void)id;
    typedef void* (*get_display_t)(void);
    static get_display_t fn;
    if (fn == 0) {
        fn = (get_display_t)dlsym(RTLD_DEFAULT,
                "_ZN7android21SurfaceComposerClient23getInternalDisplayTokenEv");
        if (fn == 0) {
            LOGE("SurfaceComposerClient::getInternalDisplayToken not found");
            return 0;
        }
    }
    return fn();
}

/* ---- android::GLConsumer::getCurrentBuffer() ---- */

/* A6 two-argument-less overload; forward to A10 getCurrentBuffer(int*). */
SHIM_EXPORT void* _ZNK7android10GLConsumer16getCurrentBufferEv(void* self) {
    typedef void* (*get_buffer_t)(void*, int32_t*);
    static get_buffer_t fn;
    if (fn == 0) {
        fn = (get_buffer_t)dlsym(RTLD_DEFAULT,
                "_ZNK7android10GLConsumer16getCurrentBufferEPi");
        if (fn == 0) {
            LOGE("GLConsumer::getCurrentBuffer(int*) not found");
            return 0;
        }
    }
    return fn(self, 0);
}


/* ---- bionic private __pthread_gettid (A6 @LIBC, gone in A10) ---- */

/* Flyme A6 libvcodecdrv.so / libmtkjpeg.so (32-bit) reference
 * __pthread_gettid@LIBC.  Android 10 32-bit libc only exports it as
 * __pthread_gettid@@LIBC_PRIVATE, so the versioned lookup fails and
 * camera.mt6757.so cannot load (camera provider crash-loops every second).
 * An unversioned export from this shim (no DT_VERSYM) satisfies the
 * @LIBC reference; forward to the public pthread_gettid_np(). */
SHIM_EXPORT int32_t __pthread_gettid(pthread_t thread) {
    return (int32_t)pthread_gettid_np(thread);
}
