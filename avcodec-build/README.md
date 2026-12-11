# Scripts to build ffmpeg libraries for Android

Helper script to build ffmpeg libraries for Android.
The script is intended for use on Linux & Mac OSX. 
On Windows, building is supported through WSL, or else using the Dockerfile.

Please use the following introductions according to your target ANDROID_API, ndk, etc.

The libraries are built with the DASH demuxer when libxml2 sources are given (`LIBXML2_SRC_DIR`): FFmpeg reads DASH manifests
(MPD) only with libxml2. libxml2 is built as a static library and linked into `libavformat`; its notice is copied to
`LICENSE.libxml2` next to the libraries. The Dockerfile always builds with it.

***build.sh* usage :**

```
# Get ffmpeg sources
mkdir -p src
curl -LO "https://www.ffmpeg.org/releases/ffmpeg-7.1.1.tar.bz2"
tar xf ffmpeg-7.1.1.tar.bz2 -C src && rm ffmpeg-7.1.1.tar.bz2

# Get libxml2 sources (for the DASH demuxer; leave out to build without DASH)
curl -LO "https://download.gnome.org/sources/libxml2/2.13/libxml2-2.13.5.tar.xz"
tar xf libxml2-2.13.5.tar.xz -C src && rm libxml2-2.13.5.tar.xz
export LIBXML2_SRC_DIR=$(pwd)/src/libxml2-2.13.5

# Configure NDK path
export ANDROID_SDK=/path/to/android-sdk
export ANDROID_NDK=${ANDROID_SDK}/ndk/27.2.12479018

# Configure build target
export TARGET_ABI=aarch64
export ANDROID_API_LEVEL=35
export AVCODEC_INSTALL_DIR=build/ffmpeg/aarch64

# Build
./build.sh src/ffmpeg-7.1.1
```


***Dockerfile* usage :** 

**Linux (x86-64)**
```
docker build -t ffmpeg-builder:27 --build-arg NDK_VERSION=27.2.12479018 .
 
docker run -v $(pwd)/build/ffmpeg/aarch64:/usr/build/ffmpeg --env TARGET_ABI=aarch64 --env ANDROID_API_LEVEL=35 ffmpeg-builder:27
```

**Windows (x86-64) (with PowerShell)**
```
docker build -t ffmpeg-builder:27 --build-arg NDK_VERSION=27.2.12479018 .
 
docker run -v ${pwd}/build/ffmpeg/aarch64:/usr/build/ffmpeg --env TARGET_ABI=aarch64 --env ANDROID_API_LEVEL=35 ffmpeg-builder:27
```

**Windows (x86-64) (with Git Bash)**
```
docker build -t ffmpeg-builder:27 --build-arg NDK_VERSION=27.2.12479018 .
 
docker run -v /$(PWD)/build/ffmpeg/aarch64:/usr/build/ffmpeg --env TARGET_ABI=aarch64 --env ANDROID_API_LEVEL=35 ffmpeg-builder:27
```

**On arm64 hosts, such as Mac OSX on Apple silicon**

If you are building the container on an ARM host (eg. Snapdragon X Elite, Apple silicon), use [podman](https://podman.io/) instead of docker with the [--arch](https://docs.podman.io/en/latest/markdown/podman-run.1.html#arch-arch) option: 

```
podman build -t ffmpeg-builder:27 --build-arg NDK_VERSION=27.2.12479018 .

podman run --arch=amd64 -v ${pwd}/build/ffmpeg/aarch64:/usr/build/ffmpeg --env TARGET_ABI=aarch64 --env ANDROID_API_LEVEL=35 ffmpeg-builder:27
```


## Additional recommendations in relation to the V3C Immersive Platform

### Android
Once compiled, the `.so` libraries from the build artifacts' `lib` directory can be included into the `./External/avcodec/7.1/Android/arm64-v8a/lib` directory of the [rt-v3c-decoder-plugin](https://github.com/5G-MAG/rt-v3c-decoder-plugin).

