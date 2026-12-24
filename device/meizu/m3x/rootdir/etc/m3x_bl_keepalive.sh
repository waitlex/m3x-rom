#!/system/bin/sh
# M3X temporary display-brightness bridge.
# The LineageOS 17.1 build currently on the phone has no
# android.hardware.light@2.0 service, so framework brightness writes are
# dropped (frameworks/base lights JNI: ILight::getService() == nullptr ->
# return).  Mirror the screen brightness into the kernel LED node once a
# second while the screen is ON (0 when it is not ON) until the ROM ships the
# light HAL.  Prefer the user's own setting, so the framework's "dim" step
# (mBrightness drops to ~10 before screen off) does not darken the panel.
LED=/sys/class/leds/lcd-backlight/brightness
LOCK=/data/local/tmp/m3x_bl_keepalive.pid

if [ -f "$LOCK" ]; then
  old=$(cat "$LOCK" 2>/dev/null)
  if [ -n "$old" ] && [ -d "/proc/$old" ]; then
    exit 0
  fi
fi
echo $$ > "$LOCK" 2>/dev/null

while true; do
  out=$(dumpsys display 2>/dev/null)
  state=$(echo "$out" | grep -m1 -oE 'mScreenState=[A-Z_]+' | cut -d= -f2)
  br=$(echo "$out" | grep -m1 -oE 'mBrightness=[0-9]+' | cut -d= -f2)
  set=$(settings get system screen_brightness 2>/dev/null)
  case "$set" in ''|*[!0-9]*) set="" ;; esac
  if [ "$state" = "ON" ]; then
    if [ -n "$set" ] && [ "$set" -gt 0 ]; then v=$set
    elif [ -n "$br" ]; then v=$br
    else v=255; fi
  else
    v=0
  fi
  cur=$(cat $LED 2>/dev/null)
  if [ "$cur" != "$v" ]; then echo "$v" > $LED 2>/dev/null; fi
  sleep 1
done
