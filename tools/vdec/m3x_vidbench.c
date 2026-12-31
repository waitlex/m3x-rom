// m3x_vidbench: minimal MediaCodec decode benchmark (aarch64, NDK)
// usage: m3x_vidbench <codec-name|auto> <video.mp4> [maxframes]
#define LOG_TAG "m3x_vidbench"
#include <android/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>

static double now_s(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static double cpu_s(void) {
    struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s <codec|auto> <file> [maxframes]\n", argv[0]); return 1; }
    const char* codec = argv[1];
    const char* path = argv[2];
    int maxframes = argc > 3 ? atoi(argv[3]) : 0;

    int fd = open(path, O_RDONLY);
    if (fd < 0) { perror("open"); return 1; }
    struct stat stbuf; fstat(fd, &stbuf);

    AMediaExtractor* ex = AMediaExtractor_new();
    if (AMediaExtractor_setDataSourceFd(ex, fd, 0, stbuf.st_size) != AMEDIA_OK) {
        printf("RESULT codec=%s error=extractor_open\n", codec); return 2;
    }
    size_t nt = AMediaExtractor_getTrackCount(ex);
    AMediaFormat* fmt = NULL; int ti = -1; char mime[64] = {0};
    for (size_t i = 0; i < nt; i++) {
        AMediaFormat* f = AMediaExtractor_getTrackFormat(ex, i);
        const char* m = NULL;
        if (AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &m) && m && strncmp(m, "video/", 6) == 0) {
            fmt = f; ti = (int)i; strncpy(mime, m, sizeof(mime) - 1); break;
        }
        AMediaFormat_delete(f);
    }
    if (!fmt) { printf("RESULT codec=%s error=no_video_track\n", codec); return 2; }
    int32_t w = 0, h = 0, fps = 0;
    AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, &w);
    AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, &h);
    AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_FRAME_RATE, &fps);
    AMediaExtractor_selectTrack(ex, ti);

    AMediaCodec* mc;
    if (strcmp(codec, "auto") == 0) mc = AMediaCodec_createDecoderByType(mime);
    else mc = AMediaCodec_createCodecByName(codec);
    if (!mc) { printf("RESULT codec=%s mime=%s %dx%d create=FAIL\n", codec, mime, w, h); return 3; }

    char* actual = NULL;
    if (AMediaCodec_getName(mc, &actual) == AMEDIA_OK && actual) {
        fprintf(stderr, "codec opened: %s (requested %s)\n", actual, codec);
        AMediaCodec_releaseName(mc, actual);
    }

    media_status_t mst = AMediaCodec_configure(mc, fmt, NULL, NULL, 0);
    if (mst != AMEDIA_OK) { printf("RESULT codec=%s mime=%s %dx%d configure=FAIL(%d)\n", codec, mime, w, h, (int)mst); AMediaCodec_delete(mc); return 4; }
    mst = AMediaCodec_start(mc);
    if (mst != AMEDIA_OK) { printf("RESULT codec=%s mime=%s %dx%d start=FAIL(%d)\n", codec, mime, w, h, (int)mst); AMediaCodec_delete(mc); return 5; }

    bool inputDone = false, outputDone = false;
    long long frames = 0, inFrames = 0;
    AMediaCodecBufferInfo info;
    double t0 = 0, c0 = 0; bool started = false;
    while (!outputDone) {
        if (!inputDone) {
            ssize_t idx = AMediaCodec_dequeueInputBuffer(mc, 0);
            if (idx >= 0) {
                size_t cap = 0;
                uint8_t* ibuf = AMediaCodec_getInputBuffer(mc, idx, &cap);
                ssize_t n = AMediaExtractor_readSampleData(ex, ibuf, cap);
                if (n < 0) {
                    AMediaCodec_queueInputBuffer(mc, idx, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    inputDone = true;
                } else {
                    int64_t pts = AMediaExtractor_getSampleTime(ex);
                    uint32_t fl = AMediaExtractor_getSampleFlags(ex);
                    if (!started) { t0 = now_s(); c0 = cpu_s(); started = true; }
                    media_status_t q = AMediaCodec_queueInputBuffer(mc, idx, 0, n, pts, fl);
                    if (q != AMEDIA_OK) { printf("RESULT codec=%s error=queue(%d)\n", codec, (int)q); break; }
                    inFrames++;
                    AMediaExtractor_advance(ex);
                }
            }
        }
        ssize_t oi = AMediaCodec_dequeueOutputBuffer(mc, &info, 0);
        if (oi >= 0) {
            bool eos = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            AMediaCodec_releaseOutputBuffer(mc, oi, false);
            frames++;
            if (eos) outputDone = true;
            if (maxframes && frames >= maxframes) break;
        } else if (oi == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            // ignore
        } else if (oi == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            // ignore
        } else {
            if (inputDone) usleep(1000);
        }
    }
    double wall = started ? now_s() - t0 : 0;
    double cpu = started ? cpu_s() - c0 : 0;
    printf("RESULT codec=%s mime=%s %dx%d frames=%lld in=%lld wall=%.3f fps=%.1f cpu=%.3f cpu_frac=%.2f\n",
           codec, mime, w, h, frames, inFrames, wall, wall > 0 ? frames / wall : 0.0, cpu, wall > 0 ? cpu / wall : 0.0);
    AMediaCodec_stop(mc);
    AMediaCodec_delete(mc);
    AMediaFormat_delete(fmt);
    AMediaExtractor_delete(ex);
    close(fd);
    return 0;
}
