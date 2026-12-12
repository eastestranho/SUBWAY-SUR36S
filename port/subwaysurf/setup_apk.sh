#!/bin/bash
# "Bring your own APK" installer, run on the console when the builder was not used.
# Nothing from the game ships with the port. Usage: setup_apk.sh <port folder>
# Reads gamedata/*.apk, extracts lib/armeabi-v7a/*.so to lib/, moves the APK to base.apk and writes
# android_package.json (what portmaster-unity's ua_host reads). Everything is logged to logs/setup.txt.
GAMEDIR="${1:-$(cd "$(dirname "$0")" && pwd)}"
cd "$GAMEDIR" || exit 1
mkdir -p logs
LOG="$GAMEDIR/logs/setup.txt"
exec > >(tee "$LOG") 2>&1
echo "setup_apk: $(date)  folder: $GAMEDIR"

APK=$(ls -1 gamedata/*.apk 2>/dev/null | head -1)
[ -z "$APK" ] && [ -f base.apk ] && APK=base.apk
if [ -z "$APK" ]; then
  echo "ERROR: no .apk in $GAMEDIR/gamedata/. Copy the Subway Surfers 1.78 APK (armeabi-v7a) there."
  exit 2
fi
echo "APK: $APK ($(stat -c %s "$APK") bytes)"

# extractor: the system's unzip, else PortMaster's 7zzs
EXTRACT=
if command -v unzip >/dev/null 2>&1; then
  EXTRACT=unzip
else
  for z in "$controlfolder/7zzs" /opt/system/Tools/PortMaster/7zzs /opt/tools/PortMaster/7zzs /roms/ports/PortMaster/7zzs; do
    [ -x "$z" ] && { EXTRACT="$z"; break; }
  done
fi
[ -n "$EXTRACT" ] || { echo "ERROR: neither unzip nor PortMaster's 7zzs found"; exit 3; }
echo "extractor: $EXTRACT"

TMP="$GAMEDIR/.setup_tmp"
rm -rf "$TMP"; mkdir -p "$TMP"
if [ "$EXTRACT" = unzip ]; then
  unzip -o -q "$APK" 'lib/armeabi-v7a/*' -d "$TMP" || { echo "ERROR: unzip failed"; exit 4; }
else
  "$EXTRACT" x -y -o"$TMP" "$APK" 'lib/armeabi-v7a/*' >/dev/null || { echo "ERROR: 7zzs failed"; exit 4; }
fi
if [ ! -f "$TMP/lib/armeabi-v7a/libunity.so" ] || [ ! -f "$TMP/lib/armeabi-v7a/libmono.so" ]; then
  echo "ERROR: the APK has no lib/armeabi-v7a/libunity.so + libmono.so (it must be the armeabi-v7a, Unity Mono APK)."
  rm -rf "$TMP"; exit 5
fi
mkdir -p lib
cp -f "$TMP"/lib/armeabi-v7a/*.so lib/
rm -rf "$TMP"
ls -l lib/

# the tested version is 1.78 (Unity 5.5.1f1); another one only gets a warning
WANT=3e5a7b7059fa148333d92bf55437145a96c11f61158d85c769e5e55c2936c417
if command -v sha256sum >/dev/null 2>&1; then
  GOT=$(sha256sum lib/libunity.so | cut -d' ' -f1)
  if [ "$GOT" = "$WANT" ]; then echo "libunity.so: Unity 5.5.1f1 from Subway Surfers 1.78 (ok)"
  else echo "NOTE: libunity.so is not the tested 1.78 one ($GOT). Other 32-bit Unity Mono versions may run, WITH NO GUARANTEED COMPATIBILITY."; fi
fi

# the APK stays as base.apk (Unity reads its data from inside it, as on a phone)
if [ "$APK" != base.apk ]; then
  mv -f "$APK" base.apk 2>/dev/null || cp -f "$APK" base.apk || { echo "ERROR: could not copy the APK"; exit 6; }
fi

cat > android_package.json <<'JSON'
{
  "package": "com.kiloo.subwaysurf",
  "version_code": 132,
  "version_name": "1.78.0",
  "min_sdk": 14,
  "target_sdk": 22,
  "meta_data": {"unityplayer.ForwardNativeEventsToDalvik": "true"},
  "apk": "base.apk",
  "source": "apk",
  "abi": "armeabi-v7a",
  "backend": "mono",
  "unity_version": "5.5.1f1"
}
JSON
bash "$GAMEDIR/splash.sh" "$GAMEDIR"
touch .ready
echo "setup ok: lib/, base.apk and android_package.json are ready"
exit 0
