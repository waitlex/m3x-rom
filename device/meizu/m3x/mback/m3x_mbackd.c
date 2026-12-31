/*
 * m3x_mbackd - minimal Meizu M3X mBack/Fingerprint HAL host daemon
 *
 * Flyme's goodixfingerprintd is a fingerprint HIDL-ish binder service that
 * (1) dlopens libgf_hal.so, (2) calls gf_hal_init(cfg) with a callback table
 * pointer, and (3) exposes navigate() -> gf_hal_navigate(handle, mode).
 * LineageOS 17.1 does not talk to that Meizu-proprietary daemon, so the
 * Goodix GF318M + Microtrust TEE stack never gets initialised and mBack
 * gestures do nothing.  This daemon performs the minimal init sequence and
 * enables navigation so the TEE TA emits back/home key events through
 * libgf_hal -> /dev/goodix_fp ioctls -> kernel input device "gf-keys".
 *
 * All bring-up waits happen here (no shell wrapper / boot hook): it waits for
 * the Goodix/TEEI device nodes and the teei_daemon "soter.teei.init" state,
 * then initialises the Goodix HAL.  init restarts the service if it exits.
 */
#define LOG_TAG "M3XMBACK"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <dlfcn.h>
#include <signal.h>
#include <errno.h>
#include <sys/system_properties.h>
#include <android/log.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

typedef int (*gf_hal_init_t)(void *cfg);
typedef int (*gf_hal_navigate_t)(void *handle, int mode);
typedef int (*gf_hal_exit_t)(void);
typedef int (*gf_hal_screen_on_t)(void *handle);

static gf_hal_init_t      p_gf_hal_init;
static gf_hal_navigate_t  p_gf_hal_navigate;
static gf_hal_exit_t      p_gf_hal_exit;
static gf_hal_screen_on_t p_gf_hal_screen_on;

static volatile sig_atomic_t g_stop;

static int wait_for_path(const char *path, int timeout_s)
{
	int waited = 0;

	while (access(path, F_OK) != 0) {
		if (waited >= timeout_s) {
			LOGE("wait %s: timeout after %ds", path, timeout_s);
			return -1;
		}
		if (waited % 5 == 0)
			LOGI("wait %s: %ds", path, waited);
		sleep(1);
		waited++;
	}
	LOGI("wait %s: ready after %ds", path, waited);
	return 0;
}

static int wait_for_prop(const char *name, const char *want, int timeout_s)
{
	char value[PROP_VALUE_MAX];
	int waited = 0;
	int len;

	while (1) {
		memset(value, 0, sizeof(value));
		len = __system_property_get(name, value);
		if (len > 0 && !strcmp(value, want)) {
			LOGI("wait prop %s=%s: ready after %ds", name, value, waited);
			return 0;
		}
		if (waited >= timeout_s) {
			LOGE("wait prop %s=%s: timeout after %ds (now %s)",
			     name, want, timeout_s, len > 0 ? value : "<unset>");
			return -1;
		}
		if (waited % 5 == 0)
			LOGI("wait prop %s=%s: %ds (now %s)", name, want, waited,
			     len > 0 ? value : "<unset>");
		sleep(1);
		waited++;
	}
}

/*
 * libgf_hal invokes cfg->callback(msg) where msg[0] is a message id
 * (0..8) followed by integer payload fields (see goodixfingerprintd 0x5ba8).
 * We only need to log; key injection happens inside the HAL itself.
 */
static void hal_event_cb(void *msg)
{
	int id = msg ? *(int *)msg : -1;
	int a = 0, b = 0, c = 0;
	if (msg) {
		memcpy(&a, (char *)msg + 8, 4);
		memcpy(&b, (char *)msg + 12, 4);
		memcpy(&c, (char *)msg + 16, 4);
	}
	LOGI("event cb msg=%d a=%d b=%d c=%d", id, a, b, c);
}

struct hal_cfg {
	void (*cb)(void *);
};

static void on_sig(int sig)
{
	(void)sig;
	g_stop = 1;
}

int main(int argc, char **argv)
{
	void *lib;
	int rc, mode = 1;
	struct hal_cfg cfg;
	int loop = 1;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--no-loop"))
			loop = 0;
		else if (!strcmp(argv[i], "--mode") && i + 1 < argc)
			mode = atoi(argv[++i]);
	}
	if (getenv("M3XMBACK_MODE"))
		mode = atoi(getenv("M3XMBACK_MODE"));

	signal(SIGTERM, on_sig);
	signal(SIGINT, on_sig);

	/* Kernel Goodix driver registers /dev/goodix_fp after SPI/TEE probe. */
	if (wait_for_path("/dev/goodix_fp", 180) < 0)
		return 1;

	/* teei_daemon initialises Soter OS and publishes soter.teei.init. */
	if (wait_for_path("/dev/teei_fp", 60) < 0)
		return 1;
	wait_for_prop("soter.teei.init", "INIT_OK", 60);

	lib = dlopen("/system/lib64/libgf_hal.so", RTLD_NOW | RTLD_GLOBAL);
	if (!lib)
		lib = dlopen("libgf_hal.so", RTLD_NOW | RTLD_GLOBAL);
	if (!lib) {
		LOGE("dlopen libgf_hal.so failed: %s", dlerror());
		return 1;
	}
	p_gf_hal_init = (gf_hal_init_t)dlsym(lib, "gf_hal_init");
	p_gf_hal_navigate = (gf_hal_navigate_t)dlsym(lib, "gf_hal_navigate");
	p_gf_hal_exit = (gf_hal_exit_t)dlsym(lib, "gf_hal_exit");
	p_gf_hal_screen_on = (gf_hal_screen_on_t)dlsym(lib, "gf_hal_screen_on");
	LOGI("symbols init=%p navigate=%p exit=%p screen_on=%p",
	     (void *)p_gf_hal_init, (void *)p_gf_hal_navigate,
	     (void *)p_gf_hal_exit, (void *)p_gf_hal_screen_on);
	if (!p_gf_hal_init || !p_gf_hal_navigate) {
		LOGE("gf_hal symbols missing");
		return 1;
	}

	cfg.cb = hal_event_cb;
	rc = p_gf_hal_init(&cfg);
	LOGI("gf_hal_init -> %d", rc);
	if (rc) {
		LOGE("gf_hal_init failed (%d), abort", rc);
		return 2;
	}

	/* Flyme framework calls screen_on when the display wakes; the HAL
	 * forwards it to the TEE (cmd 1017) so navigation/touch state is on. */
	if (p_gf_hal_screen_on) {
		int sret = p_gf_hal_screen_on(&cfg);
		LOGI("gf_hal_screen_on -> %d", sret);
	}

	rc = p_gf_hal_navigate(&cfg, mode);
	LOGI("gf_hal_navigate(mode=%d) -> %d", mode, rc);

	if (!loop)
		return rc ? 3 : 0;

	while (!g_stop)
		sleep(1);

	LOGI("stopping");
	if (p_gf_hal_exit)
		p_gf_hal_exit();
	return 0;
}
