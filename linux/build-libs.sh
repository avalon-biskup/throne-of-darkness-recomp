# Runs in the build container: SDL3 (for the game) and an FFmpeg with only its formats, from the official sources in /dl, into /opt/tod.
set -e
cd /tmp
sha256sum -c - <<S
60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427  /dl/SDL3-3.4.22.tar.gz
1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433  /dl/ffmpeg-9.1.tar.xz
S
tar xf /dl/SDL3-3.4.22.tar.gz; tar xf /dl/ffmpeg-9.1.tar.xz
cmake -S SDL3-3.4.22 -B sdl -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/tod -DCMAKE_INSTALL_LIBDIR=lib -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_X11_XTEST=OFF -DSDL_RPATH=OFF > sdl.log
grep -E "SDL_(X11|WAYLAND|PULSEAUDIO|PIPEWIRE|ALSA|VULKAN|GPU)  " sdl.log || true
make -C sdl -j4 install > /dev/null
mkdir ff; cd ff
../ffmpeg-9.1/configure --prefix=/opt/tod --enable-shared --disable-static --disable-programs --disable-doc --disable-network --disable-autodetect \
  --disable-everything --disable-avdevice --disable-avfilter --enable-swscale --enable-swresample --enable-demuxer=bink,mp3,wav --enable-parser=mpegaudio \
  --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,mp3,mp3float,pcm_s16le,pcm_u8,adpcm_ima_wav,adpcm_ms > /dev/null
make -j4 install > /dev/null
mkdir -p /opt/tod/licenses; cp /tmp/SDL3-3.4.22/LICENSE.txt /opt/tod/licenses/SDL3-LICENSE.txt; cp /tmp/ffmpeg-9.1/COPYING.LGPLv2.1 /opt/tod/licenses/FFmpeg-LICENSE.txt
cp /opt/dep/ImGui-LICENSE.txt /opt/tod/licenses/; rm -rf /tmp/*
