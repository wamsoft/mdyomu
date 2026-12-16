#!/usr/bin/env python3
"""CMakeLists.txt の MDYOMU_TYPESET_TAG（GitHub から取るときの jtypeset の版）をコミットの hash に書き換える。

    python3 tools/pin_typeset.py            # jtypeset の main の今のコミット（GitHub に問い合わせる）
    python3 tools/pin_typeset.py <hash>     # 任意のコミット（短い hash でもよい。GitHub で全長に直す）

リリースはこの値で作る（release.yml の pins がタグのときに hash であることを確かめる）。
"""
import re
import subprocess
import sys
from pathlib import Path

REPO = "https://github.com/wamsoft/jtypeset.git"
CMAKE = Path(__file__).resolve().parent.parent / "CMakeLists.txt"


def resolve(rev):
    if re.fullmatch(r"[0-9a-f]{40}", rev):
        return rev
    # 枝の名前なら ls-remote で引ける。短い hash は ls-remote では引けないので、全長で渡してもらう
    out = subprocess.run(["git", "ls-remote", REPO, rev], capture_output=True, text=True, check=True).stdout.split()
    if not out:
        sys.exit(f"pin_typeset: {rev} が {REPO} に見つからない（コミットなら 40 桁の hash で渡す）")
    return out[0]


def main():
    rev = resolve(sys.argv[1] if len(sys.argv) > 1 else "main")
    s = CMAKE.read_text(encoding="utf-8")
    new, n = re.subn(r'(set\(MDYOMU_TYPESET_TAG ")[^"]*(")', rf"\g<1>{rev}\g<2>", s)
    if n != 1:
        sys.exit("pin_typeset: CMakeLists.txt に MDYOMU_TYPESET_TAG が見つからない")
    if new == s:
        print(f"jtypeset は既に {rev}")
        return
    CMAKE.write_bytes(new.encode("utf-8"))
    print(f"jtypeset を {rev} に固定した（CMakeLists.txt をコミットする）")


if __name__ == "__main__":
    main()
