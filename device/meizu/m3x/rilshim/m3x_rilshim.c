/*
 * libm3xrilshim.so - RIL_Init loader for the stock Flyme A6 mtk-ril.so.
 *
 * AOSP rild (Android 10) dlopens the library named by rild.libpath and looks
 * up "RIL_Init".  The stock MTK vendor RIL only exports "RIL_InitSocket"
 * (it was built for MTK's mtkrild, which pairs it with librilmtk's
 * RIL_registerSocket).  This shim bridges that naming difference: rild loads
 * us, we dlopen mtk-ril.so RTLD_NOW|RTLD_LOCAL, call RIL_InitSocket() and
 * return the RIL_RadioFunctions table to rild, which then calls libril's
 * RIL_register() to expose android.hardware.radio::IRadio.
 *
 * The RIL_Env tables also differ between AOSP and MTK:
 *
 *   AOSP Q (4 entries)          MTK A6 (6 entries, as built by stock mtkrild)
 *   0x00 OnRequestComplete      0x00 OnRequestComplete
 *   0x08 OnUnsolicitedResponse  0x08 OnUnsolicitedResponse
 *   0x10 RequestTimedCallback   0x10 RequestTimedCallback
 *   0x18 OnRequestAck           0x18 RequestProxyTimedCallback(cb,param,tv,proxyId)
 *                               0x20 QueryMyChannelId(RIL_Token) -> int
 *                               0x28 QueryMyProxyIdByThread(void) -> int
 *
 * Passing AOSP's 4-entry table straight through made mtk-ril.so call
 * env->[0x20] == NULL inside onRequest (SIGSEGV pc=0 on the first
 * RADIO_POWER request).  We therefore hand mtk-ril.so an MTK-shaped table
 * whose entries forward to AOSP's callbacks; the two MTK-only queries return
 * fixed values for the single-channel / single-SIM layout we register with.
 *
 * Deliberately does NOT export RIL_SAP_Init: rild then skips the SAP socket.
 */
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stddef.h>
#include <log/log.h>

struct timeval;
struct RIL_Env;          /* AOSP Q shape */
struct RIL_RadioFunctions;

/*
 * Diagnostic: log pthread_equal() matches (only the AT channel code uses it to
 * compare the channel's reader thread with the current thread right before it
 * rejects the command with "Invalid Thread" / -5).
 */
int pthread_equal(pthread_t t1, pthread_t t2) {
    static int (*real)(pthread_t, pthread_t) = NULL;
    if (real == NULL) {
        real = (int (*)(pthread_t, pthread_t))dlsym(RTLD_NEXT, "pthread_equal");
    }
    int r = real ? real(t1, t2) : 0;
    static int cnt = 0;
    if (r != 0 && cnt < 30) {
        cnt++;
        ALOGI("M3XRIL: pthread_equal(%lu, %lu) -> %d", (unsigned long)t1, (unsigned long)t2, r);
    }
    return r;
}

/*
 * Fix-up for mtk-ril's at_send_command_full() deadline arithmetic (0x5d488):
 *
 *   tv_sec  = now.tv_sec + timeout_ms / 1000
 *   tv_nsec = (timeout_ms % 1000) * 1000 * 1000 + now.tv_usec * 1000
 *
 * The nsec part is not carried into tv_sec, so whenever
 * (timeout_ms % 1000) * 1000 + tv_usec >= 1000000 the timespec has
 * tv_nsec >= 1e9.  pthread_cond_timedwait() then fails immediately with
 * EINVAL (-1), the caller only special-cases ETIMEDOUT (0x6e) and loops back
 * into the same timedwait with the same broken timespec.  The waiter spins
 * forever while holding the channel mutex (ctx+0x34), so the channel's reader
 * thread can never take the mutex to dispatch the response (the "OK" that
 * strace shows being read) and ctx+0x18 (sender) is never cleared -> every
 * other AT command on the channel fails with -5 "Occupied Thread".
 *
 * Normalise the timespec (carry nsec seconds) and pass it on.
 */
int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex,
                           const struct timespec* abstime) {
    static int (*real)(pthread_cond_t*, pthread_mutex_t*, const struct timespec*) = NULL;
    if (real == NULL) {
        real = (int (*)(pthread_cond_t*, pthread_mutex_t*, const struct timespec*))
                dlsym(RTLD_NEXT, "pthread_cond_timedwait");
    }
    if (real == NULL) {
        return 22 /* EINVAL */;
    }
    if (abstime != NULL && (abstime->tv_nsec >= 1000000000L || abstime->tv_nsec < 0)) {
        struct timespec fixed;
        long long ns = (long long)abstime->tv_nsec;
        fixed.tv_sec = abstime->tv_sec + (time_t)(ns / 1000000000LL);
        fixed.tv_nsec = (long)(ns % 1000000000LL);
        if (fixed.tv_nsec < 0) {
            fixed.tv_nsec += 1000000000L;
            fixed.tv_sec -= 1;
        }
        static int fixlog = 0;
        if (fixlog < 20) {
            fixlog++;
            ALOGI("M3XRIL: cond_timedwait nsec fix %ld -> sec=%ld nsec=%ld",
                  (long)abstime->tv_nsec, (long)fixed.tv_sec, (long)fixed.tv_nsec);
        }
        return real(cond, mutex, &fixed);
    }
    return real(cond, mutex, abstime);
}

const struct RIL_RadioFunctions* RIL_Init(const struct RIL_Env* env, int argc, char** argv);

/* AOSP Q layout (hardware/ril/include/telephony/ril.h) */
struct aosp_ril_env {
    void (*OnRequestComplete)(void* t, int e, void* response, size_t responselen);
    void (*OnUnsolicitedResponse)(int unsolResponse, const void* data, size_t datalen);
    void (*RequestTimedCallback)(void (*callback)(void*), void* param,
                                 const struct timeval* relativeTime);
    void (*OnRequestAck)(void* t);
};

/* MTK A6 layout, reverse-engineered from stock mtkrild's env tables at
 * .data+0x1008 / 0x1038: RIL_onRequestComplete, RIL_onUnsolicitedResponse,
 * RIL_requestTimedCallback, RIL_requestProxyTimedCallback,
 * RIL_queryMyChannelId, RIL_queryMyProxyIdByThread. */
struct mtk_ril_env {
    void (*OnRequestComplete)(void* t, int e, void* response, size_t responselen);
    void (*OnUnsolicitedResponse)(int unsolResponse, const void* data, size_t datalen);
    void (*RequestTimedCallback)(void (*callback)(void*), void* param,
                                 const struct timeval* relativeTime);
    void (*RequestProxyTimedCallback)(void (*callback)(void*), void* param,
                                      const struct timeval* relativeTime, int proxyId);
    int (*QueryMyChannelId)(void* t);
    int (*QueryMyProxyIdByThread)(void);
};

static const struct aosp_ril_env* s_aosp_env = NULL;

/* Debug log to a world-readable file (logd drops some tags / buffers). */
static void shimlog(const char* fmt, ...) {
    static int fd = -1;
    if (fd < 0) {
        fd = open("/data/local/tmp/shimlog.txt", O_WRONLY | O_CREAT | O_APPEND, 0666);
        if (fd < 0) {
            return;
        }
    }
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        ssize_t w = write(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1));
        (void)w;
    }
}
static void* s_vendor_handle = NULL;

/*
 * mtk-ril's AT channel context is thread-affine: at_send_command_full()
 * compares pthread_self() with ctx->reader (offset 0x10) and, on mismatch,
 * logs "Invalid Thread: send on %s, reader:%lu, self:%lu" and returns -5
 * without touching the modem.  The stock mtkrild serves every request and
 * runs the AT init on the same thread, but under AOSP rild the channels are
 * opened by mtk-ril's init thread (0x2e658) while every onRequest arrives on
 * rild's main thread.  Result: every runtime AT query fails instantly, e.g.
 * getSIMStatus() returns 9 (not ready) and getCardStatus() spins 30 x 200ms
 * and fails GET_SIM_STATUS with GENERIC_FAILURE after ~6s.
 *
 * So before dispatching a request to the vendor RIL, rebind each channel
 * context's owner thread to the calling thread.
 */
static void m3x_rebind_at_channel_owner(void) {
    typedef void* (*get_ctx_fn)(int);
    static get_ctx_fn get_ctx = NULL;
    static int logged = 0;
    if (get_ctx == NULL && s_vendor_handle != NULL) {
        get_ctx = (get_ctx_fn)dlsym(s_vendor_handle, "getChannelCtxbyProxy");
        if (get_ctx == NULL) {
            ALOGE("M3XRIL: getChannelCtxbyProxy not found: %s", dlerror());
        }
    }
    if (get_ctx == NULL) {
        return;
    }
    (void)logged;
    static unsigned long last_reader[4] = {0, 0, 0, 0};
    static unsigned long last_sender[4] = {0, 0, 0, 0};
    unsigned long self = (unsigned long)pthread_self();
    for (int proxy = 0; proxy <= 3; proxy++) {
        unsigned long* ctx = (unsigned long*)get_ctx(proxy);
        if (ctx == NULL) {
            continue;
        }
        if (ctx[2] != last_reader[proxy] || ctx[3] != last_sender[proxy]) {
            last_reader[proxy] = ctx[2];
            last_sender[proxy] = ctx[3];
            ALOGI("M3XRIL: ctx proxy=%d ptr=%p reader=%lu sender=%lu self=%lu", proxy,
                  (void*)ctx, ctx[2], ctx[3], self);
        }
    }
}

/*
 * Channel-state monitor.  mtk-ril marks the AT channel context "occupied"
 * (ctx+0x18 = sender thread) for the whole duration of an at_send_command*()
 * call and points ctx+0xf0 at the pending at_response.  Every later AT command
 * on the same channel is rejected with -5 ("Occupied Thread"), which is what
 * turns getCardStatus() into its 6s retry loop.  Log every field transition of
 * the channel contexts (id, fd, reader, sender, pending response, waiter type)
 * so the next boot shows exactly who holds the channel and when the reader
 * stops matching responses to it.
 *
 * Offsets in mtk-ril.so's channel ctx (64-bit, derived from at_open 0x5d198 /
 * at_send_command_full 0x5e674 / response dispatch 0x5ba40):
 *   +0x00 name (char*)     +0x08 id (int)     +0x10 reader (pthread_t)
 *   +0x18 sender/owner     +0x20 fd (int)     +0x28 unsolicited handler
 *   +0xdc waiter type(int) +0xe0 prefix ptr   +0xf0 pending at_response*
 *   +0xf8 pending counter/flag (int)
 */
struct m3x_ctx_snap {
    unsigned long reader, sender, pend, prefix;
    int id, fd, type, f8;
    int valid;
};

static void m3x_ctx_read(void* ctx, struct m3x_ctx_snap* s) {
    char* p = (char*)ctx;
    memset(s, 0, sizeof(*s));
    s->id = *(int*)(p + 0x08);
    s->reader = *(unsigned long*)(p + 0x10);
    s->sender = *(unsigned long*)(p + 0x18);
    s->fd = *(int*)(p + 0x20);
    s->type = *(int*)(p + 0xdc);
    s->prefix = *(unsigned long*)(p + 0xe0);
    s->pend = *(unsigned long*)(p + 0xf0);
    s->f8 = *(int*)(p + 0xf8);
    s->valid = 1;
}

static unsigned long m3x_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)ts.tv_sec * 1000UL + (unsigned long)(ts.tv_nsec / 1000000L);
}

static void* m3x_ctx_monitor(void* arg) {
    (void)arg;
    typedef void* (*get_ctx_fn)(int);
    get_ctx_fn get_ctx = (get_ctx_fn)dlsym(s_vendor_handle, "getChannelCtxbyProxy");
    if (get_ctx == NULL) {
        ALOGE("M3XRIL: monitor: getChannelCtxbyProxy missing");
        return NULL;
    }
    struct m3x_ctx_snap last[4];
    memset(last, 0, sizeof(last));
    unsigned long last_change[4] = {0, 0, 0, 0};
    for (;;) {
        usleep(100 * 1000);
        unsigned long now = m3x_mono_ms();
        for (int proxy = 0; proxy <= 3; proxy++) {
            void* ctx = get_ctx(proxy);
            if (ctx == NULL) {
                continue;
            }
            struct m3x_ctx_snap s;
            m3x_ctx_read(ctx, &s);
            if (s.id < 0 || s.id > 64 || s.fd < -1 || s.fd > 1024) {
                continue; /* not a real channel ctx (defensive) */
            }
            if (memcmp(&s, &last[proxy], sizeof(s)) != 0) {
                if (last[proxy].valid) {
                    ALOGI("M3XRIL: MON ch%d px%d id=%d fd=%d reader=%lu sender=%lu pend=%p "
                          "type=%d prefix=%p f8=%d dt=%lums",
                          s.id, proxy, s.id, s.fd, s.reader, s.sender, (void*)s.pend,
                          s.type, (void*)s.prefix, s.f8,
                          last_change[proxy] ? now - last_change[proxy] : 0UL);
                }
                last[proxy] = s;
                last_change[proxy] = now;
            } else if (s.sender != 0 && now - last_change[proxy] > 3000UL &&
                       ((now - last_change[proxy]) / 3000UL) !=
                       ((now - 100UL - last_change[proxy]) / 3000UL)) {
                ALOGI("M3XRIL: MON ch%d px%d STUCK %lums sender=%lu pend=%p type=%d f8=%d",
                      s.id, proxy, now - last_change[proxy], s.sender, (void*)s.pend,
                      s.type, s.f8);
            }
        }
    }
    return NULL;
}

static void shim_onRequestComplete(void* t, int e, void* response, size_t responselen) {
    ALOGI("RILSHIM: onRequestComplete t=%p e=%d len=%zu", t, e, responselen);
    if (s_aosp_env != NULL && s_aosp_env->OnRequestComplete != NULL) {
        s_aosp_env->OnRequestComplete(t, e, response, responselen);
    }
}

static void shim_onUnsolicitedResponse(int unsolResponse, const void* data, size_t datalen) {
    ALOGI("RILSHIM: onUnsolicitedResponse id=%d len=%zu", unsolResponse, datalen);
    if (s_aosp_env != NULL && s_aosp_env->OnUnsolicitedResponse != NULL) {
        s_aosp_env->OnUnsolicitedResponse(unsolResponse, data, datalen);
    }
}

static void shim_requestTimedCallback(void (*callback)(void*), void* param,
                                      const struct timeval* relativeTime) {
    if (s_aosp_env != NULL && s_aosp_env->RequestTimedCallback != NULL) {
        s_aosp_env->RequestTimedCallback(callback, param, relativeTime);
    }
}

static void shim_requestProxyTimedCallback(void (*callback)(void*), void* param,
                                           const struct timeval* relativeTime, int proxyId) {
    (void)proxyId; /* single channel: proxy id carries no extra routing info */
    shim_requestTimedCallback(callback, param, relativeTime);
}

static int shim_queryMyChannelId(void* t) {
    static int logCount = 0;
    if (logCount < 16) {
        logCount++;
        ALOGI("RILSHIM: queryMyChannelId t=%p -> 0", t);
    }
    (void)t;
    return 0; /* RIL_SOCKET_1 / single SIM slot */
}

static int shim_queryMyProxyIdByThread(void) {
    return 0;
}

static struct mtk_ril_env s_mtk_env = {
    shim_onRequestComplete,
    shim_onUnsolicitedResponse,
    shim_requestTimedCallback,
    shim_requestProxyTimedCallback,
    shim_queryMyChannelId,
    shim_queryMyProxyIdByThread,
};


/* Q / MTK-A6 shared prefix of RIL_RadioFunctions.  We hand rild a wrapped
 * copy so every request / state query is observable. */
struct m3x_radio_functions {
    int version;
    void (*onRequest)(int request, void* data, size_t datalen, void* t);
    int (*onStateRequest)(void);
    int (*supports)(int requestCode);
    void (*cancel)(void* t);
    const char* (*getVersion)(void);
};

static const struct m3x_radio_functions* s_vendor_funcs = NULL;
static struct m3x_radio_functions s_wrapped_funcs;

static void m3x_onRequest(int request, void* data, size_t datalen, void* t) {
    if (request != 14 /* SIM_IO, noisy */) {
        ALOGI("M3XRIL: onRequest id=%d datalen=%zu token=%p", request, datalen, t);
    }
    m3x_rebind_at_channel_owner();
    if (s_vendor_funcs != NULL && s_vendor_funcs->onRequest != NULL) {
        s_vendor_funcs->onRequest(request, data, datalen, t);
    }
}

static int m3x_onStateRequest(void) {
    int state = -1;
    if (s_vendor_funcs != NULL && s_vendor_funcs->onStateRequest != NULL) {
        state = s_vendor_funcs->onStateRequest();
    }
    ALOGI("M3XRIL: onStateRequest -> %d", state);
    return state;
}

static int m3x_supports(int requestCode) {
    if (s_vendor_funcs != NULL && s_vendor_funcs->supports != NULL) {
        return s_vendor_funcs->supports(requestCode);
    }
    return 0;
}

static void m3x_cancel(void* t) {
    if (s_vendor_funcs != NULL && s_vendor_funcs->cancel != NULL) {
        s_vendor_funcs->cancel(t);
    }
}

static const char* m3x_getVersion(void) {
    if (s_vendor_funcs != NULL && s_vendor_funcs->getVersion != NULL) {
        return s_vendor_funcs->getVersion();
    }
    return "m3x";
}

/*
 * mtk-ril.so -> libmal.so: mal_nw_set_data_state() is called from
 * combineAttachAndFollowOn() on the RADIO_POWER=1 path.  It sends MAL event
 * 806 to mtkmal and blocks in mdfx_conn_send_recv() waiting for reply 807;
 * the A6 mtkmal/libmdfx never answers (no 806 handler on the daemon side), so
 * the rild main thread (the one that also executes every onRequest) hangs
 * forever inside requestRadioPower().  The caller ignores the return value,
 * so short-circuit it here (this shim is loaded RTLD_GLOBAL before mtk-ril,
 * so the PLT lookup picks this symbol).
 */
int mal_nw_set_data_state(int state) {
    ALOGI("M3XRIL: [stub] mal_nw_set_data_state(%d) -> 0", state);
    return 0;
}

/*
 * Diagnostic interposition: log every single-line AT command issued by
 * mtk-ril and its return code.  mtk-ril.so is dlopen'd RTLD_LOCAL while this
 * shim is in the global scope, so its PLT call for its own exported
 * at_send_command_singleline() resolves here first.
 */
int at_send_command_singleline(const char* command, const char* responsePrefix,
                               void** pp_outResponse, void* channelCtx) {
    typedef int (*fn_t)(const char*, const char*, void**, void*);
    static fn_t real = NULL;
    if (real == NULL && s_vendor_handle != NULL) {
        real = (fn_t)dlsym(s_vendor_handle, "at_send_command_singleline");
    }
    int ret = real ? real(command, responsePrefix, pp_outResponse, channelCtx) : -99;
    ALOGI("M3XRIL: AT1 cmd=\"%.48s\" prefix=\"%.24s\" ctx=%p -> %d",
          command ? command : "(null)", responsePrefix ? responsePrefix : "(null)",
          channelCtx, ret);
    shimlog("AT1 cmd=\"%.48s\" ctx=%p real=%p ret=%d\n",
            command ? command : "(null)", channelCtx, (void*)real, ret);
    return ret;
}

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
        s_vendor_handle = handle;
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

    s_aosp_env = (const struct aosp_ril_env*)env;
    ALOGI("RILSHIM: calling vendor RIL init %p (argc=%d) aosp_env=%p mtk_env=%p",
          init_fn, argc, (const void*)env, (const void*)&s_mtk_env);
    const struct RIL_RadioFunctions* funcs =
            init_fn((const struct RIL_Env*)&s_mtk_env, argc, argv);
    ALOGI("RILSHIM: vendor RIL init returned %p (version=%d)",
          funcs, funcs ? *(const int*)funcs : -1);
    if (funcs == NULL) {
        return NULL;
    }
    s_vendor_funcs = (const struct m3x_radio_functions*)funcs;
    {
        pthread_t mon;
        if (pthread_create(&mon, NULL, m3x_ctx_monitor, NULL) == 0) {
            pthread_detach(mon);
            ALOGI("M3XRIL: ctx monitor started");
        }
    }
    /*
     * mtk-ril starts in RADIO_STATE_UNAVAILABLE (1, static .data init) and
     * its channel-init thread only leaves that state after the AT bring-up
     * (AT+CPIN?/AT+CIMI/... via gsm0710muxd) has finished, which takes about
     * a second.  Framework's first RIL requests arrive the moment we register
     * the HIDL service; with state==UNAVAILABLE the vendor dispatcher rejects
     * RADIO_POWER with RADIO_NOT_AVAILABLE and the framework then sits at
     * RADIO_STATE_UNAVAILABLE forever (it never re-sends RADIO_POWER).
     * So hold RIL_Init until the vendor state leaves UNAVAILABLE (or ~25s).
     */
    {
        typedef int (*get_radio_state_fn)(int);
        get_radio_state_fn getState = (get_radio_state_fn)dlsym(handle, "getRadioState");
        if (getState != NULL) {
            int waited = 0;
            int last = -100;
            int st = getState(0);
            while (st == 1 && waited < 25000) {
                usleep(200 * 1000);
                waited += 200;
                st = getState(0);
                if (st != last) {
                    ALOGI("M3XRIL: radio state -> %d after %d ms wait", st, waited);
                    last = st;
                }
            }
            ALOGI("M3XRIL: RIL_Init wait done: state=%d waited=%d ms", st, waited);
        } else {
            ALOGE("M3XRIL: getRadioState not found in mtk-ril.so");
        }
    }

    s_wrapped_funcs.version = s_vendor_funcs->version;
    s_wrapped_funcs.onRequest = m3x_onRequest;
    s_wrapped_funcs.onStateRequest = m3x_onStateRequest;
    s_wrapped_funcs.supports = m3x_supports;
    s_wrapped_funcs.cancel = m3x_cancel;
    s_wrapped_funcs.getVersion = m3x_getVersion;
    return (const struct RIL_RadioFunctions*)&s_wrapped_funcs;
}