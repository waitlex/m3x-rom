/*
 * memtrack.mt6757.so — minimal memtrack HAL module for Meizu M3X (MT6757).
 *
 * Android 10's memtrack@1.0 passthrough service (vendor.memtrack-hal-1-0)
 * immediately exits when hw_get_module("memtrack") fails (-ENOENT): the stock
 * Flyme tree only ships android.hardware.memtrack@1.0-impl.so and no legacy
 * memtrack module.  system_server then blocks forever in
 * Debug.getMemoryInfo() -> libmemtrack -> IMemtrack::getService(), and the
 * Watchdog kills it after 60 s (boot loop at the Lineage boot animation).
 *
 * This module reports zero device-specific records for every pid/type, which
 * is exactly what libmemtrack expects when the platform has no extra
 * accounting (it still sums the smaps data itself).
 */
#include <stddef.h>
#include <sys/types.h>

#include <hardware/hardware.h>
#include <hardware/memtrack.h>

static int mt6757_memtrack_init(const struct memtrack_module *module) {
    (void)module;
    return 0;
}

static int mt6757_memtrack_get_memory(const struct memtrack_module *module,
                                      pid_t pid, int type,
                                      struct memtrack_record *records,
                                      size_t *num_records) {
    (void)module;
    (void)pid;
    (void)type;
    (void)records;
    if (num_records != NULL) {
        *num_records = 0;
    }
    return 0;
}

struct memtrack_module HAL_MODULE_INFO_SYM = {
    .common = {
        .tag = HARDWARE_MODULE_TAG,
        .module_api_version = MEMTRACK_MODULE_API_VERSION_0_1,
        .hal_api_version = HARDWARE_HAL_API_VERSION,
        .id = MEMTRACK_HARDWARE_MODULE_ID,
        .name = "m3x memtrack stub",
        .author = "LineageOS m3x",
        .methods = NULL,
    },
    .init = mt6757_memtrack_init,
    .getMemory = mt6757_memtrack_get_memory,
};
