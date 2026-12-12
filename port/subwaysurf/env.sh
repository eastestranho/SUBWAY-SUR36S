# Environment for the launcher (sourced, not run). Expects GAMEDIR and SS_PLATFORM (darkos or archr).

# --- 32-bit library folders, wherever this system keeps them
SS_ARMHF_LIBDIR=""
for d in /usr/lib/arm-linux-gnueabihf /usr/lib32 /lib32 /lib/arm-linux-gnueabihf; do
  [ -d "$d" ] && SS_ARMHF_LIBDIR="$SS_ARMHF_LIBDIR:$d"
done
SS_ARMHF_LIBDIR="${SS_ARMHF_LIBDIR#:}"

# --- GPU. dArkOS: the 32-bit libEGL.so.1 is the generic one (glvnd), not the Mali driver, so a folder
# in /tmp (tmpfs takes symlinks; the card may be exFAT) gets libEGL/libGLESv2 links to the 32-bit Mali
# blob and goes first in LD_LIBRARY_PATH.
# Arch R (beta): ROCKNIX-based systems use the system's own GL driver (Mesa), so nothing is redirected
# unless a Mali blob is named with SS_MALI_OVERRIDE in port.env.
SS_MALI=""
if [ "$SS_PLATFORM" != archr ]; then
  for d in /usr/lib/arm-linux-gnueabihf /usr/lib32 /lib32; do
    for f in "$d"/libmali-bifrost-g31*.so "$d"/libmali*.so* "$d"/libMali.so; do
      [ -f "$f" ] && { SS_MALI=$(readlink -f "$f"); break 2; }
    done
  done
fi
[ -n "$SS_MALI_OVERRIDE" ] && SS_MALI="$SS_MALI_OVERRIDE"

SS_EGLDIR=/tmp/subwaysurf_egl
rm -rf "$SS_EGLDIR"; mkdir -p "$SS_EGLDIR"
if [ -n "$SS_MALI" ]; then
  for n in libEGL.so.1 libEGL.so libGLESv2.so.2 libGLESv2.so libGLESv1_CM.so.1; do
    ln -sf "$SS_MALI" "$SS_EGLDIR/$n"
  done
  export ANDROID_SHIM_LIBEGL="$SS_EGLDIR/libEGL.so.1"
  export SDL_VIDEO_EGL_DRIVER="$SS_EGLDIR/libEGL.so.1"
  export SDL_VIDEO_GL_DRIVER="$SS_EGLDIR/libGLESv2.so.2"
fi
export LD_LIBRARY_PATH="$SS_EGLDIR:$SS_ARMHF_LIBDIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# --- ua_host (portmaster-unity). Its docs: runtime.md, input.md, apk.md
export UA_FPS=${UA_FPS:-10}            # an FPS line in the log every 10 s
export UA_POINTER=${UA_POINTER:-touch} # the game is touch: the stick/d-pad move a finger, A taps
export UA_POINTER_BUTTONS=${UA_POINTER_BUTTONS:-a:left}
# Console controls: ua_host reads the game's state (subway.c) and maps the pad per screen; in the run
# the d-pad/stick swipe (sides, up jumps, down rolls). L3/R3 show or hide the cursor.
export UA_SWIPE=${UA_SWIPE:-1}
export UA_SUBWAY=${UA_SUBWAY:-1}
export UA_POINTER_TOGGLE=${UA_POINTER_TOGGLE:-l3,r3}
# FPS: locked at 45. Battery saver (30 fps): SS_SAVER=1 in port.env
export UA_FRAME_RATE=${UA_FRAME_RATE:-45}
export UA_GC_HEAP=${UA_GC_HEAP:-33554432}   # a smaller first GC heap (the R36S has 1 GB)
# Unity 5.5 is older than the versions portmaster-unity is tested on (5.6+): no version hooks.
export UA_UNITY_HOOKS=${UA_UNITY_HOOKS:-0}
[ -f "$GAMEDIR/port.env" ] && . "$GAMEDIR/port.env"
[ "${SS_SAVER:-0}" = 1 ] && export UA_FRAME_RATE=30
