#!/usr/bin/env bash

if [ -z "$1" ]; then
  echo "Usage: ./build.sh FFMPEG_SRC_DIR"
  exit 1
fi

FFMPEG_SRC_DIR=$1

if [ -z "$ANDROID_API_LEVEL" ]; then
  ANDROID_API_LEVEL=35
fi

if [ -z "$TARGET_ABI" ]; then
  TARGET_ABI="aarch64"
fi

if [ -z "$AVCODEC_INSTALL_DIR" ]; then
  AVCODEC_INSTALL_DIR=$(pwd)/build/ffmpeg/$TARGET_ABI
fi

case "$OSTYPE" in
  darwin*)  NDK_HOST="darwin-x86_64" ;;
  linux*)   NDK_HOST="linux-x86_64" ;;
  msys*)    NDK_HOST="windows-x86_64" ;;
  *)        echo "unknown host type: \"$OSTYPE\"" && exit 1;;
esac

case ${TARGET_ABI} in
  armv7-a)
    TOOLCHAIN=armv7a-linux-androideabi
    ;;
  aarch64)
    TOOLCHAIN=aarch64-linux-android
    ;;
  x86)
    TOOLCHAIN=i686-linux-android
    EXTRA_CONFIG="--disable-asm"
    ;;
  x86_64)
    TOOLCHAIN=x86_64-linux-android
    ARCH=x86_64
    EXTRA_CONFIG="--disable-asm"
    ;;
esac

NDK_TOOLCHAIN_PATH=$ANDROID_NDK/toolchains/llvm/prebuilt/$NDK_HOST
CC=$NDK_TOOLCHAIN_PATH/bin/${TOOLCHAIN}${ANDROID_API_LEVEL}-clang
MAKE_EXECUTABLE=$ANDROID_NDK/prebuilt/$NDK_HOST/bin/make

if [ ! -d "$FFMPEG_SRC_DIR" ]; then
  echo "not a directory: $FFMPEG_SRC_DIR"
  exit 1
fi

# libxml2, for the DASH demuxer: FFmpeg reads DASH manifests (MPD) only when it is configured with libxml2. Set
# LIBXML2_SRC_DIR to an extracted libxml2 source tree; it is built as a static library for the target and linked into
# libavformat. Without LIBXML2_SRC_DIR the libraries are built without DASH support.
LIBXML2_CONFIG=""
LIBXML2_CFLAGS=""
if [ -n "$LIBXML2_SRC_DIR" ]; then
  if [ ! -f "$LIBXML2_SRC_DIR/configure" ]; then
    echo "not a libxml2 source tree: $LIBXML2_SRC_DIR"
    exit 1
  fi
  if [ -z "$LIBXML2_INSTALL_DIR" ]; then
    LIBXML2_INSTALL_DIR=$(pwd)/build/libxml2/$TARGET_ABI
  fi
  mkdir -p $LIBXML2_INSTALL_DIR
  LIBXML2_INSTALL_DIR=$(readlink -f $LIBXML2_INSTALL_DIR)
  (
    cd $LIBXML2_SRC_DIR && \
    ./configure \
      --host=$TOOLCHAIN \
      --prefix=$LIBXML2_INSTALL_DIR \
      CC=$CC \
      AR=$NDK_TOOLCHAIN_PATH/bin/llvm-ar \
      RANLIB=$NDK_TOOLCHAIN_PATH/bin/llvm-ranlib \
      CFLAGS="-O3 -fPIC" \
      --enable-static --disable-shared --with-pic \
      --without-python --without-zlib --without-lzma --without-iconv --without-icu \
      --without-http --without-ftp --without-modules --without-threads --without-debug && \
    $MAKE_EXECUTABLE clean && \
    $MAKE_EXECUTABLE -j$(nproc) && \
    $MAKE_EXECUTABLE install
  ) || { echo "libxml2 build failed"; exit 1; }
  export PKG_CONFIG_PATH=$LIBXML2_INSTALL_DIR/lib/pkgconfig
  LIBXML2_CONFIG="--enable-libxml2 --pkg-config-flags=--static"
  # FFmpeg includes <libxml2/libxml/...>, libxml2's pkg-config file only adds include/libxml2
  LIBXML2_CFLAGS="-I$LIBXML2_INSTALL_DIR/include"
fi

if [ ! -d "$AVCODEC_INSTALL_DIR" ]; then
  mkdir -p $AVCODEC_INSTALL_DIR
fi

AVCODEC_INSTALL_DIR=$(readlink -f $AVCODEC_INSTALL_DIR)
cd $FFMPEG_SRC_DIR

./configure \
  --prefix=$AVCODEC_INSTALL_DIR \
  --enable-cross-compile \
  --target-os=android \
  --arch=$TARGET_ABI \
  --sysroot=$NDK_TOOLCHAIN_PATH/sysroot \
  --cc=$CC \
  --cxx=$CC++ \
  --ld=$CC \
  --ar=$NDK_TOOLCHAIN_PATH/bin/llvm-ar \
  --as=$CC \
  --nm=$NDK_TOOLCHAIN_PATH/bin/llvm-nm \
  --ranlib=$NDK_TOOLCHAIN_PATH/bin/llvm-ranlib \
  --strip=$NDK_TOOLCHAIN_PATH/bin/llvm-strip \
  --extra-cflags="-O3 -fPIC ${LIBXML2_CFLAGS}" \
  --extra-ldflags="-Wl,-z,max-page-size=16384" \
  --pkg-config=/usr/bin/pkg-config \
  --enable-shared \
  --disable-static \
  --disable-programs \
  --disable-doc \
  --enable-jni \
  --enable-mediacodec \
  --enable-decoder=mp3_mediacodec \
  --enable-decoder=aac_mediacodec \
  --enable-decoder=h264_mediacodec \
  --enable-decoder=hevc_mediacodec \
  ${LIBXML2_CONFIG} \
  ${EXTRA_CONFIG}
  
$MAKE_EXECUTABLE clean
$MAKE_EXECUTABLE -j$(nproc)
$MAKE_EXECUTABLE install

# when making changes to the build configuration, 
# make sure the license here reflects the build configuration
cp ./COPYING.LGPLv2.1 ${AVCODEC_INSTALL_DIR}/LICENSE
if [ -n "$LIBXML2_SRC_DIR" ]; then
  # libxml2 is linked into libavformat: its notice goes with the libraries
  cp $LIBXML2_SRC_DIR/Copyright ${AVCODEC_INSTALL_DIR}/LICENSE.libxml2
fi