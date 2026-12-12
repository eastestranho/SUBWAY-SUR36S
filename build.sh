#!/bin/bash
# SUBWAY SUR36S builder (Linux/macOS). Takes your APK from apk/ and makes result/ (the port folder and
# PortMaster's launcher), for dArkOS (and its variants) or Arch R (beta).
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
WANT=3e5a7b7059fa148333d92bf55437145a96c11f61158d85c769e5e55c2936c417
echo
echo "  SUBWAY SUR36S - Subway Surfers 1.78 for R36S handhelds (PortMaster)"
echo "  ===================================================================="
echo
APK=$(ls -1 "$ROOT"/apk/*.apk 2>/dev/null | head -1)
[ -n "$APK" ] || { echo "  ERROR: no .apk in the apk folder. Put your Subway Surfers APK there (1.78.0 recommended)."; exit 1; }
echo "  APK: $(basename "$APK")"
echo
echo "  Build for:"
echo "    1) dArkOS (and its variants: dArkOSRE, ...)"
echo "    2) Arch R (and Arch-based systems)  [BETA: not tested on a console yet]"
echo
CHOICE="${SS_BUILD_FOR:-}"
while [ "$CHOICE" != 1 ] && [ "$CHOICE" != 2 ]; do read -r -p "  Choose 1 or 2: " CHOICE; done
[ "$CHOICE" = 1 ] && PLATFORM=darkos || PLATFORM=archr

RESULT="$ROOT/result"; GAME="$RESULT/subwaysurf"
rm -rf "$RESULT"; mkdir -p "$RESULT"
cp -r "$ROOT/port/subwaysurf" "$GAME"
cp "$ROOT/port/Subway Surfers.sh" "$RESULT/"

echo
echo "  Extracting the game libraries from your APK..."
TMP=$(mktemp -d)
if command -v unzip >/dev/null 2>&1; then
  unzip -o -q "$APK" 'lib/armeabi-v7a/*' -d "$TMP" || true
elif command -v python3 >/dev/null 2>&1; then
  python3 -I -c 'import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
[z.extract(n, sys.argv[2]) for n in z.namelist() if n.startswith("lib/armeabi-v7a/") and n.endswith(".so")]' "$APK" "$TMP"
else
  echo "  ERROR: needs unzip or python3"; rm -rf "$TMP" "$RESULT"; exit 1
fi
if [ ! -f "$TMP/lib/armeabi-v7a/libunity.so" ] || [ ! -f "$TMP/lib/armeabi-v7a/libmono.so" ]; then
  echo "  ERROR: this APK has no lib/armeabi-v7a/libunity.so + libmono.so (it must be the armeabi-v7a, Unity Mono APK)."
  rm -rf "$TMP" "$RESULT"; exit 1
fi
mkdir -p "$GAME/lib"
cp -f "$TMP"/lib/armeabi-v7a/*.so "$GAME/lib/"
rm -rf "$TMP"
GOT=$( (sha256sum "$GAME/lib/libunity.so" 2>/dev/null || shasum -a 256 "$GAME/lib/libunity.so") | cut -d' ' -f1)
if [ "$GOT" = "$WANT" ]; then echo "  libunity.so: Unity 5.5.1f1 from Subway Surfers 1.78 (ok)"
else echo "  NOTE: this is not the 1.78 APK this port was tested on. Other 32-bit (armeabi-v7a) Unity Mono versions may build and run, WITH NO GUARANTEED COMPATIBILITY: some controls or menu fixes may not work."; fi

echo "  Copying the APK..."
cp -f "$APK" "$GAME/base.apk"
cat > "$GAME/android_package.json" <<'JSON'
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
echo "$PLATFORM" > "$GAME/platform.txt"
touch "$GAME/.ready"
chmod +x "$RESULT/Subway Surfers.sh" "$GAME/ua_host" "$GAME"/*.sh "$GAME"/tools/* 2>/dev/null || true
echo
[ "$PLATFORM" = darkos ] && NAME=dArkOS || NAME="Arch R (BETA)"
echo "  Done: result/ is ready for $NAME."
echo "  Copy everything inside result/ (\"Subway Surfers.sh\" and the subwaysurf folder) to the ports"
echo "  folder of your SD card (for example EASYROMS/ports or roms/ports), then start it from Ports."
