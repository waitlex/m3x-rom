/*
 * libshim_hwc_gfx.so — legacy android::GraphicBuffer constructors for the
 * Flyme Android 6 graphics / camera blobs (libui_ext.so, libgui_ext.so,
 * libcam_utils.so, libcam.common.meizu.so, libvfb_render.so, ...).
 *
 * Android 10's GraphicBuffer changed its constructor signatures:
 *
 *   A6 (used by the blobs):
 *     GraphicBuffer(uint32_t w, uint32_t h, PixelFormat f, uint32_t usage)
 *     GraphicBuffer(uint32_t w, uint32_t h, PixelFormat f, uint32_t usage,
 *                   uint32_t stride, native_handle_t* handle, bool keepOwnership)
 *
 *   A10:
 *     GraphicBuffer(uint32_t w, uint32_t h, PixelFormat f, uint32_t usage,
 *                   std::string requestorName = "<Unknown>")
 *     GraphicBuffer(uint32_t w, uint32_t h, PixelFormat f, uint32_t layerCount,
 *                   uint32_t usage, uint32_t stride, native_handle_t* handle,
 *                   bool keepOwnership)
 *
 * We compile against the A10 libui headers and placement-new the A10 object
 * into the storage provided by the blob (layerCount defaults to 1, matching
 * the A6 single-layer behaviour).  The stubs are only referenced to satisfy
 * the blob link map; see the note in COORDINATION.md about the A6/A10
 * GraphicBuffer object-size difference (A6 sizeof is 0xe8 on 64-bit,
 * A10 sizeof is 0x108) for the rare code paths that really allocate one.
 */
#include <new>
#include <stdint.h>

#include <cutils/native_handle.h>
#include <ui/GraphicBuffer.h>

using android::GraphicBuffer;
using android::PixelFormat;

extern "C" __attribute__((visibility("default"))) void m3x_legacy_graphicbuffer_ctor4(
        GraphicBuffer* self, uint32_t width, uint32_t height, int32_t format,
        uint32_t usage)
        __asm__("_ZN7android13GraphicBufferC1Ejjij");

extern "C" __attribute__((visibility("default"))) void m3x_legacy_graphicbuffer_ctor4(
        GraphicBuffer* self, uint32_t width, uint32_t height, int32_t format,
        uint32_t usage) {
    new (self) GraphicBuffer(width, height, static_cast<PixelFormat>(format), usage);
}

extern "C" __attribute__((visibility("default"))) void m3x_legacy_graphicbuffer_ctor7(
        GraphicBuffer* self, uint32_t width, uint32_t height, int32_t format,
        uint32_t usage, uint32_t stride, native_handle_t* handle, bool keepOwnership)
        __asm__("_ZN7android13GraphicBufferC1EjjijjP13native_handleb");

extern "C" __attribute__((visibility("default"))) void m3x_legacy_graphicbuffer_ctor7(
        GraphicBuffer* self, uint32_t width, uint32_t height, int32_t format,
        uint32_t usage, uint32_t stride, native_handle_t* handle, bool keepOwnership) {
    new (self) GraphicBuffer(width, height, static_cast<PixelFormat>(format),
                             static_cast<uint32_t>(1), usage, stride, handle,
                             keepOwnership);
}
