#!/bin/sh
# Linux の配布物を Debian 11 / glibc 2.31 のコンテナで作る（README の「Linux の配布物と glibc」）。
#
#   準備: make deb-image（packaging/linux/Dockerfile。さらにその土台は steamdev の deckbuild-sniper）
#   使う: make deb        成果物は dist-sniper/
#
# ソースはホストと同じ絶対パスでマウントする（生成物のパスがそのまま通る）。cmake のビルドツリーと
# vcpkg のバイナリキャッシュは named volume に置く（bind mount の遅い I/O を避け、作り直しでも残す）。
set -e

SRC=$(cd "$(dirname "$0")/../.." && pwd)
IMAGE=${MDYOMU_BUILD_IMAGE:-mdyomu-build}
OUT=${MDYOMU_DEB_OUT:-dist-sniper}
BUILD_VOL=mdyomu-sniper-build
CACHE_VOL=mdyomu-sniper-cache

docker volume create "$BUILD_VOL" >/dev/null
docker volume create "$CACHE_VOL" >/dev/null

docker run --rm \
    -v "$SRC:$SRC" \
    -v "$BUILD_VOL:$SRC/build/x64-linux" \
    -v "$CACHE_VOL:/cache" \
    -e VCPKG_DEFAULT_BINARY_CACHE=/cache/vcpkg-bincache \
    -w "$SRC" \
    "$IMAGE" bash -lc "
        set -e
        mkdir -p /cache/vcpkg-bincache
        cmake --preset x64-linux
        cmake --build build/x64-linux --config Release -j\"\$(nproc)\"
        python3 tools/package.py build/x64-linux --out '$OUT'
        # コンテナは root で動くので、ソース側に出たものの所有者を戻す
        chown -R $(id -u):$(id -g) '$OUT'
    "

echo "できたもの: $SRC/$OUT"
