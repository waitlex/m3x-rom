/*
 * LineageOS 17.1's libaudioflinger.so calls accumulate_float(), which is not
 * exported by the audio_utils library built in this tree.  Provide the plain
 * element-wise float accumulator (dst[i] += src[i]) through LD_SHIM_LIBS so
 * audioserver can link and start.
 */
#include <stddef.h>

extern "C" void accumulate_float(float* dst, const float* src, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        dst[i] += src[i];
    }
}
