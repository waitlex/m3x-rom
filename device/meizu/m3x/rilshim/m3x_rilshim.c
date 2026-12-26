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
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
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

/*
 * GOT patching.
 *
 * mtk-ril.so links libmal.so directly (DT_NEEDED), so its PLT lookup for
 * mal_nw_set_data_state() finds libmal's definition inside mtk-ril's own
 * local group before it ever looks at the global scope where this shim
 * lives.  That is why the plain mal_nw_set_data_state() stub below was never
 * called and rild's main thread still ended up in
 * requestRadioPower -> combineAttachAndFollowOn -> mal_nw_set_data_state ->
 * mdfx_conn_send_recv (waiting forever for a MAL reply that the A6 daemon
 * never sends), blocking the whole IRadio service.
 *
 * Fix: after dlopen(mtk-ril.so) walk its PT_DYNAMIC / .rela.plt, find the
 * JUMP_SLOT relocations by symbol name and overwrite the GOT entry so the
 * PLT call lands in our function instead.
 */
static uintptr_t m3x_dyn_ptr(uintptr_t base, uintptr_t v) {
    return v < base ? base + v : v;
}

struct m3x_got_patch {
    const char* obj;   /* substring of dlpi_name */
    const char* sym;
    void* fn;
    int patched;
};

static int m3x_got_patch_cb(struct dl_phdr_info* info, size_t sz, void* data) {
    (void)sz;
    struct m3x_got_patch* p = (struct m3x_got_patch*)data;
    if (info->dlpi_name == NULL || strstr(info->dlpi_name, p->obj) == NULL) {
        return 0;
    }
    uintptr_t base = (uintptr_t)info->dlpi_addr;
    const Elf64_Dyn* dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn*)(base + info->dlpi_phdr[i].p_vaddr);
            break;
        }
    }
    if (dyn == NULL) {
        return 0;
    }
    uintptr_t symtab = 0, strtab = 0, jmprel = 0;
    size_t pltrelsz = 0;
    for (const Elf64_Dyn* d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_SYMTAB: symtab = (uintptr_t)d->d_un.d_ptr; break;
            case DT_STRTAB: strtab = (uintptr_t)d->d_un.d_ptr; break;
            case DT_JMPREL: jmprel = (uintptr_t)d->d_un.d_ptr; break;
            case DT_PLTRELSZ: pltrelsz = (size_t)d->d_un.d_val; break;
            case DT_SYMENT: break;
            default: break;
        }
    }
    if (!symtab || !strtab || !jmprel || !pltrelsz) {
        return 0;
    }
    symtab = m3x_dyn_ptr(base, symtab);
    strtab = m3x_dyn_ptr(base, strtab);
    jmprel = m3x_dyn_ptr(base, jmprel);
    const Elf64_Sym* syms = (const Elf64_Sym*)symtab;
    const char* strs = (const char*)strtab;
    const Elf64_Rela* relas = (const Elf64_Rela*)jmprel;
    size_t n = pltrelsz / sizeof(Elf64_Rela);
    long pagesz = sysconf(_SC_PAGESIZE);
    for (size_t i = 0; i < n; i++) {
        unsigned type = ELF64_R_TYPE(relas[i].r_info);
        if (type != R_AARCH64_JUMP_SLOT) {
            continue;
        }
        unsigned sidx = ELF64_R_SYM(relas[i].r_info);
        const char* name = strs + syms[sidx].st_name;
        if (strcmp(name, p->sym) != 0) {
            continue;
        }
        void** slot = (void**)(base + relas[i].r_offset);
        uintptr_t pg = ((uintptr_t)slot) & ~((uintptr_t)pagesz - 1);
        if (mprotect((void*)pg, (size_t)pagesz, PROT_READ | PROT_WRITE) == 0) {
            void* old = *slot;
            *slot = p->fn;
            __builtin___clear_cache((char*)slot, (char*)slot + sizeof(void*));
            mprotect((void*)pg, (size_t)pagesz, PROT_READ);
            ALOGI("M3XRIL: GOT patch %s@%p: %p -> %p", p->sym, (void*)slot, old, p->fn);
            p->patched = 1;
        } else {
            ALOGE("M3XRIL: GOT patch mprotect failed for %s: %s", p->sym, strerror(errno));
        }
        break;
    }
    return 1; /* stop iterating */
}

static void m3x_patch_got(const char* obj, const char* sym, void* fn) {
    struct m3x_got_patch p = { obj, sym, fn, 0 };
    dl_iterate_phdr(m3x_got_patch_cb, &p);
    if (!p.patched) {
        ALOGE("M3XRIL: GOT patch failed: %s not found in %s", sym, obj);
    }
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

int mal_nw_set_data_state(int state);
int at_send_command_singleline(const char* command, const char* responsePrefix,
                               void** pp_outResponse, void* channelCtx);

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
    typedef int (*get_rs_fn)(int);
    get_rs_fn getRs = (get_rs_fn)dlsym(s_vendor_handle, "getRadioState");
    unsigned long lastPoll = 0;
    int lastRs = -100;
    for (;;) {
        usleep(100 * 1000);
        unsigned long now = m3x_mono_ms();
        if (getRs != NULL && now - lastPoll >= 2000UL) {
            lastPoll = now;
            int rs = getRs(0);
            if (rs != lastRs) {
                ALOGI("M3XRIL: POLL radioState=%d", rs);
                lastRs = rs;
            }
        }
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

/* token -> request id, so onRequestComplete can tell which response it got */
static struct { void* tok; int req; } s_tokmap[64];
static pthread_mutex_t s_tokmu = PTHREAD_MUTEX_INITIALIZER;

static void m3x_tok_set(void* t, int req) {
    pthread_mutex_lock(&s_tokmu);
    int slot = -1;
    for (int i = 0; i < 64; i++) {
        if (s_tokmap[i].tok == t) { slot = i; break; }
        if (s_tokmap[i].tok == NULL && slot < 0) slot = i;
    }
    if (slot >= 0) { s_tokmap[slot].tok = t; s_tokmap[slot].req = req; }
    pthread_mutex_unlock(&s_tokmu);
}

static int m3x_tok_get(void* t) {
    int req = -1;
    pthread_mutex_lock(&s_tokmu);
    for (int i = 0; i < 64; i++) {
        if (s_tokmap[i].tok == t) { req = s_tokmap[i].req; s_tokmap[i].tok = NULL; break; }
    }
    pthread_mutex_unlock(&s_tokmu);
    return req;
}

static void shim_onRequestComplete(void* t, int e, void* response, size_t responselen) {
    int req = m3x_tok_get(t);
    ALOGI("RILSHIM: onRequestComplete t=%p req=%d e=%d len=%zu", t, req, e, responselen);
    /* dump GET_SIM_STATUS payload: response is the vendor's Parcel (A6 layout:
     * mData at +0, mDataSize at +8, mDataPos at +0x18). */
    if (req == 1 && e == 0 && response != NULL && responselen <= 512) {
        static int simdump = 0;
        if (simdump < 2) {
            simdump++;
            const uint8_t* o = (const uint8_t*)response;
            static const char hx[] = "0123456789abcdef";
            for (size_t off = 0; off < responselen; off += 64) {
                char h[129];
                size_t n = responselen - off < 64 ? responselen - off : 64;
                for (size_t i = 0; i < n; i++) {
                    h[2 * i] = hx[(o[off + i] >> 4) & 0xf];
                    h[2 * i + 1] = hx[o[off + i] & 0xf];
                }
                h[2 * n] = 0;
                ALOGI("M3XRIL: SIMSTAT[%zu]=%s", off, h);
            }
        }
    }
    /*
     * RIL_REQUEST_GET_SIM_STATUS: vendor returns a flat RIL_CardStatus_v6
     * (408 bytes): card_state, universal_pin_state, gsm/cdma/ims app indexes,
     * num_applications, applications[8].  MTK's A6 mtk-ril fills the unused
     * cdma/ims app indexes with 8 (MAX_NUM_APPS) instead of -1; AOSP Q's
     * radio::getIccCardStatusResponse rejects any index >= num_applications
     * ("Invalid response" -> framework INVALID_RESPONSE, UiccController
     * "No UICC").  Normalise those indexes to -1.
     */
    uint8_t simfix[416] __attribute__((aligned(16)));
    void* resp = response;
    if (req == 1 && e == 0 && response != NULL && responselen == 408) {
        memcpy(simfix, response, 408);
        int32_t* f = (int32_t*)simfix;
        int32_t num = f[5];
        if (num < 0 || num > 8) num = 0;
        for (int k = 2; k <= 4; k++) {
            if (f[k] >= num || f[k] < -1) {
                ALOGI("M3XRIL: SIMSTAT index[%d]=%d -> -1 (num=%d)", k, f[k], num);
                f[k] = -1;
            }
        }
        f[5] = num;
        resp = simfix;
        ALOGI("M3XRIL: SIMSTAT card_state=%d upin=%d idx=%d/%d/%d num=%d "
              "app0 type=%d state=%d perso=%d pin1rep=%d pin1=%d pin2=%d",
              f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[14], f[15], f[16]);
    }
    if ((req == 20 || req == 21 || req == 22 || req == 19) && e == 0 && response != NULL &&
        responselen > 0 && responselen <= 128) {
        static int dumpcnt[32];
        int di = req < 32 ? req : 31;
        if (dumpcnt[di] < 2) {
            dumpcnt[di]++;
            char** arr = (char**)response;
            int nptr = (int)(responselen / 8);
            if (nptr > 16) nptr = 16;
            ALOGI("M3XRIL: RESP%d len=%zu nptr=%d", req, responselen, nptr);
            for (int i = 0; i < nptr; i++) {
                unsigned long pv = (unsigned long)arr[i];
                /* A6 fills unused/numeric slots with arbitrary values (seen
                 * 0x63ffffffff, 0x4300000000). Only dereference if the page
                 * is actually mapped in our address space (msync probe). */
                if (pv >= 0x10000UL && pv < 0x800000000000UL &&
                    msync((void*)(pv & ~0xfffUL), 4096, MS_ASYNC) == 0) {
                    char buf[33];
                    int k = 0;
                    for (; k < 32; k++) { char c = arr[i][k]; if (!c) break; buf[k] = (c >= 32 && c < 127) ? c : '?'; }
                    buf[k] = 0;
                    ALOGI("M3XRIL: RESP%d[%d]=%p \"%s\"", req, i, (void*)pv, buf);
                } else {
                    ALOGI("M3XRIL: RESP%d[%d]=0x%lx", req, i, pv);
                }
            }
        }
    }
    /*
     * AOSP Q response shape fixes:
     *  - VOICE_REGISTRATION_STATE (req 20): A6 mtk-ril returns 14 strings (112
     *    bytes); Q's radio::getVoiceRegistrationStateResponse demands
     *    responselen == 15*8 (120) and reads up to response[14] (NULL-safe).
     *    Pad the array with a trailing NULL.
     *  - OPERATOR (req 22): mtk-ril's short path returns a single numeric
     *    string (8 bytes) for "+EOPS:" results; Q's getOperatorResponse
     *    demands 3 pointers {alphaLong, alphaShort, numeric} (24 bytes).
     *    Wrap the numeric into {"", "", numeric}.
     */
    static char* const s_empty = "";
    char* regfix[16] __attribute__((aligned(16)));
    char* opfix[4] __attribute__((aligned(16)));
    if (req == 20 && e == 0 && response != NULL && responselen == 112) {
        char** in = (char**)response;
        for (int i = 0; i < 14; i++) regfix[i] = in[i];
        regfix[14] = NULL;
        regfix[15] = NULL;
        resp = regfix;
        responselen = 120;
        ALOGI("M3XRIL: REGFIX padded voice reg state 14->15 entries");
    } else if (req == 22 && e == 0 && response != NULL && responselen == 8) {
        char** in = (char**)response;
        opfix[0] = (char*)s_empty;
        opfix[1] = (char*)s_empty;
        opfix[2] = in[0];
        resp = opfix;
        responselen = 24;
        ALOGI("M3XRIL: OPFIX wrapped single operator string");
    }
    /*
     * SIGNAL_STRENGTH (req 19): mtk-ril (MTK A6, Android 8.1 base) returns a
     * 68-byte (17 int) RIL signal-strength array; Q's libril
     * radio::getSignalStrengthResponse() only accepts sizeof(RIL_SignalStrength_v10)
     * (56 B, 14 int) or v8 and otherwise replies INVALID_RESPONSE, so the
     * framework never sees any signal (mLte rsrp=INT_MAX, status bar 0 bars).
     * The vendor layout is v10 (gw 2 + cdma 2 + evdo 3 + lte 6 + tdscdma 1 =
     * 14 ints: int0-1 gw{ss,ber}, 2-3 cdma{dbm,ecio}, 4-6 evdo{dbm,ecio,snr},
     * 7 lte.ss, 8 lte.rsrp, 9 lte.rsrq, 10 lte.rssnr, 11 lte.cqi,
     * 12 lte.timingAdvance, 13 tdscdma.rscp) with MTK extras appended.
     * Log the raw 17 ints for the first few calls and trim to v10.
     */
    int ssfix[14] __attribute__((aligned(16)));
    if (req == 19 && e == 0 && response != NULL && responselen == 68) {
        const int* iv = (const int*)response;
        static int ssdump = 0;
        if (ssdump < 6) {
            ssdump++;
            ALOGI("M3XRIL: SSRAW17 %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d",
                  iv[0], iv[1], iv[2], iv[3], iv[4], iv[5], iv[6], iv[7], iv[8],
                  iv[9], iv[10], iv[11], iv[12], iv[13], iv[14], iv[15], iv[16]);
        }
        for (int i = 0; i < 14; i++) ssfix[i] = iv[i];
        resp = ssfix;
        responselen = sizeof(ssfix);
        if (ssdump <= 6) ALOGI("M3XRIL: SSFIX trimmed 68->56");
    }
    if (s_aosp_env != NULL && s_aosp_env->OnRequestComplete != NULL) {
        s_aosp_env->OnRequestComplete(t, e, resp, responselen);
    }
}

static int s_unsolCnt = 0;

static void shim_onUnsolicitedResponse(int unsolResponse, const void* data, size_t datalen) {
    if (s_unsolCnt < 300) {
        s_unsolCnt++;
        ALOGI("RILSHIM: onUnsolicitedResponse id=%d len=%zu", unsolResponse, datalen);
    }
    /* MTK vendor URCs (e.g. 3015 = +PSBEARER/+CEREG data-reg state change)
     * are unknown to AOSP's unsol dispatcher ("unsupported unsolicited
     * response code"), so the framework never re-polls registration after
     * the LTE PDN comes up. Translate 3015 into AOSP's standard
     * RIL_UNSOL_RESPONSE_NETWORK_STATE_CHANGED (1002, no payload) so
     * ServiceStateTracker polls again and picks up the registered state. */
    if (unsolResponse == 3015) {
        ALOGI("RILSHIM: map vendor unsol 3015 -> 1002 (network state changed)");
        if (s_aosp_env != NULL && s_aosp_env->OnUnsolicitedResponse != NULL) {
            s_aosp_env->OnUnsolicitedResponse(1002, NULL, 0);
        }
        return;
    }
    if (s_aosp_env != NULL && s_aosp_env->OnUnsolicitedResponse != NULL) {
        s_aosp_env->OnUnsolicitedResponse(unsolResponse, data, datalen);
    }
}

/*
 * mtk-ril.so imports RIL_onUnsolicitedResponseSocket from librilmtk.so (in its
 * own DT_NEEDED group) and hands URCs to MTK's socket-based transport, which
 * has no reader in the AOSP rild setup - so the framework never saw a single
 * unsolicited response (no radio-state / reg-state / signal-strength /
 * in-service notifications).  GOT-patch that import so URCs go straight to
 * AOSP rild's OnUnsolicitedResponse instead.
 */
static int shim_onUnsolSocket(int unsolResponse, const void* data, size_t datalen, int socketId) {
    (void)socketId;
    shim_onUnsolicitedResponse(unsolResponse, data, datalen);
    return 0;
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
    /*
     * A6 mtk-ril has no SIM logical-channel support (no handler for the AOSP
     * request ids 115/116/117) and silently drops them without ever calling
     * OnRequestComplete.  UiccCarrierPrivilegeRules opens a channel to the
     * ARA-D applet right after SIM READY and blocks on it forever, so
     * UiccProfile never reaches LOADED, no SubscriptionInfo records are
     * created (subId -1 everywhere), the framework never sends the attach
     * APN, and the modem stays "searching" with an invalid APN.
     * Reply REQUEST_NOT_SUPPORTED ourselves so the privilege-rule loader
     * falls back to PKCS#15/EF reads (SIM_IO, which the vendor supports).
     */
    if (request == 115 || request == 116 || request == 117) {
        ALOGI("M3XRIL: chan req %d -> REQUEST_NOT_SUPPORTED (A6 has no channel API)",
              request);
        if (s_aosp_env != NULL && s_aosp_env->OnRequestComplete != NULL) {
            s_aosp_env->OnRequestComplete(t, 6 /* RIL_E_REQUEST_NOT_SUPPORTED */, NULL, 0);
        }
        return;
    }
    /*
     * RIL_REQUEST_SET_PREFERRED_NETWORK_TYPE (73) / GET_PREFERRED_NETWORK_TYPE (74).
     *
     * AOSP rild requests 73 right after every RADIO_POWER(on) / SIM ready.  The
     * A6 vendor handler (requestSetPreferredNetworkType, mtk-ril.so 0x47b88)
     * maps the AOSP value 9 (LTE/GSM/WCDMA) to "AT+ERAT=6,4" and sends it
     * whenever the framework asks, even when the modem is already in that
     * mode; the modem answers an ERAT write with a full PS detach + re-attach
     * (+CGEV: NW PDN DEACT/NW DETACH -> +CGEV: ME PDN ACT 0 / +CEREG: 1).  On
     * this modem the re-attach after ERAT never settles: the modem reports
     * +CEREG: 1 + +PSBEARER: 4096,3 but AT+ECSQ returns 255,255,...,32767,-1
     * (no serving-cell measurements) for the whole "registered" period, then
     * 75-110 s later emits +CEREG: 4 + +PSBEARER: 0,0 (no +CGEV detach), camps
     * on a 2G GSM cell of the wrong PLMN (46000) and never re-attaches to LTE
     * until the modem is power-cycled (setprop ctl.restart rild).
     * The modem's own power-on default already selects LTE (it self-attaches
     * to 46011 LTE before rild sends a single request, with valid ECSQ), so
     * answer 73/74 locally: the modality never changes and AT+ERAT is not
     * written after boot.  (The vendor's only other use of the cached preferred
     * type is requestGetPreferredNetworkType itself, so nothing stale leaks.)
     */
    if (request == 73 || request == 74) {
        static int s_pref_net = 9; /* RILConstants NETWORK_MODE_LTE_GSM_WCDMA */
        if (request == 73) {
            if (data != NULL && datalen >= sizeof(int)) {
                s_pref_net = *(const int*)data;
            }
            ALOGI("M3XRIL: req73 preferred network type=%d -> swallowed (no AT+ERAT)",
                  s_pref_net);
            if (s_aosp_env != NULL && s_aosp_env->OnRequestComplete != NULL) {
                s_aosp_env->OnRequestComplete(t, 0, NULL, 0);
            }
        } else {
            int v = s_pref_net;
            ALOGI("M3XRIL: req74 preferred network type -> %d", v);
            if (s_aosp_env != NULL && s_aosp_env->OnRequestComplete != NULL) {
                s_aosp_env->OnRequestComplete(t, 0, &v, sizeof(v));
            }
        }
        return;
    }
    m3x_tok_set(t, request);
    m3x_rebind_at_channel_owner();
    /*
     * RIL_REQUEST_SET_INITIAL_ATTACH_APN (111): AOSP rild sends the 40-byte
     * RIL_InitialAttachApn (apn, protocol, authtype, username, password), but
     * A6 mtk-ril expects the MTK-extended layout with two extra trailing
     * fields: char* operatorNumeric (+0x28) and int canHandleIms (+0x30).
     * Reading past the AOSP buffer made it see garbage operatorNumeric, log
     * "current SIM operator numeric is different from the parameter, skip
     * setting attach APN" and fail with GENERIC_FAILURE, so the modem kept
     * the invalid placeholder APN and never attached (endless +EAPN URCs).
     * Append those two fields ourselves.
     */
    if (request == 27 && data != NULL && datalen == 7 * sizeof(void*)) {
        /* AOSP Q (vendor version<=14) sends SETUP_DATA_CALL as 7 strings:
         * [radioTech+2, profileId, apn, user, password, authType, protocol].
         * A6's requestSetupDataCall accepts only 8 (or 17/18) params and
         * otherwise rejects with GENERIC_FAILURE ("requestSetupData with
         * incorrect parameters, requestParamNumber=7"). Append a duplicate
         * of the protocol field to satisfy the count; the extra slot is not
         * used by A6's 8-param path. */
        const char** in27 = (const char**)data;
        static const char* grown27[8];
        for (int i = 0; i < 7; i++) grown27[i] = in27[i];
        /* The framework asks for IPV6-only on ctlte (apns-conf protocol),
         * but the attach bearer the modem already has on ctlte is IPV4V6 and
         * AT+CGACT=1,1 for the IPV6-only CID fails with +CME ERROR: 3695.
         * Ask for IPV4V6 so the vendor RIL can match/reuse the existing
         * default bearer (or activate a dual-stack CID). */
        if (in27[6] != NULL && strcmp(in27[6], "IPV6") == 0) {
            ALOGI("M3XRIL: req27 protocol IPV6 -> IPV4V6 (match attach bearer)");
            grown27[6] = "IPV4V6";
        }
        grown27[7] = grown27[6];
        ALOGI("M3XRIL: req27 pad 7->8 apn=%s user=%s protocol=%s rat=%s",
              in27[2] ? in27[2] : "(null)", in27[3] ? in27[3] : "(null)",
              grown27[6] ? grown27[6] : "(null)", in27[0] ? in27[0] : "(null)");
        data = (void*)grown27;
        datalen = sizeof(grown27);
    }
    if (request == 111) {
        struct aosp_iaa {
            const char* apn;
            const char* protocol;
            int authtype;
            int _pad;
            const char* username;
            const char* password;
        };
        struct mtk_iaa {
            const char* apn;
            const char* protocol;
            int authtype;
            int _pad;
            const char* username;
            const char* password;
            const char* operatorNumeric;
            int canHandleIms;
            int _pad2;
        };
        static char s_opnum[PROP_VALUE_MAX];
        struct mtk_iaa out;
        memset(&out, 0, sizeof(out));
        /* The AOSP 40-byte layout is an exact prefix of the MTK layout, so a
         * byte copy is both simplest and immune to optimizer dead-store
         * elimination seen with field-by-field assignment here. */
        if (data != NULL && datalen >= 40) {
            memcpy(&out, data, 40);
        }
        s_opnum[0] = 0;
        __system_property_get("gsm.sim.operator.numeric", s_opnum);
        /* A6 dereferences username/password unconditionally (ldrb [x1]);
         * framework passes NULL for empty fields -> feed empty strings. */
        if (out.username == NULL) out.username = "";
        if (out.password == NULL) out.password = "";
        out.operatorNumeric = s_opnum;
        out.canHandleIms = 1;
        ALOGI("M3XRIL: req111 aosp(%zu) -> mtk(%zu) apn=%s proto=%s op=%s",
              datalen, sizeof(out), out.apn ? out.apn : "(null)",
              out.protocol ? out.protocol : "(null)", s_opnum);
        data = &out;
        datalen = sizeof(out);
    }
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

static volatile long long s_last_at_ns = 0;
/* one-shot AT command override (triggered by /data/local/tmp/m3x_at): the next
 * AT+ECSQ singleline query is replaced by this command (executed on the
 * vendor's own channel thread, with a non-NULL prefix). */
static char s_at_override[192];
static int s_at_override_pending = 0;
static void m3x_take_at_override(void) {
    int fd = open("/data/local/tmp/m3x_at", O_RDONLY);
    if (fd < 0) return;
    char b[192];
    ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    int tfd = open("/data/local/tmp/m3x_at", O_WRONLY | O_TRUNC);
    if (tfd >= 0) close(tfd);
    unlink("/data/local/tmp/m3x_at");
    if (n <= 0) return;
    b[n] = 0;
    while (n > 0 && (b[n-1] == '\n' || b[n-1] == '\r' || b[n-1] == ' ')) b[--n] = 0;
    if (n == 0) return;
    strncpy(s_at_override, b, sizeof(s_at_override) - 1);
    s_at_override[sizeof(s_at_override) - 1] = 0;
    s_at_override_pending = 1;
    ALOGI("M3XRIL: ATOVR queued cmd=\"%.120s\" tid=%lu", s_at_override,
          (unsigned long)pthread_self());
}
static long long m3x_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void* s_last_at_ctx = NULL;
static int (*s_real_at1)(const char*, const char*, void**, void*) = NULL;

/* Dump an mtk-ril ATResponse (success@0, p_intermediate@0x10; ATLine: next@0, line@8). */
static void m3x_dump_atrsp(const char* command, void* r) {
    if (r == NULL) {
        ALOGI("M3XRIL: ATRSP cmd=\"%.32s\" rsp=NULL", command ? command : "(null)");
        return;
    }
    int ok = *(int*)r;
    void* it = *(void**)((char*)r + 0x10);
    ALOGI("M3XRIL: ATRSP cmd=\"%.32s\" success=%d it=%p", command ? command : "(null)", ok, it);
    for (int k = 0; it != NULL && k < 12; k++) {
        char* s = *(char**)((char*)it + 8);
        if (s != NULL) ALOGI("M3XRIL: ATRSP   line=\"%.120s\"", s);
        else ALOGI("M3XRIL: ATRSP   line=NULL");
        it = *(void**)it;
    }
}

/*
 * Diagnostic AT shell: `echo 'AT+COPS?' > /data/local/tmp/m3x_at` makes the
 * shim issue that command on the main AT channel and log the response lines
 * (file is consumed).  Uses the channel ctx captured from mtk-ril's own calls.
 */
static void m3x_at_shell_run(char* line) {
    void* ctx = s_last_at_ctx;
    if (ctx == NULL || s_real_at1 == NULL) {
        ALOGI("M3XRIL: ATSH no ctx/real yet (ctx=%p real=%p)", ctx, (void*)s_real_at1);
        return;
    }
    void* resp = NULL;
    /* NOTE: responsePrefix must not be NULL - mtk-ril's AT_DUMP dereferences
     * ctx->prefix unconditionally on some branches (strStartsWith(NULL)). */
    /* at_send_command_full() rejects with -5 when the channel is busy
     * ("Occupied Thread") - retry a few times. */
    int ret = -99;
    for (int attempt = 0; attempt < 15; attempt++) {
        resp = NULL;
        ret = s_real_at1(line, "+", &resp, ctx);
        if (ret == 0) break;
        usleep(250 * 1000);
    }
    ALOGI("M3XRIL: ATSH cmd=\"%.120s\" -> %d", line, ret);
    m3x_dump_atrsp(line, resp);
    /* best effort: let mtk-ril free it through its own at_response_free */
    if (resp != NULL) {
        typedef void (*free_fn)(void*);
        free_fn ff = (free_fn)dlsym(s_vendor_handle, "at_response_free");
        if (ff != NULL) ff(resp);
    }
}

static void* m3x_at_shell(void* arg) {
    (void)arg;
    for (;;) {
        usleep(250 * 1000);
        int fd = open("/data/local/tmp/m3x_at", O_RDONLY);
        if (fd < 0) continue;
        char cmd[1024];
        ssize_t n = read(fd, cmd, sizeof(cmd) - 1);
        close(fd);
        /* consume the file: truncate first (unlink has been seen to fail) */
        int tfd = open("/data/local/tmp/m3x_at", O_WRONLY | O_TRUNC);
        if (tfd >= 0) close(tfd);
        unlink("/data/local/tmp/m3x_at");
        if (n <= 0) continue;
        cmd[n] = 0;
        /* several commands may be queued, one per line */
        char* save = NULL;
        for (char* line = strtok_r(cmd, "\r\n", &save); line != NULL;
             line = strtok_r(NULL, "\r\n", &save)) {
            while (*line == ' ' || *line == '\t') line++;
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == ' ' || line[l - 1] == '\t')) line[--l] = 0;
            if (l == 0) continue;
            /* wait up to ~6 s for the first AT call to have happened */
            for (int w = 0; w < 30 && (s_last_at_ctx == NULL || s_real_at1 == NULL); w++)
                usleep(200 * 1000);
            m3x_at_shell_run(line);
        }
    }
    return NULL;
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
    static int s_ovr_this_call = 0;
    s_ovr_this_call = 0;
    if (s_at_override_pending == 0) m3x_take_at_override();
    if (s_at_override_pending && command != NULL &&
        (strcmp(command, "AT+ECSQ") == 0 || strcmp(command, "AT+CREG?") == 0)) {
        command = s_at_override;
        responsePrefix = "+";
        s_at_override_pending = 0;
        s_ovr_this_call = 1;
        ALOGI("M3XRIL: ATOVR issuing cmd=\"%.120s\" tid=%lu", command,
              (unsigned long)pthread_self());
    }
    int ret = real ? real(command, responsePrefix, pp_outResponse, channelCtx) : -99;
    s_last_at_ns = m3x_now_ns();
    ALOGI("M3XRIL: AT1 cmd=\"%.48s\" prefix=\"%.24s\" ctx=%p -> %d",
          command ? command : "(null)", responsePrefix ? responsePrefix : "(null)",
          channelCtx, ret);
    shimlog("AT1 cmd=\"%.48s\" ctx=%p real=%p ret=%d\n",
            command ? command : "(null)", channelCtx, (void*)real, ret);
    s_last_at_ctx = channelCtx;
    s_real_at1 = real;
    /*
     * Diagnostic: dump the intermediate response lines ("+CREG: ...") for the
     * network/SIM status queries so the modem's real view is visible.
     */
    if (ret == 0 && pp_outResponse != NULL && command != NULL) {
        static const char* const keep[] = {
            "AT+CREG?", "AT+CGREG?", "AT+CEREG?", "AT+COPS?", "AT+EOPS?",
            "AT+ECSQ", "AT+CPIN?", "AT+CSQ", "AT+EPSQ", "AT+CREG", "AT+CGDCONT?",
            "AT+CGACT?", "AT+CFUN?", "AT+EREG?", "AT+ESIMAPP", "AT+CIREG?",
        };
        int want = 0;
        for (size_t i = 0; i < sizeof(keep) / sizeof(keep[0]); i++) {
            size_t n = strlen(keep[i]);
            if (strncmp(command, keep[i], n) == 0 && (command[n] == 0 || command[n] == '=')) { want = 1; break; }
        }
        if (s_ovr_this_call) want = 1;
        if (want || strstr(command, "=?") != NULL || strncmp(command, "AT+EL", 5) == 0 ||
            strncmp(command, "AT+EM", 5) == 0 || strncmp(command, "AT+EO", 5) == 0 ||
            strncmp(command, "AT+W", 4) == 0 || strncmp(command, "AT+Q", 4) == 0 ||
            strncmp(command, "AT+EG", 5) == 0) m3x_dump_atrsp(command, *pp_outResponse);
    }
    return ret;
}

/*
 * Diagnostic interposition for at_send_command() (used for power/CFUN style
 * commands that go through the fire-and-forget API rather than singleline).
 */
int at_send_command(const char* command, void** pp_outResponse, void* channelCtx) {
    typedef int (*fn_t)(const char*, void**, void*);
    static fn_t real = NULL;
    if (real == NULL && s_vendor_handle != NULL) {
        real = (fn_t)dlsym(s_vendor_handle, "at_send_command");
    }
    int ret = real ? real(command, pp_outResponse, channelCtx) : -99;
    s_last_at_ns = m3x_now_ns();
    ALOGI("M3XRIL: AT0 cmd=\"%.64s\" ctx=%p -> %d", command ? command : "(null)", channelCtx, ret);
    if (pp_outResponse != NULL && command != NULL &&
        (strncmp(command, "AT+CFUN", 7) == 0 || strncmp(command, "AT+EFUN", 7) == 0)) {
        m3x_dump_atrsp(command, *pp_outResponse);
    }
    return ret;
}

/*
 * mtk-ril's isRequestTokFromMAL_EpdgHo() calls getRequestTokID(token), which
 * expects the vendor rild's RequestInfo layout (token -> [0] -> int id) while
 * AOSP's RIL_Token starts with an int serial, so dereferencing it crashes
 * requestSetupDataCall.  We never originate MAL-internal tokens (id 0x3e9),
 * so short-circuit the accessor to -1.
 */
static int m3x_getRequestTokID_stub(void* token) {
    (void)token;
    return -1;
}

/*
 * requestSetupDataCall -> getImsParamInfo -> mal_get_ims_para_info() sends a
 * MAL mailbox request via mdfx_conn_send_recv() and blocks forever waiting
 * for a reply the A6 mtkmal daemon never delivers (same class of deadlock as
 * mal_nw_set_data_state).  Behave like an IMS-less device: report success
 * without touching the caller's config, which is exactly what
 * getImsParamInfo returns when isImsSupport() is false.
 */
static int m3x_mal_get_ims_para_info_stub(int profileId, void* out) {
    (void)profileId;
    (void)out;
    ALOGI("M3XRIL: mal_get_ims_para_info stub -> 0 (no MAL round-trip)");
    return 0;
}

/*
 * After a data call response (success or error) mtk-ril hands the decoded
 * response to libmal via mal_setup_data_call_resp(); libmal then opens an
 * MFI socket to MAL-Daemon and calls mdfx_conn_send_recv(), which blocks
 * forever when the daemon does not answer.  That call runs on the vendor's
 * RIL request dispatcher thread, so every later RIL request (OPERATOR,
 * registration polls, etc.) stalls behind it and the framework freezes with
 * "Unknown network".  MAL only needs this for IMS/epdg, which we do not use;
 * report success immediately.
 */
static int m3x_mal_setup_data_call_resp_stub(void* resp) {
    (void)resp;
    ALOGI("M3XRIL: mal_setup_data_call_resp stub -> 0 (no MAL round-trip)");
    return 0;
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
        /* libmal is in mtk-ril's own dependency group, so PLT lookups for its
         * symbols never reach this shim's global definitions - patch the GOT
         * slots explicitly. */
        m3x_patch_got("mtk-ril.so", "getRequestTokID", (void*)m3x_getRequestTokID_stub);
        m3x_patch_got("mtk-ril.so", "mal_get_ims_para_info", (void*)m3x_mal_get_ims_para_info_stub);
        m3x_patch_got("mtk-ril.so", "mal_setup_data_call_resp", (void*)m3x_mal_setup_data_call_resp_stub);
        m3x_patch_got("mtk-ril.so", "mal_nw_set_data_state", (void*)mal_nw_set_data_state);
        m3x_patch_got("mtk-ril.so", "at_send_command_singleline", (void*)at_send_command_singleline);
        m3x_patch_got("mtk-ril.so", "RIL_onUnsolicitedResponseSocket", (void*)shim_onUnsolSocket);
        m3x_patch_got("mtk-ril.so", "at_send_command", (void*)at_send_command);
        /* Some vendor code paths (e.g. requestSetupDataCallOverIPv6's error
         * path) call the imported RIL_onRequestComplete() directly instead of
         * env->OnRequestComplete.  That import resolves to librilmtk.so's own
         * RIL implementation, which has no AOSP token table and prints
         * "RIL_onRequestComplete: invalid RIL_Token", dropping the response on
         * the floor (framework's DcActivatingState then waits forever because
         * our token lookup doesn't know about it).  Route it through our
         * wrapper so every completion reaches AOSP rild. */
        m3x_patch_got("mtk-ril.so", "RIL_onRequestComplete", (void*)shim_onRequestComplete);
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
        /* AT shell watcher: lets the host inject arbitrary AT commands via
         * /data/local/tmp/m3x_at at any time (at_send_command_singleline from
         * this helper thread is fine as long as the channel is not busy; the
         * shell retries on -5).  Uses the channel ctx captured from mtk-ril's
         * own calls (s_last_at_ctx / s_real_at1). */
        pthread_t shell;
        if (pthread_create(&shell, NULL, m3x_at_shell, NULL) == 0) {
            pthread_detach(shell);
            ALOGI("M3XRIL: AT shell thread started");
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
            int st = getState(0);
            if (s_last_at_ns == 0) s_last_at_ns = m3x_now_ns();
            /*
             * The vendor channel-init thread (initRILChannels) keeps
             * configuring the modem after the radio state already reads OFF
             * (0), and its sequence ends with AT+EFUN=0.  If we return to
             * rild now, the framework's RADIO_POWER(on) runs EFUN=1 right
             * after it and the init thread's trailing EFUN=0 then leaves the
             * modem powered off (CFUN:4) while the state says ON -> endless
             * "searching" with RSSI 255.  So wait until the vendor's AT
             * activity has gone quiet for 600ms.
             */
            while (waited < 25000) {
                long long quiet_ms = (m3x_now_ns() - s_last_at_ns) / 1000000LL;
                if (st != 1 && waited >= 800 && quiet_ms >= 600) break;
                usleep(100 * 1000);
                waited += 100;
                long long cst = getState(0);
                if (cst != st) {
                    st = (int)cst;
                    ALOGI("M3XRIL: radio state -> %d after %d ms wait", st, waited);
                }
            }
            ALOGI("M3XRIL: RIL_Init wait done: state=%d waited=%d ms quiet=%lld ms", st, waited,
                  (m3x_now_ns() - s_last_at_ns) / 1000000LL);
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