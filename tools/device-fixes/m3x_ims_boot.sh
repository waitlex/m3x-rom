#!/system/bin/sh
# M3X boot-time IMS/VoLTE bring-up.
# Requests the IMS PDN via framework connectivity (imsnet.dex), then starts the
# stock Flyme VoLTE stack (imspa_cli_new + volte_stack/ua/imcb) with the live
# ccmni interface/netId and waits for IMS REGISTER to reach Registered.
LOG=/data/local/tmp/m3x_ims_boot.log
log() { echo "$(date '+%m-%d %H:%M:%S') $*" >> "$LOG"; }

PC1=240e:f8:f805::28
PC2=240e:f8:f805::43

svc data enable 2>/dev/null
settings put global mobile_data 1 2>/dev/null

attempt=1
while [ $attempt -le 4 ]; do
  log "ims attempt=$attempt sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type)"
  # Stop any stale IMS stack / previous imsnet request.
  for p in $(pidof imspa_cli) $(pidof imspa_cli_new) $(pidof volte_stack) $(pidof volte_ua) $(pidof volte_imcb); do
    kill -9 "$p" 2>/dev/null
  done
  ps -A -o PID,ARGS 2>/dev/null | grep "com.m3x.imsnet.ImsNetRequest" | grep -v grep | awk '{print $1}' | while read p; do kill -9 "$p" 2>/dev/null; done
  setprop ctl.stop volte_stack 2>/dev/null
  setprop ctl.stop volte_ua 2>/dev/null
  setprop ctl.stop volte_imcb 2>/dev/null
  sleep 1

  : > /data/local/tmp/imsnet_now.out
  SHIM_START=0
  [ -f /data/local/tmp/shimlog.txt ] && SHIM_START=$(wc -l < /data/local/tmp/shimlog.txt 2>/dev/null)
  setsid env CLASSPATH=/data/local/tmp/imsnet.dex app_process /system/bin com.m3x.imsnet.ImsNetRequest > /data/local/tmp/imsnet_now.out 2>&1 </dev/null &
  i=0
  while [ $i -lt 25 ]; do
    grep -q "onAvailable" /data/local/tmp/imsnet_now.out 2>/dev/null && grep -q "InterfaceName:" /data/local/tmp/imsnet_now.out 2>/dev/null && break
    sleep 1
    i=$((i+1))
  done
  NETID=$(awk '/onAvailable/{print $3; exit}' /data/local/tmp/imsnet_now.out 2>/dev/null)
  IFACE=$(grep -o 'InterfaceName: [^ ,}]*' /data/local/tmp/imsnet_now.out 2>/dev/null | head -1 | awk '{print $2}')
  # The IMS APN CID is chosen by the modem/telephony stack at runtime (CID 1 or
  # 2 depending on how many PDP contexts existed before the request).  Read the
  # actual AT+CGDCONT=<cid>,"IPV4V6","ims" issued for this request.
  CID=""
  j=0
  while [ $j -lt 8 ]; do
    CID=$(tail -n +$((SHIM_START + 1)) /data/local/tmp/shimlog.txt 2>/dev/null | grep -a 'AT+CGDCONT=' | grep -a '"ims"' | tail -1 | grep -ao 'AT+CGDCONT=[0-9]*' | tail -1 | cut -d= -f2)
    [ -n "$CID" ] && break
    sleep 1
    j=$((j+1))
  done
  log "imsnet wait=${i}s netid=$NETID iface=$IFACE cid=$CID"
  if [ -z "$NETID" ] || [ -z "$IFACE" ] || [ -z "$CID" ]; then
    log "imsnet request failed output=$(tr '\n' ' ' < /data/local/tmp/imsnet_now.out 2>/dev/null | cut -c1-300)"
    attempt=$((attempt + 1))
    sleep 5
    continue
  fi

  # Wait for the IMS PDN to receive a global IPv6 address.
  LOC6=""
  i=0
  while [ $i -lt 15 ]; do
    LOC6=$(ip -6 addr show dev "$IFACE" scope global 2>/dev/null | awk '/inet6/{print $2}' | cut -d/ -f1 | head -1)
    [ -n "$LOC6" ] && break
    sleep 1
    i=$((i+1))
  done
  log "pdn wait=${i}s iface=$IFACE local6=$LOC6"
  if [ -z "$LOC6" ]; then
    log "no global IPv6 on $IFACE"
    attempt=$((attempt + 1))
    sleep 5
    continue
  fi

  sh /data/local/tmp/rebuild_ims_v35.sh "$PC1" "$PC2" "$IFACE" "$NETID" "$CID" "$IFACE" >> "$LOG" 2>&1

  # IMSM only sends PDN_ACT_IND (900008) when the IMS PDN request was accepted.
  # When imsnet picked the stale ccmni1/cid1 bearer, IMSM never sends 900008 and
  # the stack stays in Disconnect cause=7 forever; skip the 30s wait in that
  # case so the next attempt can get the fresh ccmni0/cid2 PDN quickly.
  if ! grep -q "rx id=900008" /data/local/tmp/imspa_probe.out 2>/dev/null; then
    log "IMSPA_NO_PDN_IND attempt=$attempt iface=$IFACE cid=$CID netid=$NETID"
    attempt=$((attempt + 1))
    sleep 3
    continue
  fi

  VPID=$(pidof volte_stack 2>/dev/null | awk '{print $1}')
  VLOG="/data/local/tmp/vlog_stack_${VPID}.log"
  ok=0
  i=0
  while [ $i -lt 30 ]; do
    if [ -n "$VPID" ] && grep -q "Reg\[0\] = Registered" "$VLOG" 2>/dev/null; then
      ok=1
      break
    fi
    sleep 1
    i=$((i+1))
  done
  if [ "$ok" = "1" ]; then
    sleep 4
    log "IMS_OK vpid=$VPID reg=$(grep -a 'Reg\[0\] = Registered' "$VLOG" 2>/dev/null | tail -1 | cut -c1-160)"
    log "SMS=$(logcat -d -v time 2>/dev/null | grep -a 'SMS\[0\] = Registered' | tail -1 | cut -c1-160)"
    log "pids imspa=$(pidof imspa_cli_new) stack=$(pidof volte_stack) ua=$(pidof volte_ua) imcb=$(pidof volte_imcb)"
    exit 0
  fi
  log "IMS_REG_TIMEOUT attempt=$attempt vpid=$VPID vlog_exists=$([ -f "$VLOG" ] && echo yes || echo no)"
  attempt=$((attempt + 1))
done
log "IMS_BOOT_FAILED"
exit 1
