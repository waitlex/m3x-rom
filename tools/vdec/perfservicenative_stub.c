/* Minimal libperfservicenative.so replacement for m3x (32-bit).
 * Why: hardware video decoder needs the MTK perf service bypassed (original
 * PerfServiceNative_userRegScn failure crashes OMX vdec), while the stock
 * audio primary HAL (audio.primary.mt6757.so.orig) links against
 * PerfServiceNative_userRegBigLittle / userRegScnConfig / userUnregScn /
 * userEnable / userDisable.  Export the full PerfServiceNative ABI as
 * harmless no-ops that report success (handle 0) so both dlopen paths work.
 */
#include <stddef.h>

int PerfServiceNative_userReg(int a, int b) { (void)a; (void)b; return 0; }
int PerfServiceNative_userRegBigLittle(int a, int b, int c, int d) { (void)a;(void)b;(void)c;(void)d; return 0; }
void PerfServiceNative_userUnreg(int h) { (void)h; }
int PerfServiceNative_userGetCapability(int cmd) { (void)cmd; return 0; }
int PerfServiceNative_userRegScn(void) { return 0; }
void PerfServiceNative_userRegScnConfig(int h, int cmd, int p1, int p2, int p3, int p4) { (void)h;(void)cmd;(void)p1;(void)p2;(void)p3;(void)p4; }
void PerfServiceNative_userUnregScn(int h) { (void)h; }
void PerfServiceNative_userEnable(int h) { (void)h; }
void PerfServiceNative_userEnableTimeout(int h, int t) { (void)h;(void)t; }
void PerfServiceNative_userEnableTimeoutMs(int h, int t) { (void)h;(void)t; }
void PerfServiceNative_userEnableAsync(int h) { (void)h; }
void PerfServiceNative_userEnableTimeoutAsync(int h, int t) { (void)h;(void)t; }
void PerfServiceNative_userEnableTimeoutMsAsync(int h, int t) { (void)h;(void)t; }
void PerfServiceNative_userDisable(int h) { (void)h; }
void PerfServiceNative_userResetAll(void) {}
void PerfServiceNative_userDisableAll(void) {}
void PerfServiceNative_boostEnable(int s) { (void)s; }
void PerfServiceNative_boostDisable(int s) { (void)s; }
void PerfServiceNative_boostEnableTimeout(int s, int t) { (void)s;(void)t; }
void PerfServiceNative_boostEnableTimeoutMs(int s, int t) { (void)s;(void)t; }
void PerfServiceNative_boostEnableAsync(int s) { (void)s; }
void PerfServiceNative_boostDisableAsync(int s) { (void)s; }
void PerfServiceNative_boostEnableTimeoutAsync(int s, int t) { (void)s;(void)t; }
void PerfServiceNative_boostEnableTimeoutMsAsync(int s, int t) { (void)s;(void)t; }
void PerfServiceNative_dumpAll(void) {}
void PerfServiceNative_setFavorPid(int pid) { (void)pid; }
void PerfServiceNative_setBoostThread(void) {}
void PerfServiceNative_restoreBoostThread(void) {}
void PerfServiceNative_notifyFrameUpdate(int level) { (void)level; }
void PerfServiceNative_notifyRenderTime(float t) { (void)t; }
void PerfServiceNative_notifyDisplayType(int type) { (void)type; }
void PerfServiceNative_notifyUserStatus(int type, int status) { (void)type;(void)status; }
const char* PerfServiceNative_getPackName(void) { return ""; }
int PerfServiceNative_getLastBoostPid(void) { return -1; }
int PerfServiceNative_getClusterInfo(int cmd, int id) { (void)cmd;(void)id; return 0; }
void PerfServiceNative_levelBoost(int level) { (void)level; }
int PerfServiceNative_getPackAttr(const char* packName, int cmd) { (void)packName;(void)cmd; return 0; }
