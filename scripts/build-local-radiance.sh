#!/bin/bash
# Build the local fork deployment: ROCm radiance binary + derived runtime image.
#
# Overridable environment:
#   OUT_DIR       binary output directory (default /home/garyb/radiance-build-docker)
#   FFMPEG_DIR    FFmpeg 8.1.3 install tree (default /home/garyb/radiance-ffmpeg)
#   CCACHE_DIR    ccache directory (default /home/garyb/radiance-ccache)
#   ROCM_IMAGE    builder image (default rocm/dev-ubuntu-24.04:10.1.0-full)
#   BASE_IMAGE    runtime image (default stilldeadcode/radiance:latest)
#   GPU_TARGETS   HIP GPU target list (default gfx1201)
#   PULL_BASE=1   pull BASE_IMAGE before building the derived image
#   DOCKER_CONFIG optional Docker config directory (e.g. an anonymous pull config)
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR=${OUT_DIR:-/home/garyb/radiance-build-docker}
FFMPEG_DIR=${FFMPEG_DIR:-/home/garyb/radiance-ffmpeg}
CCACHE_DIR=${CCACHE_DIR:-/home/garyb/radiance-ccache}
ROCM_IMAGE=${ROCM_IMAGE:-rocm/dev-ubuntu-24.04:10.1.0-full}
BASE_IMAGE=${BASE_IMAGE:-stilldeadcode/radiance:latest}
GPU_TARGETS=${GPU_TARGETS:-gfx1201}

VERSION=$(sed -n 's/^project(radiance VERSION \([0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -1)
[ -n "$VERSION" ] || { echo "build-local-radiance.sh: no project version in CMakeLists.txt" >&2; exit 1; }
IMAGE="radiance-local:${VERSION}-ui"

mkdir -p "$OUT_DIR"

DOCKER=(docker)
if [ -n "${DOCKER_CONFIG:-}" ]; then
    DOCKER=(docker --config "$DOCKER_CONFIG")
elif [ -d /tmp/opencode/docker-anon ]; then
    DOCKER=(docker --config /tmp/opencode/docker-anon)
fi

LOG=$(mktemp /tmp/radiance-rocm-build.XXXXXX.log)
trap 'rm -f "$LOG"' EXIT
if ! "${DOCKER[@]}" run --rm --network host \
    -e GPU_TARGETS="$GPU_TARGETS" \
    -v "$REPO:/src:ro" \
    -v "$FFMPEG_DIR:/opt/ffmpeg:ro" \
    -v "$CCACHE_DIR:/ccache" \
    -v "$OUT_DIR:/out" \
    -v "$REPO/scripts/radiance-rocm-container-build.sh:/build.sh:ro" \
    "$ROCM_IMAGE" bash /build.sh > "$LOG" 2>&1; then
    tail -60 "$LOG" >&2
    echo "build-local-radiance.sh: ROCm build failed (full log $LOG)" >&2
    trap - EXIT
    exit 1
fi
tail -8 "$LOG"

if [ "${PULL_BASE:-0}" = "1" ]; then
    "${DOCKER[@]}" pull "$BASE_IMAGE"
fi

DOCKERFILE=$(mktemp /tmp/radiance-local.XXXXXX.Dockerfile)
trap 'rm -f "$LOG" "$DOCKERFILE"' EXIT
cat > "$DOCKERFILE" <<EOF
FROM ${BASE_IMAGE}
COPY radiance /opt/radiance/bin/radiance
LABEL org.opencontainers.image.version="${VERSION}" \\
      org.opencontainers.image.revision="pwnedbygary-fork" \\
      org.opencontainers.image.title="radiance"
EOF

DOCKER_BUILDKIT=0 "${DOCKER[@]}" build --network host -t "$IMAGE" -f "$DOCKERFILE" "$OUT_DIR"
echo "Built $IMAGE from $BASE_IMAGE with $OUT_DIR/radiance (v$VERSION)"
