#!/bin/sh -e
# libs.sh mac|win : SDL3 and an FFmpeg with only the game's formats, from the official sources in ../work/dl, into libs/mac or libs/win.
# (Linux: linux/build-libs.sh does the same inside the build container.)
cd "$(dirname "$0")/.."; R=$PWD; DL=$R/../work/dl; T=$R/../work/src/$1; MIN=15.0; mkdir -p "$T" "$R/libs/$1"
FF="--enable-shared --disable-static --disable-programs --disable-doc --disable-network --disable-autodetect --disable-everything --disable-avdevice --disable-avfilter \
 --enable-swscale --enable-swresample --enable-demuxer=bink,mp3,wav --enable-parser=mpegaudio --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,mp3,mp3float,pcm_s16le,pcm_u8,adpcm_ima_wav,adpcm_ms"
[ -d "$T/ffmpeg-9.1" ] || tar xf "$DL/ffmpeg-9.1.tar.xz" -C "$T"
mkdir -p "$T/ff"
if [ "$1" = mac ]; then
  [ -d "$T/SDL3-3.4.22" ] || tar xf "$DL/SDL3-3.4.22.tar.gz" -C "$T"
  cmake -S "$T/SDL3-3.4.22" -B "$T/sdl" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$MIN -DCMAKE_INSTALL_PREFIX="$R/libs/mac" \
    -DCMAKE_INSTALL_NAME_DIR="$R/libs/mac/lib" -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF
  ninja -C "$T/sdl" install; cp "$T/SDL3-3.4.22/LICENSE.txt" "$R/libs/mac/SDL3-LICENSE.txt"
  cd "$T/ff"; ../ffmpeg-9.1/configure --prefix="$R/libs/mac" --cc=clang --arch=arm64 --extra-cflags="-mmacosx-version-min=$MIN" --extra-ldflags="-mmacosx-version-min=$MIN" $FF
else
  tar xf "$DL/SDL3-devel-3.4.22-mingw.tar.gz" -C "$T"; cp -R "$T/SDL3-3.4.22/x86_64-w64-mingw32/" "$R/libs/win/"; cp "$T/SDL3-3.4.22/LICENSE.txt" "$R/libs/win/SDL3-LICENSE.txt"
  cd "$T/ff"; ../ffmpeg-9.1/configure --prefix="$R/libs/win" --arch=x86_64 --target-os=mingw32 --cross-prefix=x86_64-w64-mingw32- --enable-cross-compile --disable-x86asm --extra-ldflags=-static-libgcc --extra-libs="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic" $FF
fi
make -j8 install
cp "$T/ffmpeg-9.1/COPYING.LGPLv2.1" "$R/libs/$1/FFmpeg-LICENSE.txt"
