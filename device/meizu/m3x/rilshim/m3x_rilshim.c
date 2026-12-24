/*
 * libm3xrilshim.so - RIL_Init loader for the stock Flyme A6 mtk-ril.so.
 *
 * AOSP rild (Android 10) dlopens the library named by rild.libpath and looks
 * up "RIL_Init".  The stock MTK vendor RIL only exports "RIL_InitSocket"
 * (it was built for MTK's mtkrild, which pairs it with librilmtk's
 * RIL_registerSocket).  This shim bridges that naming difference: rild loads
 * us, we dlopen mtk-ril.so RTLD_NOW|RTLD_LOCAL, call RIL_InitSocket() with
 * AOSP's RIL_Env and return the RIL_RadioFunctions table to rild, which then
 * calls libril's RIL_register() to expose android.hardware.radio::IRadio.
 *
 * Deliberately does NOT export RIL_SAP_Init: rild then skips the SAP socket.
 */
#include <dlfcn.h>
#include <stddef.h>
#include <log/log.h>

struct RIL_Env;
struct RIL_RadioFunctions;

const struct RIL_RadioFunctions* RIL_Init(const struct RIL_Env* env, int argc, char** argv);

const struct RIL_RadioFunctions* RIL_Init(const struct RIL_Env* env, int argc, char** argv) {
    static void* handle = NULL;
    typedef const struct RIL_RadioFunctions* (*ril_init_socket_fn)(
            const struct RIL_Env*, int, char**);
    ril_init_socket_fn init_fn = NULL;

    if (handle == NULL) {
        handle = dlopen("/system/lib64/mtk-ril.so", RTLD_NOW | RTLD_LOCAL);
        if (handle == NULL) {
            ALOGE("RILSHIM: dlopen /system/lib64/mtk-ril.so failed: %s", dlerror());
            return NULL;
        }
        ALOGI("RILSHIM: mtk-ril.so loaded at %p", handle);
    }

    init_fn = (ril_init_socket_fn)dlsym(handle, "RIL_InitSocket");
    if (init_fn == NULL) {
        ALOGE("RILSHIM: RIL_InitSocket not found in mtk-ril.so: %s", dlerror());
        init_fn = (ril_init_socket_fn)dlsym(handle, "RIL_Init");
        if (init_fn == NULL) {
            ALOGE("RILSHIM: RIL_Init not found either: %s", dlerror());
            return NULL;
        }
    }

    ALOGI("RILSHIM: calling vendor RIL init %p (argc=%d)", init_fn, argc);
    const struct RIL_RadioFunctions* funcs = init_fn(env, argc, argv);
    ALOGI("RILSHIM: vendor RIL init returned %p (version=%d)",
          funcs, funcs ? *(const int*)funcs : -1);
    return funcs;
}
