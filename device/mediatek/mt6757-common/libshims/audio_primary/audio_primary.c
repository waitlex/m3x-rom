/*
 * libshim_audio_primary.so — compatibility stubs for the Flyme Android 6
 * audio.primary.mt6757.so HAL blob (32- and 64-bit).
 *
 * The blob references eight android::AudioSystem voice-unlock / ring-buffer
 * helpers that Android 10 removed from libaudioclient:
 *
 *   AudioSystem::startVoiceUnlockDL() / stopVoiceUnlockDL()
 *   AudioSystem::getVoiceUnlockDLInstance() / freeVoiceUnlockDLInstance()
 *   AudioSystem::GetVoiceUnlockULTime(void*) / GetVoiceUnlockDLLatency()
 *   AudioSystem::SetVoiceUnlockSRC(uint32_t, uint32_t)
 *   AudioSystem::ReadRefFromRing(void*, uint32_t, void*)
 *
 * They only belong to the voice-unlock capture path (unused on this device);
 * the linker binds all of the blob's undefined symbols eagerly, so provide
 * inert stubs to let audio.primary.mt6757.so load. Loaded via LD_SHIM_LIBS.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SHIM_EXPORT __attribute__((visibility("default")))

SHIM_EXPORT int32_t _ZN7android11AudioSystem18startVoiceUnlockDLEv(void) {
    return -1;
}

SHIM_EXPORT int32_t _ZN7android11AudioSystem17stopVoiceUnlockDLEv(void) {
    return 0;
}

SHIM_EXPORT int32_t _ZN7android11AudioSystem24getVoiceUnlockDLInstanceEv(void) {
    return 0;
}

SHIM_EXPORT void _ZN7android11AudioSystem25freeVoiceUnlockDLInstanceEv(void) {
}

SHIM_EXPORT int32_t _ZN7android11AudioSystem20GetVoiceUnlockULTimeEPv(void* rw_ptr) {
    (void)rw_ptr;
    return 0;
}

SHIM_EXPORT int32_t _ZN7android11AudioSystem23GetVoiceUnlockDLLatencyEv(void) {
    return 0;
}

SHIM_EXPORT void _ZN7android11AudioSystem17SetVoiceUnlockSRCEjj(
        uint32_t outSR, uint32_t outCh) {
    (void)outSR;
    (void)outCh;
}

SHIM_EXPORT int32_t _ZN7android11AudioSystem15ReadRefFromRingEPvjS1_(
        void* buf, uint32_t datasz, void* vadcControl) {
    (void)buf;
    (void)datasz;
    (void)vadcControl;
    return 0;
}

/*
 * ---- AudioFlinger bring-up deadlock break ----
 *
 * libaudio_param_parser.so (inside audio.primary.mt6757.so) calls
 * audioSystemGetParameters() from isCustXmlEnable() while the HAL is being
 * opened by audioserver.  The call reaches AudioSystem::getParameters() in
 * the vendor audio HAL process, whose binder context is /dev/vndbinder, and
 * waits forever for the framework service 'media.audio_flinger' that never
 * exists on that context.  audioserver itself is blocked in the openDevice
 * call, so neither side can proceed.
 *
 * The query is only used to decide whether a customer SmartPA XML override
 * is enabled.  Return an empty property value (and short-circuit the check)
 * so the HAL keeps its built-in defaults and the openDevice call completes.
 * These symbols live in libaudio_param_parser.so and are called through its
 * PLT; libshim_audio_primary.so is loaded before it via LD_SHIM_LIBS.
 */
SHIM_EXPORT int isCustXmlEnable(void) {
    return 0;
}

SHIM_EXPORT char* audioSystemGetParameters(const char* key) {
    (void)key;
    return strdup("");
}

/*
 * ---- ICU 55 compatibility ----
 *
 * libaudio_param_parser.so (the stock audio parameter parsing library pulled
 * in by audio.primary.mt6757.so) is linked against Android 6's ICU 55
 * libicuuc.so and references the _55-suffixed conversion API.  LineageOS
 * 17.1 ships ICU 63 inside the runtime APEX, reachable through the
 * libandroidicu.so public wrapper whose exports use the _android suffix.
 * Forward the seven symbols the blob needs.
 */
#include <dlfcn.h>

static void* icu55_resolve(const char* name) {
    void* sym = dlsym(RTLD_DEFAULT, name);
    if (sym != 0) return sym;
    void* h = dlopen("libandroidicu.so", RTLD_NOW);
    if (h == 0) h = dlopen("libicuuc.so", RTLD_NOW);
    if (h != 0) sym = dlsym(h, name);
    return sym;
}

SHIM_EXPORT void* ucnv_open_55(const char* converterName, int32_t* err) {
    typedef void* (*fn_t)(const char*, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("ucnv_open_android");
    return fn != 0 ? fn(converterName, err) : 0;
}

SHIM_EXPORT void ucnv_close_55(void* converter) {
    typedef void (*fn_t)(void*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("ucnv_close_android");
    if (fn != 0) fn(converter);
}

SHIM_EXPORT void ucnv_convertEx_55(void* targetCnv, void* sourceCnv,
        char** target, const char* targetLimit,
        const char** source, const char* sourceLimit,
        void** pivotStart, void** pivotSource, void** pivotTarget,
        const void* pivotLimit, int32_t reset, int32_t flush, int32_t* err) {
    typedef void (*fn_t)(void*, void*, char**, const char*, const char**,
            const char*, void**, void**, void**, const void*, int32_t,
            int32_t, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("ucnv_convertEx_android");
    if (fn != 0) {
        fn(targetCnv, sourceCnv, target, targetLimit, source, sourceLimit,
           pivotStart, pivotSource, pivotTarget, pivotLimit, reset, flush, err);
    }
}

SHIM_EXPORT void ucnv_setFromUCallBack_55(void* converter, void* newAction,
        const void* newContext, void** oldAction, const void** oldContext,
        int32_t* err) {
    typedef void (*fn_t)(void*, void*, const void*, void**, const void**, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("ucnv_setFromUCallBack_android");
    if (fn != 0) fn(converter, newAction, newContext, oldAction, oldContext, err);
}

SHIM_EXPORT void ucnv_setToUCallBack_55(void* converter, void* newAction,
        const void* newContext, void** oldAction, const void** oldContext,
        int32_t* err) {
    typedef void (*fn_t)(void*, void*, const void*, void**, const void**, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("ucnv_setToUCallBack_android");
    if (fn != 0) fn(converter, newAction, newContext, oldAction, oldContext, err);
}

SHIM_EXPORT void UCNV_FROM_U_CALLBACK_STOP_55(const void* context, void* fromArgs,
        const void* codeUnits, int32_t length, int32_t codePoint,
        int32_t reason, int32_t* err) {
    typedef void (*fn_t)(const void*, void*, const void*, int32_t, int32_t,
            int32_t, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("UCNV_FROM_U_CALLBACK_STOP_android");
    if (fn != 0) fn(context, fromArgs, codeUnits, length, codePoint, reason, err);
}

SHIM_EXPORT void UCNV_TO_U_CALLBACK_STOP_55(const void* context, void* toArgs,
        const char* codeUnits, int32_t length, int32_t codePoint,
        int32_t reason, int32_t* err) {
    typedef void (*fn_t)(const void*, void*, const char*, int32_t, int32_t,
            int32_t, int32_t*);
    static fn_t fn;
    if (fn == 0) fn = (fn_t)icu55_resolve("UCNV_TO_U_CALLBACK_STOP_android");
    if (fn != 0) fn(context, toArgs, codeUnits, length, codePoint, reason, err);
}
