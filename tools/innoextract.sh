#!/bin/sh -e
# innoextract.sh : innoextract 1.9 for macOS 15 into libs/mac/bin, from the official source in ../work/dl, a Boost source folder and macOS's own
# liblzma, zlib, bzip2 and iconv. xz's header comes from Homebrew (macOS's SDK has the library only).
cd "$(dirname "$0")/.."; R=$PWD; T=$R/../work/src/innomac; MIN=15.0; K=$(xcrun --show-sdk-path); XZ=/opt/homebrew/opt/xz/include
F="-arch arm64 -mmacosx-version-min=$MIN"; BOOST=${BOOST:-$R/../work/src/boost_1_87_0}; mkdir -p "$T"
[ -d "$T/innoextract-1.9" ] || tar xf "$R/../work/dl/innoextract-1.9.tar.gz" -C "$T"
[ -d "$T/boost" ] || cp -R "$BOOST" "$T/boost"
cd "$T/boost"; [ -x b2 ] || ./bootstrap.sh --with-libraries=iostreams,filesystem,date_time,system,program_options
./b2 -j8 --prefix="$T/inst" --build-dir="$T/bb" --user-config=/dev/null link=static variant=release toolset=clang architecture=arm address-model=64 \
  cxxflags="$F -std=c++17" cflags="$F" linkflags="$F" -sLZMA_INCLUDE=$XZ -sLZMA_LIBPATH=$K/usr/lib -sNO_ZSTD=1 install > "$T/b2.log"
cd "$T"
# newer Boost: directory_iterator has its own header
grep -q filesystem/directory.hpp innoextract-1.9/src/stream/slice.cpp || sed -i '' 's|#include <boost/filesystem/operations.hpp>|&\
#include <boost/filesystem/directory.hpp>|' innoextract-1.9/src/stream/slice.cpp
export CMAKE_POLICY_VERSION_MINIMUM=3.5
cmake -S innoextract-1.9 -B ib -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$MIN \
  -DBOOST_ROOT="$T/inst" -DBoost_NO_BOOST_CMAKE=ON -DBoost_NO_SYSTEM_PATHS=ON -DBoost_USE_STATIC_LIBS=ON -DLZMA_INCLUDE_DIR=$XZ -DLZMA_LIBRARY=$K/usr/lib/liblzma.tbd \
  -DZLIB_INCLUDE_DIR=$K/usr/include -DZLIB_LIBRARY=$K/usr/lib/libz.tbd -DBZIP2_INCLUDE_DIR=$K/usr/include -DBZIP2_LIBRARIES=$K/usr/lib/libbz2.tbd \
  -Diconv_INCLUDE_DIR=$K/usr/include -Diconv_LIBRARY=$K/usr/lib/libiconv.tbd
cmake --build ib -j8
mkdir -p "$R/libs/mac/bin"; cp ib/innoextract "$R/libs/mac/bin/"; cp innoextract-1.9/LICENSE "$R/libs/mac/innoextract-LICENSE.txt"; cp boost/LICENSE_1_0.txt "$R/libs/mac/Boost-LICENSE.txt"
