#!/usr/bin/env python3
"""
mdyomu の配布物を作る（ビルド済みのツリーから）。

    python tools/package.py build/x64-windows            # dist/mdyomu-0.1.0-windows-x64.zip
    python tools/package.py build/arm64-osx --out dist   # dist/mdyomu-0.1.0-macos-arm64.zip（mdyomu.app）
    python tools/package.py build/x64-linux              # dist/mdyomu-0.1.0-linux-x64.tar.gz

中身:
    Windows / Linux:  mdyomu-<ver>-<os>/{mdyomu(.exe), data/, licenses/, README.txt}
    macOS:            mdyomu.app/Contents/{MacOS/mdyomu, Resources/data/, Resources/licenses/, Info.plist}
                      （SDL_GetBasePath は .app の Resources を返すので、data/ をそこに置けば findRoot が見つける）

data/ には UI（mdyomu.pkb）・ようこそ（welcome*.md）・フォント（download_fonts.py で取ったもの）・MicroTeX の資源
（microtex_res。数式）を入れる。licenses/ にはフォントの OFL、vcpkg のライブラリの copyright、組み込んだソース
（jtypeset・glyphware・kzpocket・PocketJS・FetchContent のもの）の LICENSE を集める。
"""

import argparse
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 配布に要るフォント（無ければ download_fonts.py を走らせる）
FONTS = [
    "NotoSerifJP-Regular.otf",
    "NotoSerifJP-Bold.otf",
    "NotoSansJP-Regular.otf",
    "NotoSansJP-Bold.otf",
    "Noto-COLRv1.ttf",
]


def die(msg):
    print(f"package: {msg}", file=sys.stderr)
    sys.exit(1)


def read_cache(build):
    cache = {}
    path = os.path.join(build, "CMakeCache.txt")
    if not os.path.exists(path):
        die(f"{path} が無い（先に cmake --preset でビルドする）")
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"^([A-Za-z0-9_]+):[A-Z]+=(.*)$", line.rstrip("\n"))
            if m:
                cache[m.group(1)] = m.group(2)
    return cache


def project_version():
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        m = re.search(r"project\(mdyomu VERSION ([0-9.]+)", f.read())
    return m.group(1) if m else "0.0.0"


def find_exe(build):
    for sub in ("Release", ""):
        for name in ("mdyomu.exe", "mdyomu"):
            p = os.path.join(build, sub, name)
            if os.path.isfile(p):
                return p
    die(f"{build} に mdyomu が無い（Release でビルドする）")


def platform_name(cache):
    triplet = cache.get("VCPKG_TARGET_TRIPLET", "")
    arch = "arm64" if triplet.startswith("arm64") else "x64"
    if "windows" in triplet or sys.platform == "win32":
        return "windows", arch
    if "osx" in triplet or sys.platform == "darwin":
        return "macos", arch
    return "linux", arch


def copy_licenses(cache, build, dest):
    os.makedirs(dest, exist_ok=True)
    # フォント
    fonts = os.path.join(ROOT, "data", "licenses")
    if os.path.isdir(fonts):
        for name in os.listdir(fonts):
            shutil.copy2(os.path.join(fonts, name), os.path.join(dest, name))
    else:
        print("package: warning: data/licenses が無い（download_fonts.py を走らせる）")
    # vcpkg のライブラリ
    triplet = cache.get("VCPKG_TARGET_TRIPLET", "")
    share = os.path.join(build, "vcpkg_installed", triplet, "share")
    if os.path.isdir(share):
        for pkg in sorted(os.listdir(share)):
            c = os.path.join(share, pkg, "copyright")
            if os.path.isfile(c):
                shutil.copy2(c, os.path.join(dest, f"{pkg}.txt"))
    # 組み込んだソース（ローカルの checkout か FetchContent）
    sources = {}
    for key, name in (("TYPESET_DIR", "jtypeset"), ("GLYPHWARE_DIR", "glyphware"), ("KZPOCKET_DIR", "kzpocket"),
                      ("POCKETJS_DIR", "pocketjs")):
        if cache.get(key):
            sources[name] = cache[key]
    deps = cache.get("FETCHCONTENT_BASE_DIR", os.path.join(build, "_deps"))
    if os.path.isdir(deps):
        for d in sorted(os.listdir(deps)):
            if d.endswith("-src"):
                sources.setdefault(d[:-4], os.path.join(deps, d))
    for name, src in sources.items():
        if not os.path.isdir(src):
            continue
        for lic in ("LICENSE", "LICENSE.txt", "LICENSE.md", "COPYING", "License.txt"):
            p = os.path.join(src, lic)
            if os.path.isfile(p):
                shutil.copy2(p, os.path.join(dest, f"{name}.txt"))
                break
        else:
            print(f"package: warning: {name} の LICENSE が見つからない（{src}）")


def copy_data(cache, dest):
    data = os.path.join(ROOT, "data")
    os.makedirs(dest, exist_ok=True)
    for name in ("mdyomu.pkb", "welcome.md", "welcome.en.md"):
        shutil.copy2(os.path.join(data, name), os.path.join(dest, name))
    missing = [f for f in FONTS if not os.path.isfile(os.path.join(data, f))]
    if missing:
        die(f"フォントが無い: {', '.join(missing)}（python data/download_fonts.py）")
    for f in FONTS:
        shutil.copy2(os.path.join(data, f), os.path.join(dest, f))
    res = cache.get("TYPESET_MICROTEX_RES_DIR", "")
    if res and os.path.isdir(res):
        shutil.copytree(res, os.path.join(dest, "microtex_res"), dirs_exist_ok=True)
    else:
        print("package: warning: MicroTeX の資源が無い（数式は組めない）")


README = """mdyomu {version}

Markdown を日本語組版ライブラリ jtypeset で組んで読むビューワーです。
A Markdown viewer that typesets documents with jtypeset, a Japanese typesetting library.

起動 / Start:
  {start}

使い方は起動したときに開く「ようこそ」の文書にあります（上の帯の「設定」で English に切り替えられます）。
The welcome document opened at startup explains the controls ("Settings" → Language → English).

設定は次の場所に保存されます / Settings are saved in:
  {prefs}

licenses/ にフォント（SIL Open Font License）と使っているライブラリの使用許諾があります。
licenses/ contains the font licenses (SIL Open Font License) and the licenses of the bundled libraries.
"""


def write_readme(path, version, osname):
    start = {
        "windows": "mdyomu.exe（ファイルやフォルダを窓に落とすか、mdyomu.exe file.md）",
        "macos": "mdyomu.app（初回は右クリック →「開く」。署名していないため / unsigned: right-click → Open the first time）",
        "linux": "./mdyomu [file.md | folder]",
    }[osname]
    prefs = {
        "windows": "%APPDATA%\\wamsoft\\mdyomu\\state.json",
        "macos": "~/Library/Application Support/wamsoft/mdyomu/state.json",
        "linux": "~/.local/share/wamsoft/mdyomu/state.json",
    }[osname]
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(README.format(version=version, start=start, prefs=prefs))


INFO_PLIST = """<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>mdyomu</string>
  <key>CFBundleDisplayName</key><string>mdyomu</string>
  <key>CFBundleIdentifier</key><string>jp.wamsoft.mdyomu</string>
  <key>CFBundleVersion</key><string>{version}</string>
  <key>CFBundleShortVersionString</key><string>{version}</string>
  <key>CFBundleExecutable</key><string>mdyomu</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>CFBundleDocumentTypes</key>
  <array>
    <dict>
      <key>CFBundleTypeName</key><string>Markdown</string>
      <key>CFBundleTypeRole</key><string>Viewer</string>
      <key>CFBundleTypeExtensions</key><array><string>md</string><string>markdown</string></array>
      <key>LSItemContentTypes</key><array><string>net.daringfireball.markdown</string></array>
    </dict>
  </array>
</dict>
</plist>
"""


def make_zip(src_dir, out, base):
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for dirpath, _, files in os.walk(src_dir):
            for name in files:
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, os.path.dirname(src_dir))
                info = zipfile.ZipInfo.from_file(full, rel)
                info.compress_type = zipfile.ZIP_DEFLATED
                with open(full, "rb") as f:
                    z.writestr(info, f.read())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build", help="ビルドのフォルダ（build/<preset>）")
    ap.add_argument("--out", default=os.path.join(ROOT, "dist"), help="出力先（既定 dist/）")
    ap.add_argument("--version", default=None, help="版（既定は CMakeLists.txt の project VERSION）")
    args = ap.parse_args()

    build = os.path.abspath(args.build)
    cache = read_cache(build)
    version = args.version or project_version()
    osname, arch = platform_name(cache)
    exe = find_exe(build)
    stem = f"mdyomu-{version}-{osname}-{arch}"
    out_dir = os.path.abspath(args.out)
    stage = os.path.join(out_dir, stem)
    if os.path.exists(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)

    if osname == "macos":
        app = os.path.join(stage, "mdyomu.app", "Contents")
        os.makedirs(os.path.join(app, "MacOS"))
        shutil.copy2(exe, os.path.join(app, "MacOS", "mdyomu"))
        copy_data(cache, os.path.join(app, "Resources", "data"))
        copy_licenses(cache, build, os.path.join(app, "Resources", "licenses"))
        with open(os.path.join(app, "Info.plist"), "w", encoding="utf-8", newline="\n") as f:
            f.write(INFO_PLIST.format(version=version))
        write_readme(os.path.join(stage, "README.txt"), version, osname)
        if shutil.which("codesign"):
            # 署名は ad-hoc（arm64 は署名の無いバイナリを動かせない。公証は後）
            subprocess.run(["codesign", "--force", "--deep", "-s", "-", os.path.join(stage, "mdyomu.app")], check=True)
    else:
        shutil.copy2(exe, os.path.join(stage, os.path.basename(exe)))
        copy_data(cache, os.path.join(stage, "data"))
        copy_licenses(cache, build, os.path.join(stage, "licenses"))
        write_readme(os.path.join(stage, "README.txt"), version, osname)

    if osname == "linux":
        out = os.path.join(out_dir, stem + ".tar.gz")
        with tarfile.open(out, "w:gz") as t:
            t.add(stage, arcname=stem)
    elif osname == "macos" and shutil.which("ditto"):
        out = os.path.join(out_dir, stem + ".zip")
        if os.path.exists(out):
            os.remove(out)
        # ditto は実行属性・署名の拡張属性を保ったまま zip にする
        subprocess.run(["ditto", "-c", "-k", "--keepParent", stage, out], check=True)
    else:
        out = os.path.join(out_dir, stem + ".zip")
        make_zip(stage, out, stem)
    print(out)


if __name__ == "__main__":
    main()
