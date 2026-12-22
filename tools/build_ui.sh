#!/bin/sh
# PocketJS の UI (ui/) を data/mdyomu.pkb にコンパイルする (中身は kzpocket の tools/build_ui.sh)
#
# 使い方: tools/build_ui.sh [PocketJS の checkout]   (既定は kzpocket の隣の pocketjs)
# kzpocket の場所は環境変数 KZPOCKET_DIR (既定はリポジトリの隣の ../kzpocket)
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
exec sh "${KZPOCKET_DIR:-$root/../kzpocket}/tools/build_ui.sh" "$root" "$@"
