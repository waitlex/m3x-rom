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
