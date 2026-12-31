// M3X native backlight bridge daemon.
// Replaces the old /system/vendor/bin/m3x_bl_keepalive.sh shell loop.
// Reads the user's screen_brightness setting (falling back to DisplayManager
// mBrightness), mirrors the screen ON/OFF state into the kernel LED node.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string>

using std::string;

static const char* kLed = "/sys/class/leds/lcd-backlight/brightness";
static const char* kSettings = "/data/system/users/0/settings_system.xml";

static bool read_all(const char* path, string* out) {
    out->clear();
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, n);
    fclose(f);
    return true;
}

static int read_setting_brightness() {
    string xml;
    if (!read_all(kSettings, &xml)) return -1;
    size_t p = 0;
    while ((p = xml.find("name=\"screen_brightness\"", p)) != string::npos) {
        size_t end = xml.find("/>", p);
        if (end == string::npos) break;
        size_t vs = xml.find("value=\"", p);
        if (vs != string::npos && vs < end) {
            vs += 7;
            size_t ve = xml.find('"', vs);
            if (ve != string::npos && ve < end) return atoi(xml.substr(vs, ve - vs).c_str());
        }
        p = end + 2;
    }
    return -1;
}

static void read_display(int* screen_state, int* brightness) {
    *screen_state = 0;
    *brightness = -1;
    int fds[2];
    if (pipe(fds) != 0) return;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return; }
    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, STDIN_FILENO); dup2(dn, STDERR_FILENO); if (dn > 2) close(dn); }
        execl("/system/bin/dumpsys", "dumpsys", "display", (char*)nullptr);
        _exit(127);
    }
    close(fds[1]);
    string out;
    char buf[4096];
    ssize_t n;
    while ((n = read(fds[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
    close(fds[0]);
    int status;
    waitpid(pid, &status, 0);
    size_t p = out.find("mScreenState=");
    if (p != string::npos) {
        p += strlen("mScreenState=");
        *screen_state = out.compare(p, 2, "ON") == 0;
    }
    p = out.find("mBrightness=");
    if (p != string::npos) {
        p += strlen("mBrightness=");
        *brightness = atoi(out.c_str() + p);
    }
}

static int read_led() {
    string s;
    if (!read_all(kLed, &s)) return -1;
    return atoi(s.c_str());
}

int main() {
    for (;;) {
        int state = 0, disp_br = -1;
        read_display(&state, &disp_br);
        int set_br = read_setting_brightness();
        int v = 255;
        if (state) {
            if (set_br > 0) v = set_br;
            else if (disp_br >= 0) v = disp_br;
        } else {
            v = 0;
        }
        if (v != read_led()) {
            FILE* f = fopen(kLed, "w");
            if (f) { fprintf(f, "%d\n", v); fclose(f); }
        }
        sleep(1);
    }
    return 0;
}
