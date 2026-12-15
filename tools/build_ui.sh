#!/bin/sh
# PocketJS の UI (ui/) を data/mdyomu.pkb にコンパイルする
#
# 使い方: tools/build_ui.sh [pocketjs の checkout]   (既定: リポジトリの隣の ../pocketjs)
# 要るもの: bun、 PocketJS (文字計測の口を足した fork: https://github.com/wamsoft/pocketjs の krkrz-text-provider)
# (jsengine の tools/build_pocket_ui.sh を元にしたもの)
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
pocketjs=$(cd "${1:-$root/../pocketjs}" && pwd)
ui="$root/ui"
out="$root/data/mdyomu.pkb"

cd "$ui"
bun install --silent
# @pocketjs/framework は PocketJS の checkout をそのまま使う (npm の版は文字計測の口を持たないため)
fw="$ui/node_modules/@pocketjs/framework"
if [ ! -e "$fw" ]; then
    mkdir -p "$(dirname "$fw")"
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) cmd //c mklink //J "$(cygpath -w "$fw")" "$(cygpath -w "$pocketjs")" > /dev/null ;;
        *) ln -s "$pocketjs" "$fw" ;;
    esac
fi
# 縮めて出す (縮めないと、 束ねた JS に checkout のローカルパスがコメントで残り、 それが .pkb に入る)
POCKETJS_MINIFY=1 bun "$pocketjs/tools/pocket.ts" compile --config pocket.host.config.ts
built=$(ls "$ui"/dist/*.pkb 2>/dev/null | head -n 1)
if [ -z "$built" ]; then
    echo "no .pkb produced in $ui/dist" >&2
    exit 1
fi
cp "$built" "$out"
echo "wrote $out"
