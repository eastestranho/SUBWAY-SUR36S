#!/bin/bash
# Builds portmaster-unity's runtime (ua_host, armhf) with zig cc instead of Docker.
set -e
TC="$(cd "$(dirname "$0")" && pwd)"
ZIG="$TC/zig-x86_64-windows-0.17.1/zig.exe"
R="$(cd "${1:?runtime dir}" && pwd)"
GLIBC=${GLIBC:-2.36}
TGT="-target arm-linux-gnueabihf.$GLIBC -mcpu=cortex_a7"
CC="$ZIG cc $TGT"; CXX="$ZIG c++ $TGT"; AR="$ZIG ar"
INC="-isystem $TC/inc"; LIB="-L$TC/lib"
W="-fvisibility=hidden -Wno-error -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=incompatible-function-pointer-types -Wno-unused-command-line-argument -Wno-gnu-variable-sized-type-not-at-end -Wno-unknown-warning-option"
log(){ echo "== $*"; }

if [ -z "$LINKONLY" ]; then
log loader
cd "$R/loader"; O=out; mkdir -p $O
CF="-O2 -g -fPIC -mfpu=vfpv3-d16 -mfloat-abi=hard $W"
for f in so_loader.c relayout.c softfp.c fastclock.c bionic_setjmp.S; do $CC $CF -c $f -o $O/$(basename $f .${f##*.}).o; done
H=../thirdparty/libhybris/hybris
HF="$CF -D_GNU_SOURCE -D_LARGEFILE64_SOURCE -w -Ihybris -I$H/include -I$H/common"
$CC $HF -c hybris_compat.c -o $O/hybris_compat.o
for f in sysconf hooks_shm logging strlcpy strlcat legacy_properties/properties legacy_properties/cache legacy_properties/runtime_cache; do
  $CC $HF -c $H/common/$f.c -o $O/hybris_$(basename $f).o; done
$CC $HF -c $H/properties/hybris_properties.c -o $O/hybris_hybris_properties.o
$CXX $HF -c $H/common/dso_handle_counters.cpp -o $O/hybris_dso.o
rm -f $O/libsoloader.a; $AR rcs $O/libsoloader.a $O/so_loader.o $O/relayout.o $O/softfp.o $O/fastclock.o $O/bionic_setjmp.o $O/hybris_*.o

log android shims
cd "$R/android"; O=out; mkdir -p $O/obj
CF="-O2 -g -fPIC -ffunction-sections -std=gnu11 -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -mfpu=vfpv3-d16 -mfloat-abi=hard $INC $W"
for f in log_shim native_window asset_manager looper_input_sensor choreographer ndk_newer opensles media_ndk egl_glue shim_tables; do
  $CC $CF -c $f.c -o $O/obj/$f.o; done
rm -f $O/libandroidshims.a; $AR rcs $O/libandroidshims.a $O/obj/*.o

log fake jni
cd "$R/jni"; O=out; mkdir -p $O
CF="-O2 -g -std=gnu11 -fPIC -ffunction-sections -Wno-unused-parameter -mfpu=neon -mfloat-abi=hard -funwind-tables $INC $W"
for f in fakejni unityplayer up_android up_input up_softinput up_media up_tls up_fmod up_http up_unity6 up_legacy up_services up_kiloo; do
  $CC $CF -c $f.c -o $O/$f.o; done
rm -f $O/libfakejni.a; $AR rcs $O/libfakejni.a $O/fakejni.o $O/unityplayer.o $O/up_*.o

log media
cd "$R/media"; O=out; mkdir -p $O/obj
DEFS="-DUM_HAVE_VPX -DUM_HAVE_VORBIS -DUM_HAVE_OPUS -DUM_HAVE_MP4 -DUM_HAVE_FFMPEG"
CF="-O2 -g -fPIC -std=gnu11 -Wno-unused-parameter -D_FILE_OFFSET_BITS=64 -mfpu=vfpv3-d16 -mfloat-abi=hard $DEFS $INC $W"
OBJS=
for f in um_format um_extractor um_webm um_mp4 um_codec um_surface um_vpx um_audio um_h264 um_ffmpeg um_pmhwdec um_stubs um_compat; do
  $CC $CF -c $f.c -o $O/obj/$f.o; OBJS="$OBJS $O/obj/$f.o"; done
rm -f $O/libuamedia.a; $AR rcs $O/libuamedia.a $OBJS

log host
cd "$R/host"; O=out; mkdir -p $O
F="-O2 -g -mfpu=vfpv3-d16 -mfloat-abi=hard -funwind-tables -I../jni/include -I../jni $INC $W"
OBJS=
for f in ua_host input pointer osk frames framerate gcbudget uinav subway monoinvoke jitlog monoaot jitwarm guiwarm lockstep quality glhooks hitches prof threads futex gltrace glfill gltexdump monodump glopt glpersist glstate glarena glpresent glmemo gpuidle glpass glspec glrename glrec glrec_fg glmerge msaafix display display_sdl fbdev gldriver steamstub plugins plugstubs fmodstub wwise desktopenv mono64 unityhooks fmodasync unitypool unitymath unitylayers memledger monoimage glprobe unitybeh unityjobs unityprefetch nativebeh enginerw unityscripts icallcount unityicalls; do
  $CC $F -c $f.c -o $O/$f.o; OBJS="$OBJS $O/$f.o"; done
$CC $F -ffp-contract=off -c unityverts.c -o $O/unityverts.o
$CC $F -c wwise_tramp.S -o $O/wwise_tramp.o
$CC $F -mfpu=neon -c wwplay.c -o $O/wwplay.o
$CC -O3 -ffast-math -g -w -mfpu=neon -mfloat-abi=hard -funwind-tables -c wwplay_vorbis.c -o $O/wwplay_vorbis.o
$CC $F -O3 -mfpu=neon -c fmplay.c -o $O/fmplay.o
OBJS="$OBJS $O/unityverts.o $O/wwise_tramp.o $O/wwplay.o $O/wwplay_vorbis.o $O/fmplay.o"
fi
log link
LNK="$OBJS ../loader/out/libsoloader.a ../android/out/libandroidshims.a ../jni/out/libfakejni.a ../media/out/libuamedia.a  $LIB -lvpx -lvorbis -logg -lopus  -rdynamic -lSDL2 -lz -ldl -lpthread -lm"
$CXX -o $O/ua_host.debug $LNK -lrt
$CXX -s -o $O/ua_host $LNK -lrt
$CC -s -O2 -rdynamic $INC $LIB -o $O/egltest egltest.c -lEGL -lGLESv2
$CC -s -O2 $INC $LIB -o $O/sdltest sdltest.c -lSDL2
log done
