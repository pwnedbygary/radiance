#!/bin/bash
# Run inside the ROCm build image by scripts/build-local-radiance.sh.
# Builds the gfx1201 radiance binary against the mounted FFmpeg and ccache trees.
set -euo pipefail

export DEBIAN_FRONTEND=noninteractive
export ROCM_PATH=/opt/rocm HIP_PATH=/opt/rocm
export CC=gcc-14 CXX=g++-14
export PKG_CONFIG_PATH=/opt/ffmpeg/lib/pkgconfig
export LD_LIBRARY_PATH=/opt/ffmpeg/lib:${LD_LIBRARY_PATH:-}
export CCACHE_DIR=/ccache CCACHE_MAXSIZE=30G CCACHE_DEPEND=1
GPU_TARGETS=${GPU_TARGETS:-gfx1201}

apt-get update
apt-get install -y --no-install-recommends \
    cmake ninja-build pkg-config g++-14 gawk libdav1d7 libwebp7 libopenh264-7 \
    busybox-static libopenblas-dev ccache
rm -rf /var/lib/apt/lists/*

cmake -S /src -B /build -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_INSTALL_PREFIX=/opt/radiance \
    -DRAD_WITH_HIP=ON -DRAD_WITH_FFMPEG=ON \
    -DRAD_GPU_TARGETS="${GPU_TARGETS}" \
    -DRAD_BUILD_TESTS=OFF \
    -DCMAKE_HIP_COMPILER=/opt/rocm/lib/llvm/bin/clang++ \
    -DCMAKE_HIP_COMPILER_ROCM_ROOT=/opt/rocm \
    -DCMAKE_HIP_FLAGS=--rocm-path=/opt/rocm \
    -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DCMAKE_HIP_COMPILER_LAUNCHER=ccache > /tmp/configure.log 2>&1 || {
        tail -60 /tmp/configure.log >&2
        exit 1
    }

ninja -C /build radiance
strip /build/bin/radiance -o /out/radiance
ls -l /out/radiance
echo ROCM_RADIANCE_BUILD_DONE
