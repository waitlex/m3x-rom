/*
 * m3x_wifid - Meizu M3X (MT6757) WiFi connection repair service.
 *
 * Replaces the bring-up shell script /system/bin/m3x_wifi_fix.sh (+ the
 * app_process WifiCtl dex) with a self-contained native daemon built into the
 * ROM. Same logic as the validated script:
 *
 *   1. wait until wlan0 exists and the MTK wpa_supplicant control socket
 *      (/data/misc/wifi/sockets/wlan0) accepts commands;
 *   2. find the saved network in supplicant (LIST_NETWORKS);
 *      if it is missing or DISABLED (framework marked it temporarily disabled
 *      after ASSOC-REJECT status_code=16), ask WifiManager to re-enable it via
 *      the wifi binder service (enableNetwork, transaction 18, disableOthers=true);
 *   3. sanitize the supplicant params the framework pushes for that network
 *      (bssid / ieee80211w=3 / "WPA-PSK FT-PSK WPA-PSK-SHA256" / "WPA RSN" /
 *      TKIP / scan_ssid=0) down to bssid="" ieee80211w=0 key_mgmt=WPA-PSK
 *      proto=RSN pairwise=CCMP group=CCMP scan_ssid=1;
 *   4. while wpa_state != COMPLETED, re-issue SELECT_NETWORK (throttled 6 s).
 *
 * No Java, no libbinder: the wpa control interface is a plain AF_UNIX DGRAM
 * socket, and the wifi binder call is issued through the platform's native
 * /system/bin/service helper.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <string>
#include <vector>

static const char* const kCtrlDir = "/data/misc/wifi/sockets";
static const char* const kCtrlIf = "/data/misc/wifi/sockets/wlan0";
static const char* const kLogPath = "/data/local/tmp/m3x_wifid.log";
static const char* const kSsidUtf8 = "\xe9\x97\xaa\xe7\x94\xb5\xe6\x97\x8b\xe9\xa3\x8e\xe5\x8a\x88";
static const char* const kSsidEsc =
    "\\xe9\\x97\\xaa\\xe7\\x94\\xb5\\xe6\\x97\\x8b\\xe9\\xa3\\x8e\\xe5\\x8a\\x88";
static const char* const kServicePkg = "com.android.shell";

static void logMsg(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

static void logMsg(const char* fmt, ...) {
    struct stat st;
    if (stat(kLogPath, &st) == 0 && st.st_size > 200000) {
        std::string oldp = std::string(kLogPath) + ".old";
        rename(kLogPath, oldp.c_str());
    }
    FILE* f = fopen(kLogPath, "ae");
    if (!f) return;
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    fprintf(f, "%02d-%02d %02d:%02d:%02d ", tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
            tm.tm_sec);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ---------------------------------------------------------------------------
class WpaCtrl {
  public:
    WpaCtrl() = default;
    ~WpaCtrl() { closeConn(); }

    bool openConn() {
        closeConn();
        fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd_ < 0) return false;
        char local[108];
        snprintf(local, sizeof(local), "%s/wpa_ctrl_%d-%d", kCtrlDir, (int)getpid(),
                 sCounter_++);
        struct sockaddr_un la;
        memset(&la, 0, sizeof(la));
        la.sun_family = AF_UNIX;
        strncpy(la.sun_path, local, sizeof(la.sun_path) - 1);
        unlink(local);
        if (bind(fd_, (struct sockaddr*)&la, sizeof(la)) < 0) {
            closeConn();
            return false;
        }
        localPath_ = local;
        struct sockaddr_un da;
        memset(&da, 0, sizeof(da));
        da.sun_family = AF_UNIX;
        strncpy(da.sun_path, kCtrlIf, sizeof(da.sun_path) - 1);
        if (connect(fd_, (struct sockaddr*)&da, sizeof(da)) < 0) {
            closeConn();
            return false;
        }
        return true;
    }

    std::string command(const std::string& cmd, int timeoutMs = 1500) {
        if (fd_ < 0 && !openConn()) return "FAIL";
        if (send(fd_, cmd.data(), cmd.size(), 0) < 0) {
            closeConn();
            return "FAIL";
        }
        std::string out;
        char buf[8192];
        for (;;) {
            struct pollfd p;
            p.fd = fd_;
            p.events = POLLIN;
            p.revents = 0;
            int r = poll(&p, 1, timeoutMs);
            if (r <= 0) break;
            ssize_t n = recv(fd_, buf, sizeof(buf), 0);
            if (n <= 0) {
                closeConn();
                break;
            }
            out.append(buf, (size_t)n);
            if (out.back() == '\n') break;
        }
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (out.size() >= 3 && out[0] == '<') {
            size_t gt = out.find('>');
            if (gt != std::string::npos && gt <= 4) out.erase(0, gt + 1);
        }
        return out.empty() ? "FAIL" : out;
    }

  private:
    void closeConn() {
        if (fd_ >= 0) close(fd_);
        fd_ = -1;
        if (!localPath_.empty()) {
            unlink(localPath_.c_str());
            localPath_.clear();
        }
    }

    int fd_ = -1;
    std::string localPath_;
    static int sCounter_;
};

int WpaCtrl::sCounter_ = 0;

// ---------------------------------------------------------------------------
static bool wifiEnsureNetwork(int netId) {
    int pfd[2];
    if (pipe(pfd) < 0) return false;
    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    if (pid == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[0]);
        close(pfd[1]);
        char nid[16];
        snprintf(nid, sizeof(nid), "%d", netId);
        execl("/system/bin/service", "service", "call", "wifi", "18", "i32", nid, "i32", "1",
              "s16", kServicePkg, (char*)nullptr);
        _exit(127);
    }
    close(pfd[1]);
    std::string out;
    char b[512];
    ssize_t n;
    while ((n = read(pfd[0], b, sizeof(b))) > 0) out.append(b, (size_t)n);
    close(pfd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return out.find("00000001") != std::string::npos;
}

static bool sysNetExists(const char* name) {
    char path[64];
    snprintf(path, sizeof(path), "/sys/class/net/%s", name);
    return access(path, F_OK) == 0;
}

static std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t nl = s.find('\n', start);
        if (nl == std::string::npos) nl = s.size();
        out.push_back(s.substr(start, nl - start));
        start = nl + 1;
    }
    return out;
}

static int findSavedNetwork(const std::string& list, bool* disabled) {
    *disabled = false;
    auto lines = splitLines(list);
    for (size_t i = 1; i < lines.size(); i++) {
        const std::string& ln = lines[i];
        size_t t1 = ln.find('\t');
        if (t1 == std::string::npos) continue;
        size_t t2 = ln.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        std::string id = ln.substr(0, t1);
        std::string ssid = ln.substr(t1 + 1, t2 - t1 - 1);
        std::string rest = ln.substr(t2 + 1);
        if (ssid != kSsidEsc && ssid != kSsidUtf8) continue;
        if (rest.find("DISABLED") != std::string::npos) *disabled = true;
        return atoi(id.c_str());
    }
    return -1;
}

static std::string statusValue(const std::string& status, const std::string& key) {
    auto lines = splitLines(status);
    std::string prefix = key + "=";
    for (const auto& ln : lines) {
        if (ln.compare(0, prefix.size(), prefix) == 0) return ln.substr(prefix.size());
    }
    return "";
}

static void runLoop() {
    long lastForce = 0;
    long lastEnsure = 0;
    std::string lastState;

    for (;;) {
        time_t now = time(nullptr);
        if (!sysNetExists("wlan0")) {
            sleep(2);
            continue;
        }
        WpaCtrl w;
        if (!w.openConn()) {
            sleep(2);
            continue;
        }

        std::string list = w.command("LIST_NETWORKS");
        bool disabled = false;
        int nid = findSavedNetwork(list, &disabled);
        if (nid < 0) {
            if (now - lastEnsure >= 10) {
                bool r = wifiEnsureNetwork(0);
                logMsg("no_supplicant_network -> ensure enable=%s", r ? "true" : "false");
                lastEnsure = now;
            }
            sleep(2);
            continue;
        }
        std::string ids = std::to_string(nid);
        if (disabled) {
            if (now - lastEnsure >= 10) {
                bool r = wifiEnsureNetwork(nid);
                logMsg("supplicant_disabled -> ensure enable=%s", r ? "true" : "false");
                lastEnsure = now;
            }
        }

        std::string bssid = w.command("GET_NETWORK " + ids + " bssid");
        std::string pmf = w.command("GET_NETWORK " + ids + " ieee80211w");
        std::string km = w.command("GET_NETWORK " + ids + " key_mgmt");
        std::string proto = w.command("GET_NETWORK " + ids + " proto");
        std::string pair = w.command("GET_NETWORK " + ids + " pairwise");
        std::string grp = w.command("GET_NETWORK " + ids + " group");
        std::string scan = w.command("GET_NETWORK " + ids + " scan_ssid");
        if (bssid != "FAIL" || pmf != "0" || km != "WPA-PSK" || proto != "RSN" || pair != "CCMP" ||
            grp != "CCMP" || scan != "1") {
            w.command("SET_NETWORK " + ids + " bssid \"\"");
            w.command("SET_NETWORK " + ids + " ieee80211w 0");
            w.command("SET_NETWORK " + ids + " key_mgmt WPA-PSK");
            w.command("SET_NETWORK " + ids + " proto RSN");
            w.command("SET_NETWORK " + ids + " pairwise CCMP");
            w.command("SET_NETWORK " + ids + " group CCMP");
            w.command("SET_NETWORK " + ids + " scan_ssid 1");
            logMsg("sanitized nid=%d was bssid=%s pmf=%s km=[%s] proto=[%s] pair=[%s] grp=[%s] "
                   "scan=%s",
                   nid, bssid.c_str(), pmf.c_str(), km.c_str(), proto.c_str(), pair.c_str(),
                   grp.c_str(), scan.c_str());
        }

        std::string status = w.command("STATUS");
        std::string st = statusValue(status, "wpa_state");
        if (st.empty()) st = "UNKNOWN";
        if (st != "COMPLETED") {
            if (st != lastState) logMsg("state=%s", st.c_str());
            if (now - lastForce >= 6) {
                w.command("SELECT_NETWORK " + ids);
                lastForce = now;
            }
        } else {
            if (st != lastState) logMsg("state=COMPLETED");
        }
        lastState = st;
        sleep(2);
    }
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc > 1 && strcmp(argv[1], "ensure") == 0) {
        int nid = argc > 2 ? atoi(argv[2]) : 0;
        bool r = wifiEnsureNetwork(nid);
        printf("enableNetwork(%d)=%s\n", nid, r ? "true" : "false");
        return r ? 0 : 1;
    }
    if (argc > 1 && strcmp(argv[1], "status") == 0) {
        WpaCtrl w;
        if (!w.openConn()) {
            printf("open %s failed: %s\n", kCtrlIf, strerror(errno));
            return 1;
        }
        printf("LIST_NETWORKS:\n%s\n", w.command("LIST_NETWORKS").c_str());
        printf("STATUS:\n%s\n", w.command("STATUS").c_str());
        return 0;
    }
    logMsg("m3x_wifid starting (pid %d)", (int)getpid());
    runLoop();
    return 0;
}
