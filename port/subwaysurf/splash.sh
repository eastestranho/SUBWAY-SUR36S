#!/bin/bash
# The port's opening screen: replaces Unity's splash (assets/bin/Data/splash.png inside your base.apk)
# with a 640x480 one made from it on the console: the Subway Surfers logo, large, plus "port by: eastestranho".
# Only that image changes, in place (same file size). The original is kept in splash/splash_original.png.
#   turn off:  export SS_SPLASH=0 in port.env
#   undo:      bash splash.sh <folder> restore
GAMEDIR="${1:-$(cd "$(dirname "$0")" && pwd)}"
cd "$GAMEDIR" || exit 0
[ -f base.apk ] || exit 0
[ -f port.env ] && . ./port.env
chmod +x tools/splashgen 2>/dev/null
mkdir -p logs splash
if [ "$2" = restore ]; then
  tools/splashgen restore base.apk splash/splash_original.png
  exit $?
fi
[ "${SS_SPLASH:-1}" = 0 ] && { echo "splash: off (SS_SPLASH=0)"; exit 0; }
# a new credit.png (another port version): put the original back before replacing it again
SUM=$(md5sum splash/credit.png 2>/dev/null | cut -d" " -f1)
if [ -n "$SUM" ] && [ "$SUM" != "$(cat splash/.credit.md5 2>/dev/null)" ] && [ -f splash/splash_original.png ]; then
  tools/splashgen restore base.apk splash/splash_original.png
fi
if tools/splashgen patch base.apk splash/credit.png splash/splash_original.png logs/splash_new.png; then
  [ -n "$SUM" ] && echo "$SUM" > splash/.credit.md5
  sync
else
  echo "splash: could not replace it (the game opens with the original splash)"
fi
exit 0
