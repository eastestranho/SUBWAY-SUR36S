# Building ua_host

`port/subwaysurf/ua_host` is portmaster-unity's runtime host, compiled for 32-bit ARM (armhf,
Cortex-A7, glibc 2.36), plus this port's changes. The game's libraries are 32-bit ARM
(`armeabi-v7a`), so the host must be 32-bit too, on every system.

## Files

| File | What it is |
| --- | --- |
| `portmaster-unity.patch` | every change to portmaster-unity (commit `cc4422c26a56d05942e3b478050c52f067616608`): `git apply` it |
| `subway.c` | the port's own code: game-state aware controls, on-screen button icons, menu navigation, menu fixes (also inside the patch) |
| `up_kiloo.c` | fake Java side for the game's Kiloo plugins (also inside the patch) |
| `splashgen.c` | the tool that makes the opening screen from the APK's own splash |
| `build_ua_zig.sh` | builds `ua_host` with `zig cc` on Windows, no Docker |
| `tools_cil.js` | a small .NET IL reader (Node.js) used to study the game's managed code |

## How it works

`ua_host` loads the Android libraries from the APK (`libunity.so`, `libmono.so`, ...) with a bionic
loader (libhybris), answers their Java/JNI calls with a fake JNI, and draws with SDL2 + GLES (KMSDRM).
`subway.c` runs inside it: through Mono's embedding API it reads which screen the game shows, then maps
the pad per screen (taps on the game's own buttons, or calls to the game's own methods) and draws the
button icons over the picture.

## Compiling

1. Clone portmaster-unity at the commit above and apply the patch:
   `git apply portmaster-unity.patch`
2. Either:
   - **Docker (the upstream way):** follow portmaster-unity's own build docs for armhf.
   - **zig, no Docker (what this port used):** get zig 0.17 for your PC and an armhf sysroot made
     from Debian bookworm armhf packages (SDL2, libdrm, GLES/EGL headers and libs), put them where
     `build_ua_zig.sh` expects them (`zig-*`, `inc/`, `lib/` beside it), then run
     `bash build_ua_zig.sh <portmaster-unity>/runtime`.
     The result is `runtime/host/out/ua_host`.
3. Copy it to `port/subwaysurf/ua_host`.

Tip: if the build fails with `config.h not found`, zig's install was damaged (for example by a temp
folder cleanup): extract zig again.
