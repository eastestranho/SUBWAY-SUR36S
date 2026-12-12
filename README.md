# SUBWAY SUR36S (v1.0)

Subway Surfers 1.78 running natively on the **R36S** through PortMaster, with full console controls:
no touch screen and no mouse needed.

Made for the R36S, it also runs on compatible devices (R36S clones and similar handhelds) with
**dArkOS or one of its variants**, or with **Arch R**.

> Unofficial fan port, made by a fan who wanted to play this game on a handheld. Not affiliated with,
> endorsed by or connected to SYBO or Kiloo. This project does not support piracy: **no game files are
> included**, you use your own APK. The companies involved have every right to ask for this project to be
> taken down, and it will gladly be removed if needed.

## Supported systems

| System | Status |
| --- | --- |
| dArkOS and its variants (dArkOSRE, ...) | Works (tested on an R36S, 640x480) |
| Arch R and Arch-based systems | Works (tested by a kind contributor, including on a higher-resolution screen) |

## What you need

- Your own **Subway Surfers** APK. **Tested on and recommended: 1.78.0** (`com.kiloo.subwaysurf`, version code 132, `armeabi-v7a`).
  Other older or newer versions can also be built, as long as they are **32-bit (`armeabi-v7a`) Unity Mono**
  builds, but **with no guaranteed compatibility**: the game may not start, and some controls, button icons or
  menu fixes may not work, since they were made for 1.78. 64-bit-only and IL2CPP versions will not work.
- PortMaster installed on the handheld.

## How to build the port

1. Put your APK in the `apk` folder.
2. Run the builder:
   - Windows: double-click `build.cmd`.
   - Linux/macOS: `bash build.sh` (needs `unzip` or `python3`).
3. Choose **1** for dArkOS or **2** for Arch R.
4. When it finishes, a `result` folder appears with `Subway Surfers.sh` and the `subwaysurf` folder.
   Copy both to the `ports` folder of your SD card (for example `EASYROMS/ports` or `roms/ports`).
5. On the handheld, start **Subway Surfers** from Ports. The first start takes longer.

The controls are in `port/subwaysurf/README.txt` (also copied into the result).

## Folders

| Folder | What is in it |
| --- | --- |
| `apk/` | where your APK goes (never commit it) |
| `port/` | the port template: launcher, scripts, `ua_host`, licenses |
| `builder/` | the Windows builder script (`build.cmd` runs it) |
| `source/` | the source of this port's changes and how to compile `ua_host` (see `source/BUILDING.md`) |
| `result/` | made by the builder: what goes on the SD card (never commit it) |

## Credits

- Port by **eastestranho**.
- [portmaster-unity](https://github.com/ruslan-k/portmaster-unity) (MIT): the Unity Android player host
  this port is built on. Third-party licenses are in `port/subwaysurf/licenses/`.
- Subway Surfers is a trademark of its owners (SYBO, Kiloo). No game assets are distributed here.
