/*
 * m3x_bootguard - boot-stall watchdog for Meizu M3X (MT6757).
 *
 * Built into the ROM (device/meizu/m3x/bootguard) and started from
 * init.m3x_bootguard.rc at early-init. When sys.boot_completed never becomes
 * "1" within the timeout, the daemon:
 *   1. snapshots logcat / dmesg / getprop into /cache/m3x_bootguard/
 *      (fallback /data/misc/m3x_bootguard/),
 *   2. bumps an attempt counter,
 *   3. reboots into recovery: sys.powerctl=reboot,recovery first, then a raw
 *      reboot(RESTART2, "recovery") as fallback. On this MTK kernel the
 *      restart handler runs arch_reset()/mtk_reset_handler() -> rtc_mark_recovery(),
 *      so LK boots the recovery image even when adb / UI are dead.
 *
 * Persist properties:
 *   persist.m3x.bootguard.timeout  seconds before firing (default 240,
 *                                  clamped to 45..1800)
 *   persist.m3x.bootguard.disable  "1" disables the watchdog
 *
 * On a successful boot it writes boot_ok.txt and resets the attempt counter,
 * then exits (service is oneshot).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <sys/system_properties.h>

#define TAG "m3x_bootguard"
#define PROP_BOOT_COMPLETED "sys.boot_completed"
#define PROP_TIMEOUT "persist.m3x.bootguard.timeout"
#define PROP_DISABLE "persist.m3x.bootguard.disable"
#define DEFAULT_TIMEOUT 240
#define MIN_TIMEOUT 45
#define MAX_TIMEOUT 1800

#ifndef LINUX_REBOOT_MAGIC1
#define LINUX_REBOOT_MAGIC1 0xfee1dead
#endif
#ifndef LINUX_REBOOT_MAGIC2
#define LINUX_REBOOT_MAGIC2 672274793
#endif
#ifndef LINUX_REBOOT_CMD_RESTART2
#define LINUX_REBOOT_CMD_RESTART2 0xa1b2c3d4
#endif

static char g_logdir[128];
static int g_log_ready = -1;

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static int ensure_logdir(void) {
    static const char* const cands[] = {"/cache/" TAG, "/data/misc/" TAG, NULL};
    int i;

    if (g_log_ready >= 0) return g_log_ready;
    for (i = 0; cands[i] != NULL; i++) {
        if (mkdir(cands[i], 0755) != 0 && errno != EEXIST) continue;
        if (access(cands[i], W_OK | X_OK) != 0) continue;
        snprintf(g_logdir, sizeof(g_logdir), "%s", cands[i]);
        g_log_ready = 0;
        return 0;
    }
    g_log_ready = -1;
    return -1;
}

static void filelog(const char* fmt, ...) {
    char path[192];
    char line[512];
    char msg[384];
    va_list ap;
    int n;
    int fd;

    if (ensure_logdir() != 0) return;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    n = snprintf(line, sizeof(line), "[%ld] %s\n", (long)time(NULL), msg);
    if (n <= 0) return;
    if (n > (int)sizeof(line)) n = (int)sizeof(line);
    snprintf(path, sizeof(path), "%s/events.log", g_logdir);
    fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return;
    (void)write(fd, line, (size_t)n);
    close(fd);
}

/* Write one line to the kernel log (visible in dmesg / pstore) and to the
 * events log when a log directory is already available. */
static void kmsg(const char* fmt, ...) {
    char msg[400];
    char line[512];
    va_list ap;
    int n;
    int fd;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    n = snprintf(line, sizeof(line), TAG ": %s\n", msg);
    if (n > 0) {
        fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            (void)write(fd, line, (size_t)n);
            close(fd);
        }
    }
    filelog("%s", msg);
}

static int prop_int(const char* name, int defv) {
    char val[PROP_VALUE_MAX] = {0};
    if (__system_property_get(name, val) <= 0 || val[0] == '\0') return defv;
    return atoi(val);
}

static int prop_is(const char* name, const char* want) {
    char val[PROP_VALUE_MAX] = {0};
    if (__system_property_get(name, val) <= 0) return 0;
    return strcmp(val, want) == 0;
}

static int boot_completed(void) {
    char val[PROP_VALUE_MAX] = {0};
    if (__system_property_get(PROP_BOOT_COMPLETED, val) <= 0) return 0;
    return val[0] == '1' && val[1] == '\0';
}

static int read_attempts(void) {
    char path[192];
    char buf[32] = {0};
    int fd;

    if (ensure_logdir() != 0) return 0;
    snprintf(path, sizeof(path), "%s/attempts", g_logdir);
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    (void)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    return atoi(buf);
}

static void write_attempts(int n) {
    char path[192];
    char buf[32];
    int fd;
    int len;

    if (ensure_logdir() != 0) return;
    snprintf(path, sizeof(path), "%s/attempts", g_logdir);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return;
    len = snprintf(buf, sizeof(buf), "%d\n", n);
    if (len > 0) (void)write(fd, buf, (size_t)len);
    close(fd);
}

/* Run argv with stdout/stderr redirected to outpath; kill after timeout_s. */
static int run_capture(char* const argv[], const char* outpath, int timeout_s) {
    pid_t pid;
    int status = 0;
    int i;

    pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int fd = open(outpath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        int devnull;
        if (fd < 0) _exit(126);
        (void)dup2(fd, STDOUT_FILENO);
        (void)dup2(fd, STDERR_FILENO);
        close(fd);
        devnull = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (devnull >= 0) {
            (void)dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        execv(argv[0], argv);
        _exit(127);
    }
    for (i = 0; i < timeout_s * 10; i++) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) return 0;
        if (r < 0 && errno != EINTR) return -1;
        usleep(100000);
    }
    (void)kill(pid, SIGKILL);
    (void)waitpid(pid, &status, 0);
    return -2;
}

static void collect_logs(int attempts, long long elapsed_s) {
    char path[224];
    char *logcat_argv[] = {"/system/bin/logcat", "-d", "-b", "all", "-v", "threadtime", NULL};
    char *dmesg_argv[] = {"/system/bin/dmesg", NULL};
    char *prop_argv[] = {"/system/bin/getprop", NULL};
    int fd;

    if (ensure_logdir() != 0) return;
    snprintf(path, sizeof(path), "%s/last_timeout.txt", g_logdir);
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
        dprintf(fd,
                "time=%ld\nuptime_elapsed_s=%lld\nattempt=%d\n"
                "boot_completed=%s\ntimeout_prop=%d\n",
                (long)time(NULL), elapsed_s, attempts,
                boot_completed() ? "1" : "0",
                prop_int(PROP_TIMEOUT, DEFAULT_TIMEOUT));
        close(fd);
    }
    snprintf(path, sizeof(path), "%s/logcat.txt", g_logdir);
    run_capture(logcat_argv, path, 6);
    snprintf(path, sizeof(path), "%s/dmesg.txt", g_logdir);
    run_capture(dmesg_argv, path, 4);
    snprintf(path, sizeof(path), "%s/props.txt", g_logdir);
    run_capture(prop_argv, path, 4);
}

static void reboot_recovery(void) {
    int i;

    /* Path 1: let init do a clean shutdown and reboot with the "recovery"
     * command; the kernel's restart handler marks the RTC recovery flag. */
    if (__system_property_set("sys.powerctl", "reboot,recovery") == 0) {
        for (i = 0; i < 50; i++) usleep(100000); /* 5 s */
        kmsg("sys.powerctl reboot,recovery did not take effect in 5s");
    } else {
        kmsg("sys.powerctl setprop failed: errno=%d", errno);
    }

    /* Path 2: raw reboot syscall with RESTART2 "recovery". */
    sync();
    syscall(__NR_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
            LINUX_REBOOT_CMD_RESTART2, "recovery");
    kmsg("raw reboot(RESTART2,recovery) returned: errno=%d", errno);
}

int main(int argc, char** argv) {
    int timeout;
    long long start;
    long long elapsed;
    long long last_log = -30;
    int attempts;
    (void)argc;
    (void)argv;

    if (argc > 1 && strcmp(argv[1], "--selftest") == 0) {
        char rel[PROP_VALUE_MAX] = {0};
        char bc[PROP_VALUE_MAX] = {0};
        char bm[PROP_VALUE_MAX] = {0};
        (void)__system_property_get("ro.build.version.release", rel);
        (void)__system_property_get(PROP_BOOT_COMPLETED, bc);
        (void)__system_property_get("ro.boot.mode", bm);
        printf("m3x_bootguard selftest: release=%s boot_completed=%s boot_mode=%s timeout=%d disable=%d\n",
               rel, bc, bm, prop_int(PROP_TIMEOUT, DEFAULT_TIMEOUT),
               prop_is(PROP_DISABLE, "1") ? 1 : 0);
        fflush(stdout);
        kmsg("selftest: release=%s boot_completed=%s boot_mode=%s", rel, bc, bm);
        return 0;
    }

    if (prop_is(PROP_DISABLE, "1")) {
        kmsg("disabled by %s=1", PROP_DISABLE);
        return 0;
    }
    timeout = prop_int(PROP_TIMEOUT, DEFAULT_TIMEOUT);
    if (timeout < MIN_TIMEOUT) timeout = MIN_TIMEOUT;
    if (timeout > MAX_TIMEOUT) timeout = MAX_TIMEOUT;

    kmsg("started: timeout=%ds", timeout);
    start = now_ms();
    for (;;) {
        if (boot_completed()) {
            elapsed = (now_ms() - start) / 1000LL;
            write_attempts(0);
            if (ensure_logdir() == 0) {
                char path[224];
                int fd;
                snprintf(path, sizeof(path), "%s/boot_ok.txt", g_logdir);
                fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
                if (fd >= 0) {
                    dprintf(fd, "time=%ld elapsed_s=%lld\n", (long)time(NULL), elapsed);
                    close(fd);
                }
            }
            kmsg("boot_completed=1 after %llds, exiting", elapsed);
            return 0;
        }
        elapsed = (now_ms() - start) / 1000LL;
        if (elapsed >= timeout) break;
        if (elapsed - last_log >= 30) {
            kmsg("waiting for %s (%llds/%ds)", PROP_BOOT_COMPLETED, elapsed, timeout);
            last_log = elapsed;
        }
        usleep(500000);
    }

    attempts = read_attempts() + 1;
    write_attempts(attempts);
    elapsed = (now_ms() - start) / 1000LL;
    kmsg("boot stall: %s not set after %llds (timeout=%ds, attempt=%d); dumping logs and rebooting to recovery",
         PROP_BOOT_COMPLETED, elapsed, timeout, attempts);
    collect_logs(attempts, elapsed);
    kmsg("log snapshot done, requesting recovery reboot");
    sync();
    reboot_recovery();
    return 1;
}
