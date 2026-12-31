// libm3xfence.so — Android 10 shim for the Flyme Android-6 MTK video decoder blobs.
//
// libMtkOmxVdecEx.so (Android 6) references two libui symbols that Android 10's
// libui no longer exports:
//
//  1) android::Fence::~Fence() (D1/D2) — implicit/inlined in A10.  We replicate
//     the A6 behaviour (verified by disassembling the stock A6 libui.so at
//     _ZN7android5FenceD1Ev @0xa950):  if (this->mFd != -1) close(this->mFd);
//     (Fence layout: [0] = LightRefBase::mRefs, [4] = int mFd)
//
//  2) android::GraphicBufferMapper::lock(const native_handle_t*, uint32_t usage,
//     const Rect& bounds, void** addr) — A10 replaced it with a 6-parameter
//     overload (extra outBytes/outStride).  We forward to the A10 overload via
//     the exported Singleton<GraphicBufferMapper>::getInstance().
#include <dlfcn.h>
#include <stdint.h>
#include <unistd.h>

__attribute__((visibility("default")))
void _ZN7android5FenceD1Ev(void* self) {
    int fd = *(int*)((char*)self + 4);
    if (fd != -1) close(fd);
}

__attribute__((visibility("default")))
void _ZN7android5FenceD2Ev(void* self) {
    _ZN7android5FenceD1Ev(self);
}

typedef void* (*gbm_getinst_t)(void);
typedef int32_t (*gbm_lock6_t)(void* self, const void* handle, uint32_t usage,
                               const void* bounds, void** addr,
                               int32_t* outBytes, int32_t* outStride);

__attribute__((visibility("default")))
int32_t _ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPv(
        const void* handle, uint32_t usage, const void* bounds, void** addr) {
    static gbm_getinst_t getinst;
    static gbm_lock6_t lock6;
    if (lock6 == 0) {
        getinst = (gbm_getinst_t)dlsym(RTLD_DEFAULT,
            "_ZN7android9SingletonINS_19GraphicBufferMapperEE11getInstanceEv");
        lock6 = (gbm_lock6_t)dlsym(RTLD_DEFAULT,
            "_ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPvPiS9_");
    }
    if (getinst == 0 || lock6 == 0) return -1;
    int32_t outBytes = 0, outStride = 0;
    void* inst = getinst();
    return lock6(inst, handle, usage, bounds, addr, &outBytes, &outStride);
}

// ---- Android 6 android::IDumpTunnel shim (Flyme custom binder interface) ----
// returns sp<IDumpTunnel> by value -> single pointer in r0. No tunnel -> null.
__attribute__((visibility("default")))
void* _ZN7android11IDumpTunnel11asInterfaceERKNS_2spINS_7IBinderEEE(const void* binder) {
    (void)binder;
    return 0;
}

// ---- android::SurfaceComposerClient::getBuiltInDisplay(int) ----
// A6 static returning sp<IBinder>; forward to A10 getInternalDisplayToken().
typedef void* (*sc_getdisplay_t)(void);
__attribute__((visibility("default")))
void* _ZN7android21SurfaceComposerClient17getBuiltInDisplayEi(int id) {
    (void)id;
    static sc_getdisplay_t fn;
    if (fn == 0) {
        fn = (sc_getdisplay_t)dlsym(RTLD_DEFAULT,
            "_ZN7android21SurfaceComposerClient23getInternalDisplayTokenEv");
    }
    if (fn != 0) return fn();
    return 0;
}

// ---- android::BufferQueue::createBufferQueue(p*, c*, const sp<IGraphicBufferAlloc>&) ----
// A6 3-argument overload. A10 libgui exports
// createBufferQueue(sp<IGraphicBufferProducer>*, sp<IGraphicBufferConsumer>*, bool).
// Forward with the trailing bool = false (default behaviour).
typedef void (*bq_create_t)(void** producer, void** consumer, int flag);
__attribute__((visibility("default")))
void _ZN7android11BufferQueue17createBufferQueueEPNS_2spINS_22IGraphicBufferProducerEEEPNS1_INS_22IGraphicBufferConsumerEEERKNS1_INS_19IGraphicBufferAllocEEE(
        void** producer, void** consumer, const void* alloc) {
    (void)alloc;
    static bq_create_t fn;
    if (fn == 0) {
        fn = (bq_create_t)dlsym(RTLD_DEFAULT,
            "_ZN7android11BufferQueue17createBufferQueueEPNS_2spINS_22IGraphicBufferProducerEEEPNS1_INS_22IGraphicBufferConsumerEEEb");
    }
    if (fn != 0) fn(producer, consumer, 0);
}
