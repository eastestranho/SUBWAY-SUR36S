SUBWAY SUR36S - Subway Surfers 1.78 on the R36S (PortMaster)
=============================================================

Made for the R36S; also runs on compatible handhelds with dArkOS (or a variant) or Arch R.

What it is: the Unity Android player inside your own APK (libunity.so 5.5.1f1, Mono, armeabi-v7a)
running natively on the handheld's 32-bit (armhf) Linux userland, through "ua_host" from the
portmaster-unity project (MIT license, https://github.com/ruslan-k/portmaster-unity).
No game files ship with this port: you bring your own APK.
Tested on and recommended for version 1.78.0. Other older/newer 32-bit (armeabi-v7a) Unity Mono versions
may also build and run, WITH NO GUARANTEED COMPATIBILITY (some controls or menu fixes may not work).

CONTROLS
  Front screen: A starts a run. Y = Me (characters), X = Shop, SELECT = settings.
                START opens the game's "Quit?" popup (A = Yes, B = No).
  Running: left/right change lanes, up jumps, down rolls, A = double tap (hoverboard).
           Works on the d-pad and the left stick.
  Run boosts (bottom right, at the start of a run): Y = score booster (blue), B = headstart (yellow).
  START pauses. Paused: A or START resumes, B = Home, SELECT = settings.
  "Press (A) to continue" screens (high score, boxes): A continues.
  Game over: A = Play, B = Home, Y = Boosts (upgrades).
  Save me: X uses keys to revive, B declines.
  Boosts and Shop: up/down choose, A opens the item and A again buys, X = view prizes, B closes.
  Menus (settings, countries, awards, boards...): arrows/stick move the outline, A presses, B goes back.
  Me and Boards: left/right change the character or board, A buys/selects, L2/R2 change the outfit,
                 down goes to the tabs at the bottom.
  Swipes only work in the run.
  L3 or R3 (click either stick): show/hide a cursor at any time (with the cursor on, A and B are the mouse).
  Quit: START on the front screen, or PortMaster's shortcut (Select+Start).
  Facebook: the login rewards are already given; the login buttons and popups are hidden.
  The coin store (real money) and "Earn coins" offers are hidden.

FPS: locked at 45. Battery saver (30 fps): in the game's Settings, "Battery Saver" (above Privacy Policy),
  kept until you turn it off. The old way still works: ports/subwaysurf/port.env with
  export SS_SAVER=1

OPTIONS (port.env, optional)
  export UA_POINTER=1        # a mouse instead of touch
  export SS_SPLASH=0         # keep Unity's original splash (before the first run)
  export SS_MALI_OVERRIDE=/path/to/libmali.so   # pick the 32-bit GPU driver by hand
To reinstall from an APK: delete ports/subwaysurf/.ready and put the APK in gamedata/.

PLATFORM
  platform.txt says which system this folder was built for: darkos, or archr.
  Arch R: needs the system's 32-bit (armhf) libraries; the launcher finds the 32-bit loader in
  /usr/lib32 when /lib has none. Tested by a kind contributor, including on a higher-resolution screen: send logs/log.txt if it fails.

FILES
  ua_host          loader + fake Android/JNI (portmaster-unity, armhf, glibc 2.36), with this port's
                   controls and menu fixes (source/subway.c in the project folder)
  setup_apk.sh     the "bring your own APK" installer, for when the builder was not used
  env.sh           environment: GPU driver, ua_host options
  splash.sh        the opening screen (logo + "port by: eastestranho")
  tools/           sdltest and egltest (diagnostics), splashgen (makes/replaces the splash)
  licenses/        licenses of portmaster-unity, libhybris, libvpx, libvorbis, libogg, libopus
  logs/            log.txt from the last run

OPENING SCREEN
On the first run the port replaces Unity's splash (the small portrait picture) with a 640x480 one: the
Subway Surfers logo, large, cut from YOUR APK's splash on the console (tools/splashgen), with
"port by: eastestranho" below. The original is kept in splash/splash_original.png.
  undo:  bash subwaysurf/splash.sh /roms/ports/subwaysurf restore

DISCLAIMER
Unofficial fan port, made by a fan who wanted to play this game on a handheld. Not affiliated with,
endorsed by or connected to SYBO or Kiloo. This project does not support piracy: use your own copy of
the game. The companies involved have every right to ask for it to be taken down, and it will gladly
be removed if needed.
