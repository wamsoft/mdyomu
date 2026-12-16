#!/usr/bin/env python3
"""cmake/pins.cmake（GitHub から取るときの依存の版）をコミットの hash に書き換える。

    python3 tools/pin_deps.py                  # 全部: 隣の checkout があればその HEAD、無ければ GitHub の枝の先
    python3 tools/pin_deps.py typeset kzpocket # 名前を挙げたものだけ
    python3 tools/pin_deps.py --remote         # checkout を見ずに GitHub の枝の先に
    python3 tools/pin_deps.py typeset=<hash>   # 任意のコミット（40 桁）

checkout の HEAD を使うのは、開発で確かめたのがその版だから。GitHub に push されていない
コミットは CI が取れないので止める。make pin から呼ぶ（checkout の場所は local.mk を見る）。
"""
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PINS = ROOT / "cmake" / "pins.cmake"

# 名前: (pins.cmake の変数, リポジトリ, 枝, local.mk の変数, 既定の場所)
DEPS = {
    "typeset":   ("MDYOMU_PIN_TYPESET",   "wamsoft/jtypeset",  "main",                "TYPESET_DIR",   "../typeset"),
    "glyphware": ("MDYOMU_PIN_GLYPHWARE", "wamsoft/glyphware", "master",              "GLYPHWARE_DIR", "../glyphware"),
    "kzpocket":  ("MDYOMU_PIN_KZPOCKET",  "wamsoft/kzpocket",  "main",                "KZPOCKET_DIR",  "../kzpocket"),
    "pocketjs":  ("MDYOMU_PIN_POCKETJS",  "wamsoft/pocketjs",  "krkrz-text-provider", "POCKETJS_DIR",  "../pocketjs"),
}


def git(*args, cwd=None):
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)


def local_mk():
    vals = {}
    f = ROOT / "local.mk"
    if f.exists():
        for line in f.read_text(encoding="utf-8").splitlines():
            m = re.match(r"\s*([A-Z_]+)\s*[:?]?=\s*(.*?)\s*$", line)
            if m:
                vals[m.group(1)] = m.group(2)
    return vals


def checkout_dir(var, default, mk):
    d = os.environ.get(var) or mk.get(var) or str((ROOT / default).resolve())
    return Path(d) if (Path(d) / ".git").exists() else None


def remote_head(repo, branch):
    out = git("ls-remote", f"https://github.com/{repo}.git", branch).stdout.split()
    if not out:
        sys.exit(f"pin: {repo} の {branch} が見つからない")
    return out[0]


def local_head(name, d, repo, branch):
    head = git("rev-parse", "HEAD", cwd=d).stdout.strip()
    if git("status", "--porcelain", "--untracked-files=no", cwd=d).stdout.strip():
        print(f"  注意: {name} の checkout（{d}）にコミットしていない変更がある（固定するのは HEAD のコミット）")
    # checkout の origin が fork 元のこともあるので、remote の名前でなく URL で取って FETCH_HEAD と比べる
    if git("fetch", "-q", f"https://github.com/{repo}.git", branch, cwd=d).returncode != 0:
        sys.exit(f"pin: {repo} の {branch} を取れない")
    if git("merge-base", "--is-ancestor", head, "FETCH_HEAD", cwd=d).returncode != 0:
        sys.exit(f"pin: {name} の HEAD {head[:12]} が GitHub の {repo} {branch} に無い（push してから固定する）")
    return head


def main():
    args = sys.argv[1:]
    remote = "--remote" in args
    args = [a for a in args if a != "--remote"]
    want = {}
    for a in args or list(DEPS):
        name, _, rev = a.partition("=")
        if name not in DEPS:
            sys.exit(f"pin: {name} は知らない（{', '.join(DEPS)}）")
        if rev and not re.fullmatch(r"[0-9a-f]{40}", rev):
            sys.exit(f"pin: {name}={rev} は 40 桁の hash で渡す")
        want[name] = rev

    mk = local_mk()
    text = PINS.read_text(encoding="utf-8")
    changed = False
    for name, rev in want.items():
        var, repo, branch, dirvar, default = DEPS[name]
        d = None if (rev or remote) else checkout_dir(dirvar, default, mk)
        if not rev:
            rev = local_head(name, d, repo, branch) if d else remote_head(repo, branch)
        src = "指定" if want[name] else (f"checkout {d}" if d else f"GitHub {branch}")
        new, n = re.subn(rf'(set\({var}\s+")[0-9a-f]*(")', rf"\g<1>{rev}\g<2>", text)
        if n != 1:
            sys.exit(f"pin: cmake/pins.cmake に {var} が無い")
        mark = "（変わらず）" if new == text else "← 上げた"
        print(f"{name:10} {rev}  {src} {mark}")
        changed |= new != text
        text = new
    if changed:
        PINS.write_bytes(text.encode("utf-8"))
        print("cmake/pins.cmake を書き換えた。コミットする")


if __name__ == "__main__":
    main()
