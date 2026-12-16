# mdyomu を古い glibc 向けに作るためのビルド環境
#
# 手元の新しいディストリビューションでそのまま作ると、算術関数（acosf・sqrtf など）や
# __isoc23_strtol が新しい symbol version になり、できたバイナリがその glibc 以降でしか
# 動かなくなる。コード側では避けられないので、古い glibc に対してビルドする。
#
# 土台は steamdev の deckbuild-sniper（Valve の Steam Linux Runtime 3.0 "sniper" SDK =
# Debian 11 / glibc 2.31。cmake・ninja・vcpkg と SDL3 が要る X11 / Wayland の開発
# パッケージが入っている）。krkrz_linux と同じ土台なので、作り方も揃う。
#
#   準備: steamdev で `bash deckbuild/deckbuild.sh image`（deckbuild-sniper を作る）
#   作る: docker build -t mdyomu-build packaging/linux
#
# mdyomu に足りないのは PocketJS の C SDK を作るための bun と Rust だけなので、それを足す。

ARG BASE_IMAGE=deckbuild-sniper:latest
FROM ${BASE_IMAGE}

USER root

# bun の配布物は unzip で展開する
RUN apt-get update && apt-get install -y --no-install-recommends unzip xz-utils \
    && rm -rf /var/lib/apt/lists/*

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
        'export BUN_INSTALL=/opt/bun' 'export PATH=/opt/cargo/bin:$PATH' \
        > /etc/profile.d/mdyomu-toolchain.sh

RUN bash -lc 'cargo --version && rustc --version && bun --version && cmake --version | head -1'

WORKDIR /work
