// M3X native mobile bring-up + keeper daemon.
// Replaces the old /data/local/tmp boot_mobile/cycle_mobile/ims_boot/rebuild
// shell scripts. Built into the ROM and started by init.
#define LOG_TAG "M3XMOBILED"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <functional>
#include <string>
#include <vector>
#include <sstream>
#include <algorithm>

using std::string;
using std::vector;

static const char* kLog = "/data/local/tmp/m3x_mobiled.log";

static void logmsg(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    FILE* f = fopen(kLog, "a");
    if (!f) return;
    time_t t = time(nullptr);
    struct tm tm;
    localtime_r(&t, &tm);
    fprintf(f, "%02d-%02d %02d:%02d:%02d %s\n", tm.tm_mon + 1, tm.tm_mday,
            tm.tm_hour, tm.tm_min, tm.tm_sec, buf);
    fclose(f);
}

static void sleep_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {}
}

static string getprop(const char* key) {
    char v[PROP_VALUE_MAX + 1] = {0};
    int n = __system_property_get(key, v);
    if (n <= 0) return "";
    return string(v, n);
}

static void setprop(const char* key, const char* val) {
    __system_property_set(key, val);
}

static void ctl_start(const char* svc) { setprop("ctl.start", svc); }
static void ctl_stop(const char* svc) { setprop("ctl.stop", svc); }

static bool read_file(const char* path, string* out) {
    if (!out) return false;
    out->clear();
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, n);
    fclose(f);
    return true;
}

static bool file_contains(const char* path, const char* needle) {
    string s;
    if (!read_file(path, &s)) return false;
    return s.find(needle) != string::npos;
}

static long long file_size(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return (long long)st.st_size;
}

static bool read_from(const char* path, long long offset, string* out) {
    out->clear();
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    if (offset > 0) fseeko(f, offset, SEEK_SET);
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, n);
    fclose(f);
    return true;
}

static bool write_file(const char* path, const char* data, bool append = false) {
    FILE* f = fopen(path, append ? "ab" : "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, strlen(data), f) == strlen(data);
    fclose(f);
    return ok;
}

static bool truncate_file(const char* path) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    fclose(f);
    return true;
}

static int find_pid(const char* name) {
    DIR* d = opendir("/proc");
    if (!d) return -1;
    struct dirent* de;
    while ((de = readdir(d)) != nullptr) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        int pid = atoi(de->d_name);
        if (pid <= 0) continue;
        char p[64];
        snprintf(p, sizeof(p), "/proc/%d/comm", pid);
        string comm;
        if (!read_file(p, &comm)) continue;
        while (!comm.empty() && (comm.back() == '\n' || comm.back() == '\r' || comm.back() == ' ')) comm.pop_back();
        if (comm == name) {
            closedir(d);
            return pid;
        }
    }
    closedir(d);
    return -1;
}

static void kill_name(const char* name) {
    for (int i = 0; i < 4; ++i) {
        int pid = find_pid(name);
        if (pid <= 0) break;
        kill(pid, SIGKILL);
        sleep_ms(100);
    }
}

static void kill_cmdline_contains(const char* substr) {
    DIR* d = opendir("/proc");
    if (!d) return;
    struct dirent* de;
    while ((de = readdir(d)) != nullptr) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        int pid = atoi(de->d_name);
        if (pid <= 1 || pid == getpid()) continue;
        char p[64];
        snprintf(p, sizeof(p), "/proc/%d/cmdline", pid);
        string cmd;
        if (!read_file(p, &cmd)) continue;
        for (char& c : cmd) if (c == '\0') c = ' ';
        if (cmd.find(substr) != string::npos) kill(pid, SIGKILL);
    }
    closedir(d);
}

static void kill_ims_procs() {
    const char* names[] = {"imspa_cli", "imspa_cli_new", "imspa_cli_new6", "imspa_cli_new7",
                           "volte_stack", "volte_ua", "volte_imcb", "volta_imcb"};
    for (const char* n : names) kill_name(n);
    kill_cmdline_contains("com.m3x.imsnet.ImsNetRequest");
}

static vector<string> split_ws(const string& s) {
    vector<string> out;
    std::istringstream iss(s);
    string t;
    while (iss >> t) out.push_back(t);
    return out;
}

static int run_wait(const vector<string>& args, int timeout_ms = 4000) {
    if (args.empty()) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) {
            dup2(dn, STDIN_FILENO);
            dup2(dn, STDOUT_FILENO);
            dup2(dn, STDERR_FILENO);
            if (dn > 2) close(dn);
        }
        vector<char*> av;
        for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
        av.push_back(nullptr);
        execv(av[0], av.data());
        _exit(127);
    }
    int status = 0;
    int waited = 0;
    while (waited < timeout_ms) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        sleep_ms(50);
        waited += 50;
    }
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
    return -1;
}

static bool wait_until(const std::function<bool()>& pred, int timeout_ms, int poll_ms = 200) {
    int waited = 0;
    while (waited <= timeout_ms) {
        if (pred()) return true;
        sleep_ms(poll_ms);
        waited += poll_ms;
    }
    return pred();
}

static void enable_data() {
    vector<string> cmd = {"/system/bin/cmd", "phone", "data", "enable"};
    run_wait(cmd, 5000);
}

static void write_at(const char* at) {
    write_file("/data/local/tmp/m3x_at", at, false);
}

static bool cycle_mobile() {
    logmsg("cycle start");
    ctl_stop("mal-daemon");
    ctl_stop("ril-proxy");
    kill_name("mtkmal");
    sleep_ms(1000);
    setprop("ril.muxreport", "0");
    ctl_stop("volte_imcb");
    ctl_stop("volte_ua");
    ctl_stop("volte_stack");
    sleep_ms(1000);
    const char* kill_names[] = {"rild", "rilproxy", "mtkmal", "viarild", "volta_imcb",
        "volte_imcb", "volte_ua", "volte_stack", "imspa_cli", "imspa_cli_new"};
    for (const char* n : kill_names) kill_name(n);
    sleep_ms(2000);
    ctl_start("rild");
    wait_until([] { return getprop("init.svc.rild") == "running"; }, 10000, 500);
    sleep_ms(2000);
    if (getprop("init.svc.ril-proxy") != "running") {
        ctl_start("ril-proxy");
        sleep_ms(2000);
    }
    // Let mtk-ril finish its own AT bring-up before injecting CFUN.
    sleep_ms(10000);
    if (getprop("gsm.sim.state") != "LOADED") {
        write_at("AT+CFUN=0");
        sleep_ms(4000);
        write_at("AT+CFUN=1");
        sleep_ms(8000);
    }
    sleep_ms(2000);
    write_at("AT+CGREG=3");
    sleep_ms(2000);
    setprop("ril.mal.socket", "m3x-mal");
    ctl_start("mal-daemon");
    sleep_ms(6000);
    ctl_start("viarild");
    sleep_ms(5000);
    enable_data();
    sleep_ms(2000);
    write_at("AT+CFUN=1");
    sleep_ms(22000);
    write_at("AT+CGREG=3");
    sleep_ms(3000);
    kill_name("com.android.phone");
    sleep_ms(5000);
    string net = getprop("gsm.network.type");
    for (int i = 0; i < 12 && net != "LTE"; ++i) {
        if (i == 4 && getprop("gsm.sim.state") == "LOADED") write_at("AT+CGREG=3");
        sleep_ms(3000);
        net = getprop("gsm.network.type");
    }
    string sim = getprop("gsm.sim.state");
    string op = getprop("gsm.operator.numeric");
    logmsg("cycle done NET=%s SIM=%s OP=%s", net.c_str(), sim.c_str(), op.c_str());
    if (net != "LTE") {
        logmsg("ABORT_NO_LTE");
        return false;
    }
    return true;
}

static bool global_ipv6(const char* iface, string* out) {
    out->clear();
    struct ifaddrs* ifa = nullptr;
    if (getifaddrs(&ifa) != 0) return false;
    for (struct ifaddrs* p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET6) continue;
        if (strcmp(p->ifa_name, iface) != 0) continue;
        auto* sa = reinterpret_cast<struct sockaddr_in6*>(p->ifa_addr);
        if (IN6_IS_ADDR_LINKLOCAL(&sa->sin6_addr) || IN6_IS_ADDR_LOOPBACK(&sa->sin6_addr) ||
            IN6_IS_ADDR_UNSPECIFIED(&sa->sin6_addr)) continue;
        char buf[INET6_ADDRSTRLEN];
        if (inet_ntop(AF_INET6, &sa->sin6_addr, buf, sizeof(buf))) {
            *out = buf;
            freeifaddrs(ifa);
            return true;
        }
    }
    freeifaddrs(ifa);
    return false;
}

static string ipv6_prefix64(const string& local6) {
    vector<string> parts;
    size_t start = 0;
    for (int i = 0; i < 4; ++i) {
        size_t pos = local6.find(':', start);
        if (pos == string::npos) return "";
        parts.push_back(local6.substr(start, pos - start));
        start = pos + 1;
    }
    return parts[0] + ":" + parts[1] + ":" + parts[2] + ":" + parts[3] + "::";
}

static string route_table_for(const char* iface) {
    string s;
    if (read_file("/data/misc/net/rt_tables", &s)) {
        std::istringstream iss(s);
        string line;
        while (std::getline(iss, line)) {
            auto t = split_ws(line);
            if (t.size() >= 2 && t[1] == iface) return t[0];
        }
    }
    char p[128];
    snprintf(p, sizeof(p), "/sys/class/net/%s/ifindex", iface);
    string idx;
    read_file(p, &idx);
    int ifidx = atoi(idx.c_str());
    if (ifidx <= 0) ifidx = (int)if_nametoindex(iface);
    char tbl[32];
    snprintf(tbl, sizeof(tbl), "%d", 1000 + ifidx);
    return tbl;
}

static void run_ip(const vector<string>& a) {
    vector<string> cmd = {"/system/bin/ip"};
    cmd.insert(cmd.end(), a.begin(), a.end());
    run_wait(cmd, 4000);
}

static void start_bg(const vector<string>& args, const vector<string>& envs, const char* out_path) {
    pid_t pid = fork();
    if (pid != 0) {
        if (pid > 0) logmsg("spawn %s pid=%d", args[0].c_str(), (int)pid);
        return;
    }
    setsid();
    int fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    int dn = open("/dev/null", O_RDONLY);
    if (dn >= 0) { dup2(dn, STDIN_FILENO); if (dn > 2) close(dn); }
    if (fd >= 0) {
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > 2) close(fd);
    }
    for (const auto& e : envs) putenv(const_cast<char*>(e.c_str()));
    vector<char*> av;
    for (const auto& a : args) av.push_back(const_cast<char*>(a.c_str()));
    av.push_back(nullptr);
    execv(av[0], av.data());
    _exit(127);
}

static bool last_reg_is_registered(const char* path) {
    string s;
    if (!read_file(path, &s)) return false;
    std::istringstream iss(s);
    string line, last;
    while (std::getline(iss, line)) {
        if (line.find("VoLTE REG: Reg[0] = ") != string::npos) last = line;
    }
    return last.find("Reg[0] = Registered") != string::npos;
}

static void write_ims_route_and_start(const char* iface, const string& netid, const string& cid,
                                      const string& local6, const string& pc1, const string& pc2) {
    string prefix = ipv6_prefix64(local6);
    string tbl = route_table_for(iface);
    logmsg("rebuild IFACE=%s TBL=%s NETID=%s CID=%s LOCAL6=%s PREFIX=%s",
           iface, tbl.c_str(), netid.c_str(), cid.c_str(), local6.c_str(), prefix.c_str());
    string from = prefix + "/64";
    for (const char* pref : {"1000", "18000"}) {
        run_ip({"-6", "rule", "del", "pref", pref, "from", from, "lookup", tbl});
        run_ip({"-6", "rule", "del", "pref", pref, "from", from, "lookup", iface});
    }
    run_ip({"-6", "route", "replace", from, "dev", iface, "table", tbl});
    run_ip({"-6", "route", "replace", "default", "dev", iface, "table", tbl});
    run_ip({"-6", "rule", "add", "pref", "1000", "from", from, "lookup", tbl});
    run_ip({"-6", "rule", "add", "pref", "18000", "from", from, "lookup", tbl});

    kill_ims_procs();
    sleep_ms(1000);
    ctl_stop("volte_stack");
    ctl_stop("volte_ua");
    ctl_stop("volte_imcb");
    sleep_ms(1000);
    string key = string("net.ipv6.") + iface + ".prefix";
    setprop(key.c_str(), prefix.c_str());
    unlink("/data/local/tmp/m3x_inject.bin");
    truncate_file("/data/local/tmp/imspa_probe.out");
    truncate_file("/data/local/tmp/m3xstk.log");
    truncate_file("/data/local/tmp/imcb_ccci.log");
    truncate_file("/data/local/tmp/ua_rx.log");

    vector<string> envs = {
        "M3X_TYPE=6", "M3X_EMERG=1", "M3X_V4=0", "M3X_PDPTYPE=1",
        "M3X_CID=" + cid, string("M3X_ACK_IFACE=") + iface,
        "M3X_LOCAL6=" + local6, "M3X_PCSCF1=" + pc1, "M3X_PCSCF2=" + pc2,
    };
    start_bg({"/system/bin/imspa_cli_new", "900003", netid, iface, "5060", "0", "1"},
             envs, "/data/local/tmp/imspa_probe.out");
    sleep_ms(1000);
    ctl_start("volte_stack");
    sleep_ms(1000);
    ctl_start("volte_ua");
    sleep_ms(3000);
    ctl_start("volte_imcb");
    sleep_ms(3000);
    sleep_ms(12000);
}

static bool rebuild_and_wait_register(const char* iface, const string& netid, const string& cid,
                                      const string& local6, const string& pc1, const string& pc2) {
    write_ims_route_and_start(iface, netid, cid, local6, pc1, pc2);
    if (!file_contains("/data/local/tmp/imspa_probe.out", "rx id=900008")) {
        logmsg("IMSPA_NO_PDN_IND iface=%s cid=%s netid=%s",
               iface, cid.c_str(), netid.c_str());
        return false;
    }
    bool ok = false;
    int vpid = -1;
    for (int i = 0; i < 30; ++i) {
        vpid = find_pid("volte_stack");
        if (vpid > 0) {
            char vlog[128];
            snprintf(vlog, sizeof(vlog), "/data/local/tmp/vlog_stack_%d.log", vpid);
            if (last_reg_is_registered(vlog)) {
                ok = true;
                break;
            }
        }
        sleep_ms(1000);
    }
    if (!ok) {
        logmsg("IMS_REG_TIMEOUT vpid=%d", vpid);
        return false;
    }
    sleep_ms(4000);
    logmsg("IMS_OK vpid=%d imspa=%d stack=%d ua=%d imcb=%d", vpid,
           find_pid("imspa_cli_new"), find_pid("volte_stack"),
           find_pid("volte_ua"), find_pid("volte_imcb"));
    return true;
}

static bool ims_boot() {
    const string pc1 = "240e:f8:f805::28";
    const string pc2 = "240e:f8:f805::43";
    enable_data();
    for (int attempt = 1; attempt <= 4; ++attempt) {
        logmsg("ims attempt=%d sim=%s net=%s", attempt,
               getprop("gsm.sim.state").c_str(), getprop("gsm.network.type").c_str());
        kill_ims_procs();
        ctl_stop("volte_stack");
        ctl_stop("volte_ua");
        ctl_stop("volte_imcb");
        sleep_ms(1000);
        truncate_file("/data/local/tmp/imsnet_now.out");
        long long shim_start = file_size("/data/local/tmp/shimlog.txt");
        if (shim_start < 0) shim_start = 0;
        start_bg({"/system/bin/app_process", "/system/bin", "com.m3x.imsnet.ImsNetRequest"},
                 {"CLASSPATH=/system/etc/m3x/imsnet.dex"}, "/data/local/tmp/imsnet_now.out");
        bool avail = wait_until([] {
            return file_contains("/data/local/tmp/imsnet_now.out", "onAvailable") &&
                   file_contains("/data/local/tmp/imsnet_now.out", "InterfaceName:");
        }, 25000, 500);
        string out;
        read_file("/data/local/tmp/imsnet_now.out", &out);
        string netid, iface;
        {
            std::istringstream iss(out);
            string line;
            while (std::getline(iss, line)) {
                if (line.find("onAvailable") == string::npos) continue;
                auto t = split_ws(line);
                if (t.size() >= 3) netid = t[2];
                for (size_t i = 0; i + 1 < t.size(); ++i) {
                    if (t[i] == "InterfaceName:") { iface = t[i + 1]; break; }
                }
            }
        }
        string cid;
        for (int j = 0; j < 8 && cid.empty(); ++j) {
            string appended;
            read_from("/data/local/tmp/shimlog.txt", shim_start, &appended);
            std::istringstream iss(appended);
            string line;
            while (std::getline(iss, line)) {
                if (line.find("AT+CGDCONT=") == string::npos || line.find("\"ims\"") == string::npos) continue;
                size_t p = line.find("AT+CGDCONT=");
                p += strlen("AT+CGDCONT=");
                size_t q = p;
                while (q < line.size() && line[q] >= '0' && line[q] <= '9') ++q;
                if (q > p) cid = line.substr(p, q - p);
            }
            if (cid.empty()) sleep_ms(1000);
        }
        logmsg("imsnet avail=%d netid=%s iface=%s cid=%s", avail ? 1 : 0,
               netid.c_str(), iface.c_str(), cid.c_str());
        if (netid.empty() || iface.empty() || cid.empty()) {
            string shortout = out.substr(0, std::min<size_t>(out.size(), 300));
            std::replace(shortout.begin(), shortout.end(), '\n', ' ');
            logmsg("imsnet request failed output=%s", shortout.c_str());
            sleep_ms(5000);
            continue;
        }
        string local6;
        for (int i = 0; i < 15 && local6.empty(); ++i) {
            global_ipv6(iface.c_str(), &local6);
            if (local6.empty()) sleep_ms(1000);
        }
        if (local6.empty()) {
            logmsg("no global IPv6 on %s", iface.c_str());
            sleep_ms(5000);
            continue;
        }
        logmsg("pdn iface=%s local6=%s", iface.c_str(), local6.c_str());
        if (rebuild_and_wait_register(iface.c_str(), netid, cid, local6, pc1, pc2)) {
            logmsg("SMS=ok via IMS registered");
            return true;
        }
    }
    logmsg("IMS_BOOT_FAILED");
    return false;
}

static bool ims_procs_alive() {
    return find_pid("imspa_cli_new") > 0 && find_pid("volte_stack") > 0 &&
           find_pid("volte_ua") > 0 && find_pid("volte_imcb") > 0;
}

static void ims_restart_with_cycle() {
    logmsg("keeper ims missing/unregistered -> ims_boot");
    if (ims_boot()) return;
    logmsg("keeper ims failed -> cycle");
    if (cycle_mobile()) {
        bool ok = ims_boot();
        logmsg("keeper retry ims rc=%d", ok ? 0 : 1);
    }
}

static void keeper_loop() {
    int bad = 0, regbad = 0;
    for (;;) {
        sleep_ms(60000);
        string net = getprop("gsm.network.type");
        string sim = getprop("gsm.sim.state");
        if (net != "LTE" || sim != "LOADED") {
            ++bad;
            logmsg("keeper bad=%d sim=%s net=%s", bad, sim.c_str(), net.c_str());
            if (bad >= 3) {
                bad = 0;
                logmsg("keeper LTE lost -> cycle");
                bool ok = cycle_mobile();
                logmsg("keeper cycle rc=%d sim=%s net=%s", ok ? 0 : 1,
                       getprop("gsm.sim.state").c_str(), getprop("gsm.network.type").c_str());
                if (getprop("gsm.network.type") == "LTE") ims_boot();
            }
            continue;
        }
        bad = 0;
        if (!ims_procs_alive()) {
            ims_restart_with_cycle();
            regbad = 0;
            continue;
        }
        int vpid = find_pid("volte_stack");
        char vlog[128];
        snprintf(vlog, sizeof(vlog), "/data/local/tmp/vlog_stack_%d.log", vpid);
        if (last_reg_is_registered(vlog)) {
            regbad = 0;
        } else {
            ++regbad;
            logmsg("keeper ims not registered regbad=%d", regbad);
            if (regbad >= 2) {
                regbad = 0;
                ims_restart_with_cycle();
            }
        }
    }
}

int main() {
    logmsg("m3x_mobiled start pid=%d", getpid());
    int waited = 0;
    for (; waited < 20; ++waited) {
        if (getprop("gsm.network.type") == "LTE" && getprop("gsm.sim.state") == "LOADED") break;
        sleep_ms(1000);
    }
    logmsg("post-boot wait=%ds sim=%s net=%s", waited, getprop("gsm.sim.state").c_str(),
           getprop("gsm.network.type").c_str());
    logmsg("initial cycle");
    bool ok = false;
    cycle_mobile();
    for (int attempt = 1; attempt <= 3; ++attempt) {
        if (getprop("gsm.network.type") == "LTE" && getprop("gsm.sim.state") == "LOADED") {
            ok = ims_boot();
            logmsg("ims_boot rc=%d", ok ? 0 : 1);
            if (ok) break;
        }
        logmsg("ims_boot failed attempt=%d -> clean cycle", attempt);
        cycle_mobile();
        sleep_ms(5000);
    }
    logmsg("bringup done ok=%d sim=%s net=%s imspa=%d stack=%d ua=%d imcb=%d", ok ? 1 : 0,
           getprop("gsm.sim.state").c_str(), getprop("gsm.network.type").c_str(),
           find_pid("imspa_cli_new"), find_pid("volte_stack"),
           find_pid("volte_ua"), find_pid("volte_imcb"));
    keeper_loop();
    return 0;
}
