#!/system/bin/sh
# M3X boot-time mobile bring-up + keeper.
# Ensures SIM/LTE is up (re-running the proven RIL ordering if init boot left
# rild stuck), then starts IMS/VoLTE for SMS and calling.  After bring-up it
# supervises LTE and the IMS stack and repairs them if they disappear.
LOG=/data/local/tmp/m3x_boot_mobile.log
LOCK=/data/local/tmp/m3x_boot_mobile.pid
log() { echo "$(date '+%m-%d %H:%M:%S') $*" >> "$LOG"; }

if [ -f "$LOCK" ]; then
  old=$(cat "$LOCK" 2>/dev/null)
  if [ -n "$old" ] && [ "$old" != "$$" ] && [ -d "/proc/$old" ] && grep -q m3x_boot_mobile "/proc/$old/cmdline" 2>/dev/null; then
    exit 0
  fi
fi
echo $$ > "$LOCK"

log "start pid=$$"

# Give the normal boot a short chance to register before forcing a cycle.
i=0
while [ $i -lt 20 ]; do
  net=$(getprop gsm.network.type)
  sim=$(getprop gsm.sim.state)
  if [ "$net" = "LTE" ] && [ "$sim" = "LOADED" ]; then
    break
  fi
  sleep 1
  i=$((i+1))
done
log "post-boot wait=${i}s sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type)"

# Always run one clean RIL/CFUN cycle at boot.  With the framework's original
# boot order the IMS PDN frequently lands on ccmni2/cid2, where the modem does
# not deliver 100022/100023 to IMCB and IMSM never sends 900008.  After a
# cycle_mobile the default data call takes ccmni1/cid2 and the modem delivers
# 100022/100023, so IMS REGISTER completes.
log "initial cycle"
/system/bin/sh /data/local/tmp/m3x_cycle_mobile.sh >> "$LOG" 2>&1
log "initial cycle rc=$? sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type)"

attempt=1
ok=0
while [ $attempt -le 3 ]; do
  if [ "$(getprop gsm.network.type)" = "LTE" ] && [ "$(getprop gsm.sim.state)" = "LOADED" ]; then
    /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
    rc=$?
    log "ims_boot rc=$rc"
    if [ "$rc" = "0" ]; then
      ok=1
      break
    fi
  fi
  log "ims_boot failed attempt=$attempt -> clean cycle"
  /system/bin/sh /data/local/tmp/m3x_cycle_mobile.sh >> "$LOG" 2>&1
  log "cycle rc=$? sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type)"
  attempt=$((attempt + 1))
  sleep 5
done

log "bringup done ok=$ok sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type) imspa=$(pidof imspa_cli_new) stack=$(pidof volte_stack) ua=$(pidof volte_ua) imcb=$(pidof volte_imcb)"

# Keeper: repair if LTE drops or the IMS helpers die.
bad=0
regbad=0
while true; do
  sleep 60
  net=$(getprop gsm.network.type)
  sim=$(getprop gsm.sim.state)
  if [ "$net" != "LTE" ] || [ "$sim" != "LOADED" ]; then
    bad=$((bad + 1))
    log "keeper bad=$bad sim=$sim net=$net"
    if [ "$bad" -ge 3 ]; then
      bad=0
      log "keeper LTE lost -> cycle"
      /system/bin/sh /data/local/tmp/m3x_cycle_mobile.sh >> "$LOG" 2>&1
      log "keeper cycle rc=$? sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type)"
      if [ "$(getprop gsm.network.type)" = "LTE" ]; then
        /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
        log "keeper ims rc=$?"
      fi
    fi
    continue
  fi
  bad=0
  if ! pidof imspa_cli_new >/dev/null 2>&1 || ! pidof volte_stack >/dev/null 2>&1 || ! pidof volte_ua >/dev/null 2>&1 || ! pidof volte_imcb >/dev/null 2>&1; then
    log "keeper ims missing -> restart ims"
    /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
    rc=$?
    log "keeper ims rc=$?"
    if [ "$rc" != "0" ]; then
      log "keeper ims failed -> cycle + retry"
      /system/bin/sh /data/local/tmp/m3x_cycle_mobile.sh >> "$LOG" 2>&1
      if [ "$(getprop gsm.network.type)" = "LTE" ]; then
        /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
        log "keeper retry ims rc=$?"
      fi
    fi
    regbad=0
    continue
  fi
  vpid=$(pidof volte_stack 2>/dev/null | awk '{print $1}')
  vlog="/data/local/tmp/vlog_stack_${vpid}.log"
  reglast=$(grep -a 'VoLTE REG: Reg\[0\] = ' "$vlog" 2>/dev/null | tail -1)
  if echo "$reglast" | grep -q 'Reg\[0\] = Registered'; then
    regbad=0
  else
    regbad=$((regbad + 1))
    log "keeper ims not registered regbad=$regbad state=$(echo "$reglast" | cut -c1-120)"
    if [ "$regbad" -ge 2 ]; then
      regbad=0
      log "keeper ims not registered -> restart ims"
      /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
      rc=$?
      log "keeper ims rc=$?"
      if [ "$rc" != "0" ]; then
        log "keeper ims failed -> cycle + retry"
        /system/bin/sh /data/local/tmp/m3x_cycle_mobile.sh >> "$LOG" 2>&1
        if [ "$(getprop gsm.network.type)" = "LTE" ]; then
          /system/bin/sh /data/local/tmp/m3x_ims_boot.sh >> "$LOG" 2>&1
          log "keeper retry ims rc=$?"
        fi
      fi
    fi
  fi
done
