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
#include <strings.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>
#include <stddef.h>
#include <setjmp.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <log/log.h>
static void m3x_apn_push(const char* apn);
static const char* m3x_apn_pop(void);

/*
 * librilmtk's RIL_registerSocket() calls exit(-1) whenever one of the fds it
 * wants (rild, mrild2..4, rild-debug, rild-oem, rild-atci, rild-mbim,
 * rild-vsim, rild-mal, rild-mal-at, ...) is missing from the environment.
 * Killing rild over a missing auxiliary socket would take the whole modem
 * down, so trap exit() while the registration call is in flight and turn it
 * into a longjmp back to our wrapper.  Outside that window exit() behaves
 * normally (forwarded to libc).
 */
static sigjmp_buf s_regsock_jmp;
static volatile int s_regsock_active;

void exit(int status) {
    static void (*real_exit)(int);
    if (real_exit == NULL)
        real_exit = (void (*)(int))dlsym(RTLD_NEXT, "exit");
    if (s_regsock_active) {
        s_regsock_active = 0;
        ALOGE("RILSHIM: exit(%d) called inside RIL_registerSocket - aborting registration",
              status);
        siglongjmp(s_regsock_jmp, 1);
    }
    if (real_exit != NULL)
        real_exit(status);
    _exit(status);
}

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
static struct { void* tok; int req; } s_tokmap[256];
static pthread_mutex_t s_tokmu = PTHREAD_MUTEX_INITIALIZER;

static void m3x_tok_set(void* t, int req) {
    pthread_mutex_lock(&s_tokmu);
    int slot = -1;
    for (int i = 0; i < 256; i++) {
        if (s_tokmap[i].tok == t) { slot = i; break; }
        if (s_tokmap[i].tok == NULL && slot < 0) slot = i;
    }
    if (slot >= 0) { s_tokmap[slot].tok = t; s_tokmap[slot].req = req; }
    pthread_mutex_unlock(&s_tokmu);
}

static int m3x_tok_get(void* t) {
    int req = -1;
    pthread_mutex_lock(&s_tokmu);
    for (int i = 0; i < 256; i++) {
        if (s_tokmap[i].tok == t) { req = s_tokmap[i].req; s_tokmap[i].tok = NULL; break; }
    }
    pthread_mutex_unlock(&s_tokmu);
    return req;
}

static void shim_onRequestComplete(void* t, int e, void* response, size_t responselen) {
    int req = m3x_tok_get(t);
    static int s_unknown_cnt = 0;
    if (req == -1) {
        s_unknown_cnt++;
        if (s_unknown_cnt <= 3 || (s_unknown_cnt % 500) == 0) {
            ALOGI("RILSHIM: onRequestComplete UNKNOWN #%d t=%p e=%d len=%zu",
                  s_unknown_cnt, t, e, responselen);
        }
    } else {
        ALOGI("RILSHIM: onRequestComplete t=%p req=%d e=%d len=%zu", t, req, e, responselen);
    }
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
    static int s_unscnt = 0;
    if (s_unscnt < 120) {
        s_unscnt++;
        ALOGI("RILSHIM: onUnsolSocket id=%d len=%zu socketId=%d", unsolResponse, datalen, socketId);
    }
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
static struct m3x_radio_functions s_ims_funcs;

/* MTK IMS RIL socket (/dev/socket/rild-ims) bridge.
 *
 * librilmtk's RilSocket dispatches requests arriving on rild-ims straight to
 * the vendor mtk-ril onRequest.  When mtk-ril sees an IMS-socket token it
 * calls librilmtk's IMS_RIL_onRequestComplete(token, err, data, len); with
 * the AOSP rild + shim setup that path crashes (tombstone_38: SIGSEGV, and
 * requestOemHookStrings even corrupts its saved x30 -> ret to 0).  Stock
 * MTK's Java IMS stack reaches the same vendor code, so instead of the
 * vendor's fragile IMS completion path we intercept the two requests the
 * M3xImsService dialer needs, reproduce the vendor's DIALSOURCE_IMS state
 * (dial_source = this socket id, [f68]=1, [b90]=1, [f28]=5) and let the
 * vendor's requestDial run the normal AT+EVADSMOD=0 + ATD<num> path. */
static void (*s_ims_complete_real)(void*, int, void*, size_t) = NULL;
static void* (*s_get_ctx_from_token)(void*) = NULL;
static int (*s_get_id_from_ctx)(void*) = NULL;

/* mtk-ril.so is a PIE whose first PT_LOAD has vaddr 0xc000; Android's
 * dladdr dli_fbase is the mapping start of that LOAD, so runtime(va) =
 * dli_fbase + (va - 0xc000). */
static unsigned char* m3x_vendor_rt(unsigned int va) {
    Dl_info di;
    if (s_vendor_funcs == NULL) return NULL;
    if (!dladdr((void*)s_vendor_funcs->onRequest, &di) || di.dli_fbase == NULL) return NULL;
    return (unsigned char*)di.dli_fbase + ((long)va - 0xc000L);
}

static void m3x_ims_set_dialsource(void* token) {
    int sid = -1;
    if (s_get_ctx_from_token && s_get_id_from_ctx) {
        void* ctx = s_get_ctx_from_token(token);
        if (ctx != NULL) sid = s_get_id_from_ctx(ctx);
    }
    unsigned char* base = m3x_vendor_rt(0xf4ae0U);
    if (base == NULL) return;
    base -= 0xf4ae0U;
    int** p_ds  = (int**)(base + 0xf4ae0U);
    int** p_f68 = (int**)(base + 0xf4f68U);
    int** p_b90 = (int**)(base + 0xf4b90U);
    int** p_f28 = (int**)(base + 0xf4f28U);
    int* ds = *p_ds; int* f68 = *p_f68; int* b90 = *p_b90; int* f28 = *p_f28;
    ALOGI("M3XIMSRIL: DIALSOURCE sid=%d ptrs ds=%p f68=%p b90=%p f28=%p old ds=%d f68=%d b90=%d f28=%d",
          sid, (void*)ds, (void*)f68, (void*)b90, (void*)f28,
          ds ? *ds : -99, f68 ? *f68 : -99, b90 ? *b90 : -99, f28 ? *f28 : -99);
    if (sid >= 0 && ds) *ds = sid;
    if (f68) *f68 = 1;
    if (b90) *b90 = 1;
    if (f28) *f28 = 5;
}

static void m3x_ims_complete(void* t, int err, void* data, size_t len) {
    if (s_ims_complete_real == NULL) return;
    ALOGI("M3XIMSRIL: complete t=%p err=%d data=%p len=%zu", t, err, data, len);
    s_ims_complete_real(t, err, data, len);
    ALOGI("M3XIMSRIL: complete returned");
}

static void m3x_ims_onRequest(int request, void* data, size_t datalen, void* t) {
    if (request != 2084) {
        ALOGI("M3XIMSRIL: onRequest id=%d datalen=%zu token=%p data=%p",
              request, datalen, t, data);
    }
    if (request == 60) { /* RIL_REQUEST_OEM_HOOK_STRINGS */
        if (data != NULL && datalen >= 8) {
            unsigned long p0 = *(unsigned long*)data;
            if (p0 >= 0x10000UL && p0 < 0x800000000000UL) {
                char buf[64]; int k = 0;
                for (; k < 60; k++) {
                    char c = ((char*)p0)[k];
                    if (!c) break;
                    buf[k] = (c >= 32 && c < 127) ? c : '?';
                }
                buf[k] = 0;
                ALOGI("M3XIMSRIL: req60 arg0=\"%s\" raw0=0x%lx raw1=0x%lx",
                      buf, p0, datalen >= 16 ? ((unsigned long*)data)[1] : 0UL);
            } else {
                ALOGI("M3XIMSRIL: req60 raw0=0x%lx raw1=0x%lx",
                      p0, datalen >= 16 ? ((unsigned long*)data)[1] : 0UL);
            }
        }
        m3x_ims_set_dialsource(t);
        m3x_ims_complete(t, 0, NULL, 0);
        return;
    }
    if (request == 10) { /* RIL_REQUEST_DIAL */
        if (data != NULL && datalen >= 16) {
            unsigned long p0 = *(unsigned long*)data;
            int clir = *(int*)((char*)data + 8);
            char buf[64]; int k = 0;
            if (p0 >= 0x10000UL && p0 < 0x800000000000UL) {
                for (; k < 60; k++) {
                    char c = ((char*)p0)[k];
                    if (!c) break;
                    buf[k] = (c >= 32 && c < 127) ? c : '?';
                }
            }
            buf[k] = 0;
            ALOGI("M3XIMSRIL: req10 addrptr=0x%lx addr=\"%s\" clir=%d datalen=%zu",
                  p0, buf, clir, datalen);
        }
        if (s_get_ctx_from_token && s_get_id_from_ctx) {
            void* ctx = s_get_ctx_from_token(t);
            if (ctx != NULL) ALOGI("M3XIMSRIL: req10 ctx=%p sid=%d", ctx, s_get_id_from_ctx(ctx));
        }
        /* req60 has set dial_source/flags (mtk-ril IMS branch).  Hand the
         * dial to mtk-ril's own requestDial: it sends AT+EVADSMOD=0 then
         * ATD<addr>; and completes the IMS token itself via
         * IMS_RIL_onRequestComplete(t,0,NULL,0) (verified safe). */
        if (s_vendor_funcs != NULL && s_vendor_funcs->onRequest != NULL) {
            ALOGI("M3XIMSRIL: req10 forwarding to vendor onRequest");
            s_vendor_funcs->onRequest(request, data, datalen, t);
            return;
        }
        m3x_ims_complete(t, 6, NULL, 0);
        return;
    }
    if (request == 2084) { /* hangupAllCall: drop for now (diagnose concurrent completion crash) */
        static int s_2084_cnt = 0;
        if (s_2084_cnt++ < 3) ALOGI("M3XIMSRIL: drop 2084 token=%p", t);
        return;
    }
    m3x_ims_complete(t, 6, NULL, 0);
}

static void m3x_onRequest(int request, void* data, size_t datalen, void* t) {
    static int s_req14_cnt = 0;
    if (request != 14 /* SIM_IO, noisy */) {
        ALOGI("M3XRIL: onRequest id=%d datalen=%zu token=%p", request, datalen, t);
    } else {
        s_req14_cnt++;
        if (s_req14_cnt <= 3 || (s_req14_cnt % 200) == 0) {
            const int* iv = (const int*)data;
            ALOGI("M3XRIL: REQ14 #%d datalen=%zu token=%p", s_req14_cnt, datalen, t);
            if (data != NULL && datalen >= 24) {
                const char* path = *(const char**)((const char*)data + 8);
                const char* dstr = *(const char**)((const char*)data + 32);
                ALOGI("M3XRIL: REQ14 cmd=%d fileid=%d path=%s p1=%d p2=%d p3=%d data=%.40s",
                      iv[0], iv[1], path ? path : "(null)", iv[4], iv[5], iv[6],
                      dstr ? dstr : "(null)");
            }
        }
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
        m3x_apn_push(in27[2]);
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
/* Serialises our own bridge / diagnostic AT calls so they never race each
 * other on the single AT channel (mtk-ril itself still runs concurrently; a
 * busy channel is handled by short retries). */
static pthread_mutex_t s_at_bridge_mu = PTHREAD_MUTEX_INITIALIZER;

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

static void* m3x_main_at_ctx(void) {
    typedef void* (*get_ctx_fn)(int);
    static get_ctx_fn get_ctx = NULL;
    if (get_ctx == NULL && s_vendor_handle != NULL) {
        get_ctx = (get_ctx_fn)dlsym(s_vendor_handle, "getChannelCtxbyProxy");
    }
    if (get_ctx != NULL) {
        void* c0 = get_ctx(0);
        if (c0 != NULL) return c0;
    }
    return s_last_at_ctx;
}

static int m3x_try_singleline(const char* cmd, const char* prefix,
                              void** resp, void* ctx) {
    int ret = -99;
    /* MAL's cell-info query waits only ~40 ms for its three AT commands
     * (EOPS/CGREG/ECSRA), so retry against a transiently occupied main AT
     * channel with a short backoff (~2 ms) instead of sleeping 100 ms and
     * missing MAL's deadline. */
    for (int attempt = 0; attempt < 100; attempt++) {
        *resp = NULL;
        ret = s_real_at1(cmd, prefix, resp, ctx);
        s_last_at_ns = m3x_now_ns();
        if (ret == 0 || ret == -6) return ret;
        if (ret != -5) return ret;
        usleep(2 * 1000);
    }
    return ret;
}

/*
 * Diagnostic AT shell: `echo 'AT+COPS?' > /data/local/tmp/m3x_at` makes the
 * shim issue that command on the main AT channel and log the response lines
 * (file is consumed).  Uses the channel ctx captured from mtk-ril's own calls.
 */
static void m3x_at_shell_run(char* line) {
    void* ctx = m3x_main_at_ctx();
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
    pthread_mutex_lock(&s_at_bridge_mu);
    for (int attempt = 0; attempt < 8; attempt++) {
        resp = NULL;
        ret = s_real_at1(line, "+", &resp, ctx);
        s_last_at_ns = m3x_now_ns();
        if (ret == 0 || ret != -5) break;
        usleep(150 * 1000);
    }
    ALOGI("M3XRIL: ATSH cmd=\"%.120s\" -> %d", line, ret);
    m3x_dump_atrsp(line, resp);
    /* best effort: let mtk-ril free it through its own at_response_free */
    if (resp != NULL) {
        typedef void (*free_fn)(void*);
        free_fn ff = (free_fn)dlsym(s_vendor_handle, "at_response_free");
        if (ff != NULL) ff(resp);
    }
    pthread_mutex_unlock(&s_at_bridge_mu);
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
 * MAL RILP AT bridge.
 *
 * The stock Flyme A6 mtkmal daemon talks to rild over a socket named by
 * "ril.mal.socket" using MTK's RILP framing (discovered by packet capture):
 *   request : BE32(len) | LE32(req_id) LE32(serial) LE32(chan) LE32(cmdlen) cmd
 *   response: BE32(len) | LE32(type=0) LE32(serial) LE32(result) LE32(datalen) data
 * req_id 2130 (0x852) carries a raw AT command on channel 3.  The stock A6
 * mtk-rilproxy speaks a different (newer) format and always drops 0x852, so
 * MAL loops forever at AT+CMEE=1 / AT+CPIN?.  We implement the wire protocol
 * directly in rild and relay each AT command through mtk-ril's own AT channel
 * (s_real_at1 / s_last_at_ctx, the same pair used by the ATSH diagnostic).
 */
static uint32_t m3x_le32(const unsigned char* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
static void m3x_put_le32(unsigned char* p, uint32_t v) {
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}
static void m3x_put_be32(unsigned char* p, uint32_t v) {
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}
static uint32_t m3x_get_be32(const unsigned char* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int m3x_mal_exec_at(const char* cmd, char* out, size_t outsz, int* out_succ) {
    out[0] = 0;
    if (out_succ) *out_succ = 0;
    /*
     * Stock Flyme A6 libmal_simmngr probes the card type with:
     *   AT+ESIMAPP=0,0   (open/query ISIM channel; any failure is ignored, then)
     *   AT+ESIMAPP=0     (expects "+CME ERROR: 100" for USIM/VSIM, plain "ERROR"
     *                     for SIM or other, and "+ESIMAPP: a,<ch>" on success
     *                     for ISIM).
     * This MT6757 modem (MOLY.LR11.W1603, 2017) dropped AT+ESIMAPP and replies
     * "ERROR" to both, so MAL caches sim type 0 and IMSM aborts with
     * "Invalid SIM TYPE".  Spoof the legacy USIM/VSIM answer for the second
     * query so MAL recognizes the China Telecom USIM (no ISIM app on card).
     */
    if (strncasecmp(cmd, "AT+ESIMAPP", 10) == 0) {
        const char* p = cmd + 10;
        while (*p == ' ' || *p == '\t') p++;
        int has_comma = 0;
        for (const char* q = p; *q && *q != '\r' && *q != '\n'; q++)
            if (*q == ',') has_comma = 1;
        if (*p == '=' && !has_comma) {
            snprintf(out, outsz, "+CME ERROR: 100\r\n");
            if (out_succ) *out_succ = 0;
            ALOGI("M3X-MAL: spoof AT cmd=\"%.96s\" -> +CME ERROR: 100 (USIM/VSIM)", cmd);
            return 0;
        }
    }
    void* ctx = m3x_main_at_ctx();
    if (ctx == NULL || s_real_at1 == NULL ||
        *(unsigned long*)((char*)ctx + 0x10) == 0 ||
        *(int*)((char*)ctx + 0x20) <= 0) {
        ALOGE("M3X-MAL: AT not ready (ctx=%p real=%p)", ctx, (void*)s_real_at1);
        return 1;
    }
    char pfx[40];
    const char* fixed = NULL;
    int ladder = 0;
    int ladder_first = -1;   /* 0..9 digit to try first, -1 none */
    if (strncasecmp(cmd, "AT+CPIN?", 8) == 0) {
        fixed = "+CPIN:";
    } else if (strncasecmp(cmd, "AT+ESIMAPP", 10) == 0) {
        fixed = "+ESIMAPP";
    } else if (strncasecmp(cmd, "AT+CRLA", 7) == 0) {
        fixed = "+CRLA:";
    } else if (strncasecmp(cmd, "AT+CGSN", 7) == 0) {
        ladder = 1;
    } else if (strncasecmp(cmd, "AT+CIMI", 7) == 0) {
        ladder = 1; ladder_first = 4;
    } else if (strncasecmp(cmd, "AT+CCID", 7) == 0) {
        ladder = 1; ladder_first = 8;
    } else {
        const char* q = strchr(cmd, '?');
        if (q != NULL && strncasecmp(cmd, "AT+", 3) == 0) {
            size_t n = (size_t)(q - (cmd + 3));
            if (n > 0 && n < sizeof(pfx) - 4) {
                size_t l = 0;
                pfx[l++] = '+';
                for (size_t i = 0; i < n && l < sizeof(pfx) - 3; i++) {
                    char c = cmd[3 + i];
                    if (c == '=' || c == ' ') break;
                    pfx[l++] = c;
                }
                pfx[l++] = ':';
                pfx[l] = 0;
                fixed = pfx;
            }
        } else {
            fixed = "+";
        }
    }
    typedef void (*free_fn)(void*);
    free_fn ff = (free_fn)dlsym(s_vendor_handle, "at_response_free");
    int ret = -99;
    void* resp = NULL;
    const char* used_prefix = fixed ? fixed : "(ladder)";
    pthread_mutex_lock(&s_at_bridge_mu);
    if (ladder) {
        const char* tries[16];
        int nt = 0;
        if (ladder_first >= 0) tries[nt++] = (ladder_first == 0) ? "0" :
            (ladder_first == 1) ? "1" : (ladder_first == 2) ? "2" :
            (ladder_first == 3) ? "3" : (ladder_first == 4) ? "4" :
            (ladder_first == 5) ? "5" : (ladder_first == 6) ? "6" :
            (ladder_first == 7) ? "7" : (ladder_first == 8) ? "8" : "9";
        static const char* const digits[] = {"8","3","6","9","4","1","0","2","5","7"};
        for (size_t i = 0; i < sizeof(digits)/sizeof(digits[0]); i++) tries[nt++] = digits[i];
        for (int i = 0; i < nt; i++) {
            ret = m3x_try_singleline(cmd, tries[i], &resp, ctx);
            used_prefix = tries[i];
            if (ret == 0) break;
            if (ret == -6) continue;
            break;
        }
    } else {
        ret = m3x_try_singleline(cmd, fixed, &resp, ctx);
    }
    pthread_mutex_unlock(&s_at_bridge_mu);
    size_t off = 0;
    int succ = 0;
    if (ret == 0) {
        if (resp != NULL) {
            succ = (*(int*)resp) != 0;
            void* it = *(void**)((char*)resp + 0x10);
            for (int k = 0; it != NULL && k < 32; k++) {
                char* line = *(char**)((char*)it + 8);
                if (line != NULL && off + 4 < outsz) {
                    off += (size_t)snprintf(out + off, outsz - off, "%s\r\n", line);
                }
                it = *(void**)it;
            }
            if (ff != NULL) ff(resp);
        }
        if (succ) {
            if (off + 6 < outsz) off += (size_t)snprintf(out + off, outsz - off, "OK\r\n");
        } else if (off == 0 && outsz > 8) {
            off += (size_t)snprintf(out + off, outsz - off, "ERROR\r\n");
        }
    } else if (ret == -6) {
        /* singleline: final OK seen but no line matched prefix -> bare OK */
        succ = 1;
        off = (size_t)snprintf(out, outsz, "OK\r\n");
    } else {
        if (outsz > 8) off = (size_t)snprintf(out, outsz, "ERROR\r\n");
    }
    if (out_succ) *out_succ = succ;
    ALOGI("M3X-MAL: AT cmd=\"%.96s\" prefix=\"%s\" ret=%d succ=%d rsp=\"%.120s\"",
          cmd, used_prefix, ret, succ, out);
    return (ret == 0 || ret == -6) ? 0 : 1;
}

static void* m3x_mal_conn(void* arg) {
    int c = (int)(intptr_t)arg;
    unsigned char buf[4096];
    size_t have = 0;
    for (;;) {
        ssize_t n = read(c, buf + have, sizeof(buf) - have);
        if (n <= 0) break;
        have += (size_t)n;
        while (have >= 4) {
            uint32_t len = m3x_get_be32(buf);
            if (len < 16 || len > sizeof(buf) - 4) {
                ALOGE("M3X-MAL: bad frame len=%u", len);
                have = 0;
                break;
            }
            if (have < 4 + len) break;
            unsigned char* b = buf + 4;
            uint32_t reqid = m3x_le32(b);
            uint32_t serial = m3x_le32(b + 4);
            uint32_t chan = m3x_le32(b + 8);
            uint32_t clen = m3x_le32(b + 12);
            char cmd[512];
            size_t cl = clen < sizeof(cmd) ? clen : sizeof(cmd) - 1;
            if (cl > len - 16) cl = len - 16;
            memcpy(cmd, b + 16, cl);
            cmd[cl] = 0;
            ALOGI("M3X-MAL: REQ len=%u id=%u serial=0x%x chan=%u clen=%u cmd=\"%.256s\"",
                  len, reqid, serial, chan, clen, cmd);
            char rsp[2048];
            int result = 0;
            if (reqid == 2130 || reqid == 0x852) {
                int succ = 0;
                result = m3x_mal_exec_at(cmd, rsp, sizeof(rsp), &succ);
            } else {
                ALOGE("M3X-MAL: unsupported req_id=%u (serial=0x%x)", reqid, serial);
                snprintf(rsp, sizeof(rsp), "ERROR\r\n");
                result = 1;
            }
            size_t dl = strlen(rsp);
            if (dl > 1900) dl = 1900;
            unsigned char out[2048];
            m3x_put_be32(out, (uint32_t)(16 + dl));
            m3x_put_le32(out + 4, 0);              /* type 0 = solicited response */
            m3x_put_le32(out + 8, serial);
            m3x_put_le32(out + 12, (uint32_t)result);
            m3x_put_le32(out + 16, (uint32_t)dl);
            memcpy(out + 20, rsp, dl);
            ssize_t w = write(c, out, 20 + dl);
            if (w < 0) ALOGE("M3X-MAL: write failed errno=%d", errno);
            ALOGI("M3X-MAL: RSP serial=0x%x result=%d len=%zu", serial, result, dl);
            memmove(buf, b + len, have - 4 - len);
            have -= 4 + len;
        }
        if (have == sizeof(buf)) have = 0;
    }
    close(c);
    return NULL;
}

static void* m3x_mal_bridge(void* arg) {
    (void)arg;
    const char* path = "/dev/socket/m3x-mal";
    int fd = -1;
    for (int t = 0; t < 600; t++) {
        unlink(path);
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0) {
            struct sockaddr_un sa;
            memset(&sa, 0, sizeof(sa));
            sa.sun_family = AF_UNIX;
            strncpy(sa.sun_path, path, sizeof(sa.sun_path) - 1);
            if (bind(fd, (struct sockaddr*)&sa, sizeof(sa)) == 0) {
                chmod(path, 0660);
                chown(path, 0, 1001);
                if (listen(fd, 8) == 0) break;
                ALOGE("M3X-MAL: listen failed errno=%d", errno);
            } else {
                ALOGE("M3X-MAL: bind %s failed errno=%d", path, errno);
            }
            close(fd);
            fd = -1;
        }
        usleep(500 * 1000);
    }
    if (fd < 0) {
        ALOGE("M3X-MAL: give up creating %s", path);
        return NULL;
    }
    ALOGI("M3X-MAL: bridge listening on %s fd=%d", path, fd);
    for (;;) {
        int c = accept(fd, NULL, NULL);
        if (c < 0) {
            if (errno == EINTR) continue;
            usleep(100 * 1000);
            continue;
        }
        ALOGI("M3X-MAL: client connected fd=%d", c);
        pthread_t th;
        if (pthread_create(&th, NULL, m3x_mal_conn, (void*)(intptr_t)c) == 0) {
            pthread_detach(th);
        } else {
            close(c);
        }
    }
    return NULL;
}

/*
 * mtk-ril assumes at_send_command*() always hands back a valid ATResponse*
 * even when the AT channel is busy / the command fails.  Its EIUSD setup
 * callback (mtk-ril.so 0x3084c) logs response->success and
 * response->finalResponse without a NULL check, so a busy channel turns into
 * a SIGSEGV at fault addr 0x0 inside libril's userTimerCallback.  Provide a
 * zeroed empty ATResponse { int success; char* finalResponse; void* lines; }
 * on failure instead of leaving the caller's pointer NULL.
 */
struct m3x_at_response {
    int success;
    int pad;
    char* finalResponse;
    void* p_intermediates;
};
static void m3x_ensure_at_response(void** pp_outResponse) {
    if (pp_outResponse == NULL || *pp_outResponse != NULL) return;
    /* ATResponse is larger than the 24 bytes at_response_free() walks;
     * over-allocate so any caller storing extra fields cannot corrupt heap. */
    struct m3x_at_response* r =
        (struct m3x_at_response*)calloc(1, 0x200);
    if (r == NULL) return;
    r->success = 0;
    r->finalResponse = strdup("");
    *pp_outResponse = r;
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
    if (pp_outResponse != NULL) *pp_outResponse = NULL;
    ALOGI("M3XRIL: AT1 pre cmd=\"%.48s\" ctx=%p", command ? command : "(null)", channelCtx);
    int ret = real ? real(command, responsePrefix, pp_outResponse, channelCtx) : -99;
    m3x_ensure_at_response(pp_outResponse);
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
    if (pp_outResponse != NULL) *pp_outResponse = NULL;
    ALOGI("M3XRIL: AT0 pre cmd=\"%.64s\" ctx=%p", command ? command : "(null)", channelCtx);
    int ret = real ? real(command, pp_outResponse, channelCtx) : -99;
    m3x_ensure_at_response(pp_outResponse);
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
    if (out != NULL) {
        /* defaultBearerVaConfig: +0x18 emergency_ind, +0x1c
         * pcscf_discovery_flag, +0x20 signaling_flag, +0x24 isHandover,
         * +0x28 assigned_rat.  Ask the modem to request the P-CSCF PCO
         * container (AT+CGPRCO) so AT+CGCONTRDP returns the P-CSCF. */
        *(int*)((char*)out + 0x1c) = 1;
        ALOGI("M3XRIL: mal_get_ims_para_info stub set pcscf_discovery_flag=1 (out=%p)", out);
    }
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
/*
 * 2026-12-27: MAL-Daemon is alive and answering mdfx now (IMSM<->MAL IMS PDN
 * pass/get works), so let the real mal_setup_data_call_resp() update MAL-DM's
 * PDN table (interface name/cid/apn) that dm_get_ims_pdn_req() validates IMS
 * PDN lookups against ("invalid interface ccmniX id N for IMS" otherwise).
 * Call it on a worker thread and wait at most 2 s so a stuck mdfx round-trip
 * can never hang mtk-ril's dispatcher thread like it did during bring-up.
 */
static volatile int g_mr_busy;
static volatile int g_mr_done;
static volatile int g_mr_ret;
static void* g_mr_resp;
/* FIFO of SETUP_DATA_CALL APNs (req27) so mal_setup_data_call_resp can tell
 * which data call response is the IMS PDN. */
static char g_apn_q[16][64];
static volatile int g_apn_head, g_apn_tail;
static void m3x_apn_push(const char* apn) {
    int t = g_apn_tail;
    if ((t + 1) % 16 == g_apn_head) return;
    strncpy(g_apn_q[t], apn ? apn : "", 63);
    g_apn_q[t][63] = 0;
    __sync_synchronize();
    g_apn_tail = (t + 1) % 16;
}
static const char* m3x_apn_pop(void) {
    int h = g_apn_head;
    if (h == g_apn_tail) return "";
    const char* r = g_apn_q[h];
    g_apn_head = (h + 1) % 16;
    return r;
}
static char g_mr_ims_resp[256] __attribute__((aligned(16)));
static char g_mr_ims_ifname[32] = "ccmni4";

static void* m3x_malresp_thread(void* arg) {
    typedef int (*mal_setup_resp_fn)(void*);
    mal_setup_resp_fn fn = NULL;
    void* h = dlopen("/system/lib64/libmal.so", RTLD_NOW | RTLD_LOCAL);
    if (h != NULL)
        fn = (mal_setup_resp_fn)dlsym(h, "mal_setup_data_call_resp");
    int r = -999;
    if (fn != NULL) {
        r = fn(g_mr_resp);
    } else {
        ALOGE("M3XRIL: real mal_setup_data_call_resp not resolved: %s", dlerror());
    }
    ALOGI("M3XRIL: mal_setup_data_call_resp real -> %d", r);
    g_mr_ret = r;
    g_mr_done = 1;
    g_mr_busy = 0;
    (void)arg;
    return NULL;
}

static int m3x_mal_setup_data_call_resp(void* resp) {
    const char* apn = m3x_apn_pop();
    int is_ims = (strcmp(apn, "ims") == 0);
    if (resp != NULL) {
        const unsigned char* b = (const unsigned char*)resp;
        const char* s_type = *(const char* const*)(b+0x10);
        const char* s_addr = *(const char* const*)(b+0x20);
        const char* s_dns  = *(const char* const*)(b+0x28);
        const char* s_gw   = *(const char* const*)(b+0x30);
        const char* s_pcscf= *(const char* const*)(b+0x38);
        ALOGI("M3XRIL: malresp apn=[%s] ints=%d,%d,%d,%d ifname=[%s] type=[%s] addr=[%s] dns=[%s] gw=[%s] pcscf=[%s]",
              apn, *(const int*)(b), *(const int*)(b+4), *(const int*)(b+8),
              *(const int*)(b+12), (const char*)(*(const void* const*)(b+0x18)),
              s_type?s_type:"", s_addr?s_addr:"", s_dns?s_dns:"", s_gw?s_gw:"", s_pcscf?s_pcscf:"");
    }
    void* use_resp = resp;
    if (is_ims && resp != NULL) {
        memcpy(g_mr_ims_resp, resp, 128);
        { const char* orig_if = (const char*)*(void**)(resp + 0x18);
          if (orig_if != NULL) { strncpy(g_mr_ims_ifname, orig_if, 31); g_mr_ims_ifname[31] = 0; }
          char* ip = g_mr_ims_ifname; memcpy((void*)(g_mr_ims_resp + 0x18), &ip, sizeof(ip)); }
        *(int*)(g_mr_ims_resp + 8) = 4;
        use_resp = g_mr_ims_resp;
        ALOGI("M3XRIL: malresp IMS -> spoof id=4 ifname=%s", g_mr_ims_ifname);
    }
    if (g_mr_busy) {
        ALOGI("M3XRIL: mal_setup_data_call_resp busy, skip resp=%p", resp);
        return 0;
    }
    g_mr_busy = 1;
    g_mr_done = 0;
    g_mr_ret = -1;
    g_mr_resp = use_resp;
    pthread_t th;
    if (pthread_create(&th, NULL, m3x_malresp_thread, NULL) != 0) {
        g_mr_busy = 0;
        ALOGE("M3XRIL: mal_setup_data_call_resp pthread_create failed");
        return 0;
    }
    pthread_detach(th);
    for (int i = 0; i < 100 && !g_mr_done; i++)
        usleep(20000);
    if (g_mr_done) {
        ALOGI("M3XRIL: mal_setup_data_call_resp waited -> %d", g_mr_ret);
        return g_mr_ret;
    }
    ALOGW("M3XRIL: mal_setup_data_call_resp still pending after 2s (resp=%p), continue", resp);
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
        /* After a rild restart the modem is already powered and does not
         * re-emit the SIM plug-in URC (+ETESTSIM/+EUSIM) that runs
         * mtk-ril's queryUsimDetect(), so isUsimDetect[] stays at its -1
         * init value.  getSIMStatus() then treats a CPIN:READY card as a
         * legacy 2G SIM (app_type=1) even for our USIM, and framework
         * takes the SIM EF path (3F00/2FE2), subscription/ICCID load
         * fails with sim_id=-1.  The modem already answers +EUSIM: 1,3
         * (USIM), so seed the detection cache here before registering. */
        {
            int* usim = (int*)dlsym(handle, "isUsimDetect");
            if (usim != NULL) {
                ALOGI("RILSHIM: seed isUsimDetect %d,%d -> 1,1", usim[0], usim[1]);
                usim[0] = 1;
                usim[1] = 1;
            } else {
                ALOGE("RILSHIM: isUsimDetect symbol not found: %s", dlerror());
            }
        }
        /* libmal is in mtk-ril's own dependency group, so PLT lookups for its
         * symbols never reach this shim's global definitions - patch the GOT
         * slots explicitly. */
        m3x_patch_got("mtk-ril.so", "getRequestTokID", (void*)m3x_getRequestTokID_stub);
        m3x_patch_got("mtk-ril.so", "mal_get_ims_para_info", (void*)m3x_mal_get_ims_para_info_stub);
        m3x_patch_got("mtk-ril.so", "mal_setup_data_call_resp", (void*)m3x_mal_setup_data_call_resp);
        m3x_patch_got("mtk-ril.so", "mal_nw_set_data_state", (void*)mal_nw_set_data_state);
        m3x_patch_got("mtk-ril.so", "at_send_command_singleline", (void*)at_send_command_singleline);
        m3x_patch_got("mtk-ril.so", "RIL_onUnsolicitedResponseSocket", (void*)shim_onUnsolSocket);
        m3x_patch_got("mtk-ril.so", "at_send_command", (void*)at_send_command);
        m3x_patch_got("mtk-ril.so", "pthread_cond_timedwait", (void*)pthread_cond_timedwait);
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
    /* Export dashed aliases for Android init's underscore-normalized socket
     * env names BEFORE calling mtk-ril's RIL_InitSocket(): its own init path
     * calls librilmtk IMS_RILA_register(), which asks getenv() for
     * "ANDROID_SOCKET_rild-ims" via libc (librilmtk is in a local dependency
     * group, so LD_PRELOAD's getenv shim is not used there).  Without this,
     * IMS_RILA_register sets its one-shot flag, fails to find fd 28, and
     * returns without ever registering the rild-ims accept event. */
    {
        const char* iv = getenv("ANDROID_SOCKET_rild_ims");
        if (iv != NULL) {
            int sr = setenv("ANDROID_SOCKET_rild-ims", iv, 1);
            ALOGI("RILSHIM: early alias ANDROID_SOCKET_rild-ims=%s setenv=%d", iv, sr);
        } else {
            ALOGE("RILSHIM: early alias: ANDROID_SOCKET_rild_ims not in env");
        }
    }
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
    /*
     * Stock mtkrild (MTK's rild fork) calls librilmtk's RIL_registerSocket()
     * right after RIL_InitSocket(); that is what puts up the auxiliary vendor
     * sockets (rild-mal / rild-mal-at for MAL, rild-oem, rild-atci, ...).
     * AOSP rild only knows about AOSP libril's RIL_register(), so those vendor
     * sockets were bound by init but never listen()ed - MAL's rilproxy then
     * got ECONNREFUSED and IMSM never got SIM data.  librilmtk is already
     * loaded as mtk-ril.so's DT_NEEDED; dlopen by name returns the same
     * instance, so we can fetch and call its RIL_registerSocket(funcs).
     */
    {
        void* lt = dlopen("librilmtk.so", RTLD_NOW | RTLD_NOLOAD);
        if (lt == NULL)
            lt = dlopen("/system/lib64/librilmtk.so", RTLD_NOW);
        if (lt == NULL) {
            ALOGE("RILSHIM: cannot open librilmtk.so for RIL_registerSocket: %s", dlerror());
        } else {
            void (*reg_socket)(const void*) =
                    (void (*)(const void*))dlsym(lt, "RIL_registerSocket");
            if (reg_socket == NULL) {
                ALOGE("RILSHIM: RIL_registerSocket not found in librilmtk.so: %s", dlerror());
            } else {
                int aborted = 0;
                /* IMS socket wrapper: resolve librilmtk helpers + completion */
                s_get_ctx_from_token = (void* (*)(void*))dlsym(handle, "getRILChannelCtxFromToken");
                s_get_id_from_ctx = (int (*)(void*))dlsym(handle, "getRILIdByChannelCtx");
                s_ims_complete_real = (void (*)(void*, int, void*, size_t))dlsym(lt, "IMS_RIL_onRequestComplete");
                ALOGI("RILSHIM: IMS helpers ctx=%p id=%p complete=%p",
                      (void*)s_get_ctx_from_token, (void*)s_get_id_from_ctx,
                      (void*)s_ims_complete_real);
                memcpy(&s_ims_funcs, s_vendor_funcs, sizeof(s_ims_funcs));
                s_ims_funcs.onRequest = m3x_ims_onRequest;
                s_regsock_active = 1;
                if (sigsetjmp(s_regsock_jmp, 1) == 0) {
                    ALOGI("RILSHIM: calling librilmtk RIL_registerSocket(%p)", (const void*)&s_ims_funcs);
                    reg_socket(&s_ims_funcs);
                    ALOGI("RILSHIM: RIL_registerSocket returned");
                    void (*ims_reg)(void) =
                            (void (*)(void))dlsym(lt, "IMS_RILA_register");
                    if (ims_reg == NULL) {
                        ALOGE("RILSHIM: IMS_RILA_register not found: %s", dlerror());
                    } else {
                        /* Android init exports socket fd env names with '-'
                         * converted to '_' (ANDROID_SOCKET_rild_ims=28), while
                         * MTK's IMS_RILA_register asks getenv() for the dashed
                         * spelling ANDROID_SOCKET_rild-ims.  librilmtk is loaded
                         * as a local dependency group, so its PLT getenv binds
                         * directly to libc and bypasses our LD_PRELOAD
                         * libril_sockenv.so shim.  Export the dashed alias here
                         * so IMS_RILA_register can find fd 28 and register its
                         * accept event on librilmtk's event loop. */
                        const char* iv = getenv("ANDROID_SOCKET_rild_ims");
                        if (iv != NULL) {
                            int sr = setenv("ANDROID_SOCKET_rild-ims", iv, 1);
                            ALOGI("RILSHIM: alias ANDROID_SOCKET_rild-ims=%s setenv=%d", iv, sr);
                        } else {
                            ALOGE("RILSHIM: ANDROID_SOCKET_rild_ims not in env");
                        }
                        /* mtk-ril's RIL_InitSocket already calls
                         * IMS_RILA_register() (before RIL_registerSocket starts
                         * librilmtk's event loop).  That early call adds fd 28 to
                         * the event table, but librilmtk RIL_startEventLoop() ->
                         * ril_event_init() then zeroes the table, and
                         * IMS_RILA_register's one-shot flag makes our later call
                         * a no-op.  Reset that flag (librilmtk+0x52a28), then
                         * call again now that the event loop and table are live
                         * so fd 28 is actually monitored by pselect(). */
                        Dl_info di;
                        if (dladdr((void*)ims_reg, &di) && di.dli_fbase != NULL) {
                            /* Android dladdr's dli_fbase is the first PT_LOAD
                             * mapping start (ELF vaddr 0x8000), not load_bias:
                             * runtime(ELF vaddr V) = dli_fbase + (V - 0x8000). */
                            const char* fbase = (const char*)di.dli_fbase;
                            volatile int* one_shot = (volatile int*)(fbase + (0x52a28 - 0x8000));
                            int old = *one_shot;
                            if (old > 0) {
                                *one_shot = 0;
                            }
                            ALOGI("RILSHIM: IMS_RILA_register one-shot flag old=%d reset, fbase=%p",
                                  old, di.dli_fbase);
                        } else {
                            ALOGE("RILSHIM: dladdr(IMS_RILA_register) failed");
                        }
                        ALOGI("RILSHIM: calling librilmtk IMS_RILA_register() (dash getenv=%s)",
                              getenv("ANDROID_SOCKET_rild-ims") ? getenv("ANDROID_SOCKET_rild-ims") : "(null)");
                        ims_reg();
                        ALOGI("RILSHIM: IMS_RILA_register returned");
                    }
                } else {
                    aborted = 1;
                }
                s_regsock_active = 0;
                ALOGI("RILSHIM: RIL_registerSocket done aborted=%d", aborted);
            }
        }
    }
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
        __system_property_set("ril.mal.socket", "m3x-mal");
        pthread_t malbridge;
        if (pthread_create(&malbridge, NULL, m3x_mal_bridge, NULL) == 0) {
            pthread_detach(malbridge);
            ALOGI("M3XRIL: MAL AT bridge thread started");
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