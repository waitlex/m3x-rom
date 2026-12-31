#!/system/bin/sh
# M3X mobile bring-up after boot.
# Re-runs the proven modem/RIL ordering when init's boot ordering left rild
# stuck probing AT+CPIN? and the framework stuck at SIM/Unknown.  Stops after
# LTE is up; IMS PDN/VoLTE bring-up is handled by m3x_ims_boot.sh.
#
# 2026-12-31: keep init's `ril-proxy` service (user radio) alive.  The old
# manual rilproxy_launch + later `ctl.stop ril-proxy` left only a rilproxy
# instance whose HIDL registrations (IOemHook/slot1, vendor IRadio) were lost,
# so com.android.phone blocked forever in getOemHookProxy(), never sent
# RADIO_POWER(on) after the framework's initial RADIO_POWER(off), and left
# rild radioState=0 / network Unknown.  init's service starts via
# `on property:init.svc.rild=running start ril-proxy` and registers all
# HIDL services cleanly.
setprop ctl.stop mal-daemon
setprop ctl.stop ril-proxy
kill -9 $(pidof mtkmal) 2>/dev/null
sleep 1
setprop ril.muxreport 0
setprop ctl.stop volte_imcb; setprop ctl.stop volte_ua; setprop ctl.stop volte_stack
sleep 1
kill -9 $(pidof rild) $(pidof rilproxy) $(pidof mtkmal) $(pidof viarild) $(pidof volta_imcb) $(pidof volte_imcb) $(pidof volte_ua) $(pidof volte_stack) $(pidof imspa_cli) $(pidof imspa_cli_new) 2>/dev/null
sleep 2
setprop ctl.start rild
i=0
while [ "$(getprop init.svc.rild)" != "running" ] && [ $i -lt 10 ]; do
  sleep 1
  i=$((i+1))
done
sleep 2
if [ "$(getprop init.svc.ril-proxy)" != "running" ]; then
  setprop ctl.start ril-proxy
  sleep 2
fi
# Wait for mtk-ril's own AT bring-up (AT+CPIN?/AT+CIMI/...) to leave the
# channel before any injected CFUN command; racing it wedges AT ch0
# ("AT+CPIN? -> -5", MON ch0 STUCK) and ends in ABORT_NO_LTE.
sleep 10
# Recover a wedged modem SIM state (AT+ESIMS: 0,11 plug-out) with a CFUN
# power cycle before the rest of the bring-up; without this every cycle ends
# in ABORT_NO_LTE / SIM=ABSENT after a reboot.
if [ "$(getprop gsm.sim.state)" != "LOADED" ]; then
  echo "AT+CFUN=0" > /data/local/tmp/m3x_at
  sleep 4
  echo "AT+CFUN=1" > /data/local/tmp/m3x_at
  sleep 8
fi
sleep 2
echo "AT+CGREG=3" > /data/local/tmp/m3x_at
sleep 2
setprop ril.mal.socket m3x-mal
setprop ctl.start mal-daemon
sleep 6
setprop ctl.start viarild
sleep 5
svc data enable
settings put global mobile_data 1
sleep 2
echo "AT+CFUN=1" > /data/local/tmp/m3x_at
sleep 22
echo "AT+CGREG=3" > /data/local/tmp/m3x_at
sleep 3
# Force com.android.phone to re-read ServiceState (phone caches old Unknown state).
kill -9 $(pidof com.android.phone) 2>/dev/null
sleep 5
net=$(getprop gsm.network.type)
i=0
while [ "$net" != "LTE" ] && [ $i -lt 12 ]; do
  if [ $i -eq 4 ] && [ "$(getprop gsm.sim.state)" = "LOADED" ]; then
    echo "AT+CGREG=3" > /data/local/tmp/m3x_at
  fi
  sleep 3
  net=$(getprop gsm.network.type)
  i=$((i+1))
done
echo "$(date '+%m-%d %H:%M:%S') NET=$net SIM=$(getprop gsm.sim.state) OP=$(getprop gsm.operator.numeric) IMSHOOK=$(lshal 2>/dev/null | grep -c IOemHook) DATA=$(dumpsys telephony.registry 2>/dev/null | grep -ao 'mDataConnectionState=[0-9]*' | head -1)"
if [ "$net" != "LTE" ]; then
  echo "$(date '+%m-%d %H:%M:%S') ABORT_NO_LTE"
  exit 1
fi
exit 0
