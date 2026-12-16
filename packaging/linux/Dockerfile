# mdyomu を古い glibc 向けに作るためのビルド環境
#
# 手元の新しいディストリビューションでそのまま作ると、算術関数（acosf・sqrtf など）や
# __isoc23_strtol が新しい symbol version になり、できたバイナリがその glibc 以降でしか
# 動かなくなる。コード側では避けられないので、古い glibc に対してビルドする。
#
# 土台は Valve の Steam Linux Runtime 3.0 "sniper" SDK（Debian 11 / glibc 2.31）。
# SDL3 が要る X11 / Wayland の開発パッケージが最初から入っている。
# steamdev の deckbuild-sniper と同じ土台なので、krkrz_linux と作り方が揃う。
#
#   作る: make deb-image        （= docker build -t mdyomu-build packaging/linux）
#   使う: make deb              （= packaging/linux/build-in-container.sh）
#
# deckbuild-sniper が手元にあるならそれを土台にすると速い（cmake と vcpkg を入れ直さずに済む）:
#   docker build -t mdyomu-build --build-arg BASE_IMAGE=deckbuild-sniper:latest packaging/linux
# 下の各段は「既にあれば飛ばす」ので、公開の SDK からでも deckbuild-sniper からでも同じものになる。

ARG BASE_IMAGE=registry.gitlab.steamos.cloud/steamrt/sniper/sdk:latest
FROM ${BASE_IMAGE}

USER root

# Debian 11（bullseye）は LTS が終わり bullseye-security の pool が deb.debian.org から
# 消えた（索引は残るので 404 になる）。archive.debian.org に向け直す。
# unzip は bun の配布物の展開に要る。
RUN sed -i 's#http://deb.debian.org/debian-security#http://archive.debian.org/debian-security#' \
        /etc/apt/sources.list /etc/apt/sources.list.d/* 2>/dev/null; \
    apt-get update && apt-get install -y --no-install-recommends unzip xz-utils ninja-build \
    && rm -rf /var/lib/apt/lists/*

# CMake を揃える。sniper SDK には 3.25 が入っているが、どの土台から作っても同じ版になるよう、
# CMAKE_VERSION より古ければ入れ替える（deckbuild-sniper には既に同じものが入っているので飛ばす）
ARG CMAKE_VERSION=3.31.7
RUN have=$(cmake --version 2>/dev/null | head -1 | grep -oE '[0-9]+(\.[0-9]+)+' || echo 0); \
    if [ "$(printf '%s\n%s\n' "$CMAKE_VERSION" "$have" | sort -V | head -1)" != "$CMAKE_VERSION" ]; then \
        mkdir -p /opt /usr/local/bin \
        && curl -fsSL "https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz" \
            | tar -xz -C /opt \
        && for f in /opt/cmake-${CMAKE_VERSION}-linux-x86_64/bin/*; do \
            ln -sf "$f" /usr/local/bin/"$(basename "$f")"; done; \
    fi; cmake --version | head -1

# vcpkg（manifest の builtin-baseline を解くのに履歴が要るので浅い clone にしない）
ENV VCPKG_ROOT=/opt/vcpkg
RUN if [ ! -x "$VCPKG_ROOT/vcpkg" ]; then \
        git clone https://github.com/microsoft/vcpkg "$VCPKG_ROOT" \
        && "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics; \
    fi
ENV PATH="$VCPKG_ROOT:$PATH"

# Rust（PocketJS の実行時ライブラリ。tools/rust_licenses.py も cargo を使う）
ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo
RUN curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal --no-modify-path \
    && chmod -R a+rwX "$CARGO_HOME" "$RUSTUP_HOME"
ENV PATH="/opt/cargo/bin:$PATH"

# bun（PocketJS の C SDK を作る tools/pocket.ts を動かす）
ENV BUN_INSTALL=/opt/bun
RUN curl -fsSL https://bun.sh/install | bash \
    && ln -sf "$BUN_INSTALL/bin/bun" /usr/local/bin/bun \
    && chmod -R a+rwX "$BUN_INSTALL"

# ログインシェル（bash -l）は /etc/profile で PATH を作り直すので、そこにも置く
RUN printf '%s\n' 'export CARGO_HOME=/opt/cargo' 'export RUSTUP_HOME=/opt/rustup' \
        'export BUN_INSTALL=/opt/bun' 'export VCPKG_ROOT=/opt/vcpkg' \
        'export PATH=/opt/cargo/bin:/opt/vcpkg:$PATH' \
        > /etc/profile.d/mdyomu-toolchain.sh

RUN bash -lc 'cargo --version && rustc --version && bun --version && cmake --version | head -1 && ninja --version'

WORKDIR /work
