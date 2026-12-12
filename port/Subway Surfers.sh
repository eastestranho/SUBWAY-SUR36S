#!/bin/bash
# PORTMASTER: subwaysurf.zip, Subway Surfers.sh
# SUBWAY SUR36S: Subway Surfers 1.78 (Android, Unity 5.5.1 Mono, armeabi-v7a) running natively on the
# R36S (and compatible handhelds on dArkOS or its variants, or Arch R in beta) through ua_host from
# portmaster-unity (MIT). Bring your own APK: nothing from the game ships here.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi
source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/subwaysurf"
cd "$GAMEDIR" || exit 1
mkdir -p logs
mv -f logs/log.txt logs/log.previous.txt 2>/dev/null
> logs/log.txt && exec > >(tee "$GAMEDIR/logs/log.txt") 2>&1
SS_PLATFORM=$(cat "$GAMEDIR/platform.txt" 2>/dev/null || echo darkos)
echo "Subway Surfers: $CFW_NAME on $DEVICE_NAME ($DEVICE_ARCH), ${DISPLAY_WIDTH}x${DISPLAY_HEIGHT}, build for: $SS_PLATFORM, $(date)"

# The game's player is 32-bit ARM (armhf) only, so the system needs a 32-bit userland.
SS_LOADER=""
if [ ! -e /lib/ld-linux-armhf.so.3 ]; then
  for l in /usr/lib32/ld-linux-armhf.so.3 /lib32/ld-linux-armhf.so.3 /usr/lib/arm-linux-gnueabihf/ld-linux-armhf.so.3; do
    [ -e "$l" ] && { SS_LOADER="$l"; break; }
  done
  if [ -z "$SS_LOADER" ]; then
    pm_message "This system has no 32-bit (armhf) userland. Subway Surfers 1.78 only has a 32-bit player."
    sleep 8; pm_finish; exit 1
  fi
  echo "armhf loader: $SS_LOADER"
fi

if [ ! -f "$GAMEDIR/.ready" ]; then
  pm_message "First run: installing from your APK..."
  export controlfolder
  bash "$GAMEDIR/setup_apk.sh" "$GAMEDIR"
  if [ ! -f "$GAMEDIR/.ready" ]; then
    pm_message "Put the Subway Surfers 1.78 APK in ports/subwaysurf/gamedata and start again (log: ports/subwaysurf/logs/setup.txt)."
    sleep 8; pm_finish; exit 1
  fi
fi

export SS_PLATFORM
source "$GAMEDIR/env.sh"
bash "$GAMEDIR/splash.sh" "$GAMEDIR"
echo "GPU library: ${SS_MALI:-system default}"
export SDL_GAMECONTROLLERCONFIG="${SDL_GAMECONTROLLERCONFIG:-$sdl_controllerconfig}"
chmod +x "$GAMEDIR/ua_host"

[ -n "$GPTOKEYB2" ] && $GPTOKEYB2 "ua_host" -c "$GAMEDIR/subwaysurf.ini" &
pm_platform_helper "$GAMEDIR/ua_host"
if [ -n "$SS_LOADER" ]; then
  "$SS_LOADER" ./ua_host "$GAMEDIR"
else
  ./ua_host "$GAMEDIR"
fi
echo "game exited ($?)"
pm_finish
