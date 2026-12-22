#!/usr/bin/env python3
"""
mdyomu の配布物を作る（ビルド済みのツリーから）。

    python tools/package.py build/x64-windows              # 配置版とインストーラ版の両方を dist/ に
    python tools/package.py build/x64-windows --kind portable
    python tools/package.py build/arm64-osx --version 0.1.0
    python tools/package.py --from-stage <フォルダ> --version 0.1.0 --sign   # 組み立て済みの中身に署名して包む（Windows）

作るもの（<v> は版、<a> は x64 / arm64）:

    配置版（展開して置くだけで動く）
      Windows  mdyomu-<v>-windows-<a>.zip      mdyomu.exe・data/・licenses/・README.txt・portable.txt
      Linux    mdyomu-<v>-linux-<a>.tar.gz     同上（mdyomu）
      macOS    mdyomu-<v>-macos-<a>.zip        mdyomu.app（どこに置いてもよい）
    インストーラ版
      Windows  mdyomu-<v>-windows-<a>-setup.exe  Inno Setup（packaging/windows/mdyomu.iss。iscc が要る）
      Linux    mdyomu_<v>_<amd64|arm64>.deb      /opt/mdyomu・/usr/bin/mdyomu・.desktop（dpkg-deb が要る）
      macOS    mdyomu-<v>-macos-<a>.dmg          mdyomu.app と Applications への別名（hdiutil が要る）

配置版は portable.txt を同梱し、設定を同じフォルダの settings/ に置く（ユーザーのフォルダに書かない）。
Windows の署名は、ビルドとは別のところで付ける（リリースの sign-windows ジョブ。署名の権限をビルドのジョブに渡さない
ため）。ビルドの側が dist/ に残した中身のフォルダ 2 つ（mdyomu-<v>-windows-<a> と …-setup）を --from-stage で渡すと、
実行ファイルに署名 → zip と Inno Setup で包む → アンインストーラとインストーラに署名、の順に進める（tools/sign_windows.py）。

インストーラ版と macOS は OS の決まった場所（%APPDATA% / ~/Library/Application Support / ~/.local/share）に置く。

data/ には UI（mdyomu.pkb）・ようこそ（welcome*.md）・フォント（download_fonts.py で取ったもの）・MicroTeX の資源
（microtex_res。数式）を入れる。licenses/ にはフォントの OFL、vcpkg のライブラリの copyright、組み込んだソース
（jtypeset・glyphware・kzpocket と同梱の QuickJS-NG・PocketJS・FetchContent のもの）の LICENSE、PocketJS の実行時
ライブラリに入る Rust のクレートの使用許諾（kzpocket の tools/rust_licenses.py。cargo が要る）を集め、THIRD-PARTY.txt に一覧を書く。
"""

import argparse
import filecmp
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile

import sign_windows

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 自分たちの名前で署名する実行ファイル（配布物の中の相対の場所）。他社のものは入れない
OWN_BINARIES = ("mdyomu.exe",)

# 配布に要るフォント（無ければ download_fonts.py を走らせる）
FONTS = [
    "NotoSerifJP-Regular.otf",
    "NotoSerifJP-Bold.otf",
    "NotoSansJP-Regular.otf",
    "NotoSansJP-Bold.otf",
    "NotoSansSymbols2-Regular.ttf",
    "Noto-COLRv1.ttf",
]
LICENSE_NAMES = ("LICENSE", "LICENSE.txt", "LICENSE.md", "LICENSE.TXT", "COPYING", "License.txt", "license.txt")


def die(msg):
    print(f"package: {msg}", file=sys.stderr)
    sys.exit(1)


def warn(msg):
    print(f"package: warning: {msg}", file=sys.stderr)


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


# --------------------------------------------------------------------------------------------- 使用許諾

def first_license(d):
    for n in LICENSE_NAMES:
        p = os.path.join(d, n)
        if os.path.isfile(p):
            return p
    return None


def pocket_sdk_dir(cache, build):
    for d in (cache.get("KZPOCKET_SDK_RESOLVED", ""), os.path.join(build, "pocket-sdk")):
        if d and os.path.isfile(os.path.join(d, "sdk-manifest.json")):
            return d
    return None


def copy_licenses(cache, build, dest):
    """licenses/ を作り、THIRD-PARTY.txt（名前と使用許諾のファイルの対応）を書く"""
    os.makedirs(dest, exist_ok=True)
    entries = []   # (名前, ファイル名, 説明)

    def put(name, src, note=""):
        fname = f"{name}.txt"
        shutil.copy2(src, os.path.join(dest, fname))
        entries.append((name, fname, note))

    # mdyomu 自身
    own = first_license(ROOT)
    if own:
        shutil.copy2(own, os.path.join(dest, "LICENSE-mdyomu.txt"))
    else:
        warn("mdyomu の LICENSE が無い（リポジトリのルートに置く）")
    # フォント
    fonts = os.path.join(ROOT, "data", "licenses")
    if os.path.isdir(fonts):
        for name in sorted(os.listdir(fonts)):
            put(os.path.splitext(name)[0], os.path.join(fonts, name), "font (SIL Open Font License 1.1)")
    else:
        warn("data/licenses が無い（python data/download_fonts.py を走らせる）")
    # vcpkg のライブラリ
    triplet = cache.get("VCPKG_TARGET_TRIPLET", "")
    share = os.path.join(build, "vcpkg_installed", triplet, "share")
    if os.path.isdir(share):
        for pkg in sorted(os.listdir(share)):
            # vcpkg-cmake・vcpkg-tool-meson などはビルドの道具で配布物に入らない（macOS / Linux では
            # ホストと対象の triplet が同じなので、対象のライブラリと同じ share/ に入る）
            if pkg.startswith("vcpkg-"):
                continue
            c = os.path.join(share, pkg, "copyright")
            if os.path.isfile(c):
                put(pkg, c, "vcpkg")
    # 組み込んだソース（ローカルの checkout か FetchContent）と、その中に同梱されたもの（external/ third_party/）
    sources = {}
    for key, name in (("TYPESET_DIR", "jtypeset"), ("GLYPHWARE_DIR", "glyphware"), ("KZPOCKET_DIR", "kzpocket"),
                      ("POCKETJS_DIR", "pocketjs")):
        if cache.get(key) and os.path.isdir(cache[key]):
            sources[name] = cache[key]
    deps = cache.get("FETCHCONTENT_BASE_DIR", os.path.join(build, "_deps"))
    if os.path.isdir(deps):
        for d in sorted(os.listdir(deps)):
            if d.endswith("-src"):
                sources.setdefault(d[:-4], os.path.join(deps, d))
    vendored = {}
    for name, src in list(sources.items()):
        for sub in ("external", "third_party"):
            base = os.path.join(src, sub)
            if os.path.isdir(base):
                for d in sorted(os.listdir(base)):
                    if os.path.isdir(os.path.join(base, d)) and d not in sources:
                        vendored[d] = (os.path.join(base, d), name)
    for name, src in sources.items():
        lic = first_license(src)
        if lic:
            put(name, lic, "source")
        else:
            warn(f"{name} の LICENSE が見つからない（{src}）")
    for name, (src, parent) in vendored.items():
        lic = first_license(src)
        if lic:
            put(name, lic, f"source (bundled in {parent})")
        else:   # 使用許諾の無い同梱物は親（同じ作者の写し）の使用許諾に含まれるとみなす
            print(f"package: note: {parent} に同梱の {name} は LICENSE が無い（{parent} の使用許諾に含まれるとみなす）")
    # PocketJS の実行時ライブラリ（Rust）に入るクレート
    sdk = pocket_sdk_dir(cache, build)
    pocketjs = sources.get("pocketjs")
    script = os.path.join(sources.get("kzpocket", ""), "tools", "rust_licenses.py")
    if sdk and pocketjs and os.path.isfile(script) and shutil.which("cargo"):
        out = os.path.join(dest, "pocketjs-rust-crates.txt")
        r = subprocess.run([sys.executable, script, pocketjs,
                            os.path.join(sdk, "sdk-manifest.json"), out])
        if r.returncode == 0:
            entries.append(("pocketjs-rust-crates", "pocketjs-rust-crates.txt", "Rust crates in the PocketJS runtime"))
        else:
            warn("Rust のクレートの使用許諾を集められなかった")
    else:
        warn("Rust のクレートの使用許諾を集められない（PocketJS の SDK・ソース・kzpocket の rust_licenses.py・cargo のどれかが無い）")

    with open(os.path.join(dest, "THIRD-PARTY.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("mdyomu includes the following third-party software and fonts.\n"
                "mdyomu は次のソフトウェアとフォントを含みます。各使用許諾は同じフォルダのファイルにあります。\n\n")
        for name, fname, note in sorted(entries):
            f.write(f"  {name:<28} {fname:<36} {note}\n")
        f.write("\nPortions of this software are copyright (C) The FreeType Project (https://freetype.org).\n"
                "All rights reserved.\n")


# --------------------------------------------------------------------------------------------- 中身

def copy_data(cache, dest):
    data = os.path.join(ROOT, "data")
    os.makedirs(dest, exist_ok=True)
    for name in ("mdyomu.pkb", "welcome.md", "welcome.en.md", "manual.ja.md", "manual.en.md"):
        shutil.copy2(os.path.join(data, name), os.path.join(dest, name))
    missing = [f for f in FONTS if not os.path.isfile(os.path.join(data, f))]
    if missing:
        die(f"フォントが無い: {', '.join(missing)}（python data/download_fonts.py）")
    for f in FONTS:
        shutil.copy2(os.path.join(data, f), os.path.join(dest, f))
    res = cache.get("TYPESET_MICROTEX_RES_DIR", "")
    if res and os.path.isdir(res):
        shutil.copytree(res, os.path.join(dest, "microtex_res"), dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns("*.tex", "RES_README"))
    else:   # 数式はビューワーの既定（MicroTeX）で組むので、資源の無い配布物は作らない
        die("MicroTeX の資源が無い（TYPESET_MICROTEX_RES_DIR。vcpkg の feature microtex でビルドする）")


def write_readme(path, version, osname, kind):
    with open(os.path.join(ROOT, "packaging", "README.txt"), encoding="utf-8") as f:
        text = f.read()
    start = {
        "windows": {"portable": "mdyomu.exe", "installer": "スタートメニューの mdyomu / Start menu → mdyomu"},
        "linux": {"portable": "./mdyomu [file.md | folder]", "installer": "mdyomu [file.md | folder]"},
        "macos": {"portable": "mdyomu.app", "installer": "mdyomu.app"},
    }[osname][kind]
    if kind == "portable" and osname != "macos":
        prefs = ("このフォルダの settings/（portable.txt を消すと OS の決まった場所）\n"
                 "  settings/ in this folder (delete portable.txt to use the OS location)")
    else:
        prefs = {
            "windows": "%APPDATA%\\wamsoft\\mdyomu\\",
            "macos": "~/Library/Application Support/wamsoft/mdyomu/",
            "linux": "~/.local/share/wamsoft/mdyomu/",
        }[osname]
    text = text.replace("{version}", version).replace("{start}", start).replace("{prefs}", prefs)
    with open(path, "w", encoding="utf-8", newline="\r\n" if osname == "windows" else "\n") as f:
        f.write(text)


def check_macos_minos(exe, plist):
    """実行ファイルの最低の macOS（otool の minos）が Info.plist の LSMinimumSystemVersion より新しければ警告する"""
    m = re.search(r"<key>LSMinimumSystemVersion</key>\s*<string>([0-9.]+)</string>", plist)
    if not m or not shutil.which("otool"):
        return
    out = subprocess.run(["otool", "-l", exe], capture_output=True, text=True).stdout
    found = re.findall(r"^\s*minos\s+([0-9.]+)", out, re.M)
    ver = lambda v: tuple(int(x) for x in v.split("."))
    if found and max(map(ver, found)) > ver(m.group(1)):
        warn(f"mdyomu の minos {max(found, key=ver)} が LSMinimumSystemVersion {m.group(1)} より新しい"
             "（CMAKE_OSX_DEPLOYMENT_TARGET と vcpkg の triplet を見直す）")


# libstdc++ の記号版 → それを載せた GCC（= Debian の libstdc++6 の版）。
# 新しい GCC で作ったときは一覧の最後より後なので、分かる範囲の最大に留める。
GLIBCXX_TO_GCC = {
    "3.4.20": "4.9", "3.4.21": "5", "3.4.22": "6", "3.4.23": "7", "3.4.24": "7.2",
    "3.4.25": "8", "3.4.26": "9", "3.4.27": "10", "3.4.28": "10", "3.4.29": "11",
    "3.4.30": "12", "3.4.31": "13", "3.4.32": "13.2", "3.4.33": "14", "3.4.34": "15",
}


def symbol_versions(exe, prefix):
    """実行ファイルが要る <prefix>_X.Y の版を全部返す（objdump が無ければ空）"""
    tool = shutil.which("objdump") or shutil.which("llvm-objdump")
    if not tool:
        return []
    out = subprocess.run([tool, "-T", exe], capture_output=True, text=True).stdout
    return re.findall(prefix + r"_([0-9]+(?:\.[0-9]+)+)", out)


def linux_depends(exe):
    """実行ファイルを調べて Depends に書く下限を決める。

    control に下限を手書きすると、ビルドした環境と食い違ったまま配ってしまう
    （新しいディストリビューションで作ったものが「古い glibc で動く」と名乗り、
    apt が入れたあと起動で落ちる。逆に下限が高すぎると入れられない）。
    記号の版から実測して書き込めば、どこで作っても正しくなる。
    """
    ver = lambda v: tuple(int(x) for x in v.split("."))
    libc = max(symbol_versions(exe, "GLIBC") or ["2.4"], key=ver)
    deps = [f"libc6 (>= {libc})"]

    cxx = symbol_versions(exe, "GLIBCXX")
    gcc = GLIBCXX_TO_GCC.get(max(cxx, key=ver)) if cxx else None
    deps.append(f"libstdc++6 (>= {gcc})" if gcc else "libstdc++6")
    deps.append("libgcc-s1 (>= 3.0)")
    return ", ".join(deps)


def stage_tree(cache, build, exe, stage, osname, version, kind):
    """配布物の中身を stage に組み立てる（macOS は stage/mdyomu.app）"""
    if os.path.exists(stage):
        shutil.rmtree(stage)
    os.makedirs(stage)
    if osname == "macos":
        app = os.path.join(stage, "mdyomu.app", "Contents")
        os.makedirs(os.path.join(app, "MacOS"))
        shutil.copy2(exe, os.path.join(app, "MacOS", "mdyomu"))
        copy_data(cache, os.path.join(app, "Resources", "data"))
        copy_licenses(cache, build, os.path.join(app, "Resources", "licenses"))
        with open(os.path.join(ROOT, "packaging", "macos", "Info.plist"), encoding="utf-8") as f:
            plist = f.read().replace("{version}", version)
        with open(os.path.join(app, "Info.plist"), "w", encoding="utf-8", newline="\n") as f:
            f.write(plist)
        shutil.copy2(os.path.join(ROOT, "packaging", "icon", "mdyomu.icns"), os.path.join(app, "Resources"))
        check_macos_minos(exe, plist)
        write_readme(os.path.join(stage, "README.txt"), version, osname, kind)
        if shutil.which("codesign"):
            # ad-hoc 署名（arm64 は署名の無いバイナリを動かせない。公証は後）
            subprocess.run(["codesign", "--force", "--deep", "-s", "-", os.path.join(stage, "mdyomu.app")], check=True)
        return
    shutil.copy2(exe, os.path.join(stage, os.path.basename(exe)))
    copy_data(cache, os.path.join(stage, "data"))
    copy_licenses(cache, build, os.path.join(stage, "licenses"))
    if osname == "linux":   # 窓のアイコン（Windows は実行ファイルの資源、macOS は .app の icns）
        shutil.copy2(os.path.join(ROOT, "packaging", "icon", "mdyomu.png"), os.path.join(stage, "data"))
    write_readme(os.path.join(stage, "README.txt"), version, osname, kind)
    if kind == "portable":
        shutil.copy2(os.path.join(ROOT, "packaging", "portable.txt"), os.path.join(stage, "portable.txt"))


# --------------------------------------------------------------------------------------------- 包む

def make_zip(src_dir, out):
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for dirpath, _, files in os.walk(src_dir):
            for name in sorted(files):
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, os.path.dirname(src_dir))
                info = zipfile.ZipInfo.from_file(full, rel)
                info.compress_type = zipfile.ZIP_DEFLATED
                with open(full, "rb") as f:
                    z.writestr(info, f.read())


def portable(cache, build, exe, out_dir, osname, arch, version):
    stem = f"mdyomu-{version}-{osname}-{arch}"
    stage = os.path.join(out_dir, stem)
    stage_tree(cache, build, exe, stage, osname, version, "portable")
    if osname == "linux":
        out = os.path.join(out_dir, stem + ".tar.gz")
        with tarfile.open(out, "w:gz") as t:
            t.add(stage, arcname=stem)
    else:
        out = os.path.join(out_dir, stem + ".zip")
        if os.path.exists(out):
            os.remove(out)
        if osname == "macos" and shutil.which("ditto"):
            # ditto は実行属性・署名の拡張属性を保ったまま zip にする
            subprocess.run(["ditto", "-c", "-k", "--keepParent", stage, out], check=True)
        else:
            make_zip(stage, out)
    return out


def find_iscc():
    iscc = shutil.which("iscc") or shutil.which("ISCC")
    for p in (r"C:\Program Files (x86)\Inno Setup 6\ISCC.exe", r"C:\Program Files\Inno Setup 6\ISCC.exe"):
        if not iscc and os.path.isfile(p):
            iscc = p
    return iscc


def installer_windows(cache, build, exe, out_dir, arch, version):
    if not find_iscc():
        warn("Inno Setup（iscc）が無いのでインストーラを作らない")
        return None
    stage = os.path.join(out_dir, f"mdyomu-{version}-windows-{arch}-setup")
    stage_tree(cache, build, exe, stage, "windows", version, "installer")
    return compile_installer(stage, out_dir, arch, version)


def compile_installer(stage, out_dir, arch, version, sign=False):
    """中身のフォルダを Inno Setup で固める。sign ならアンインストーラとインストーラにも署名する"""
    args = [find_iscc(), "/Q", f"/DAppVersion={version}", f"/DSourceDir={stage}", f"/DOutputDir={out_dir}"]
    if os.path.isfile(os.path.join(stage, "licenses", "LICENSE-mdyomu.txt")):
        args.append("/DHasLicense=1")
    if sign:
        args += ["/DSignWith=ownsign", sign_windows.inno_sign_tool("ownsign")]
    args.append(os.path.join(ROOT, "packaging", "windows", "mdyomu.iss"))
    subprocess.run(args, check=True)
    return os.path.join(out_dir, f"mdyomu-{version}-windows-{arch}-setup.exe")


def programs(folder):
    """フォルダの中の exe / dll（相対の場所。区切りは /）"""
    return sorted(os.path.relpath(os.path.join(d, n), folder).replace(os.sep, "/")
                  for d, _, files in os.walk(folder) for n in files if n.lower().endswith((".exe", ".dll")))


def windows_from_stage(stage_dir, out_dir, arch, version, sign):
    """ビルドの側で組み立てた中身（配置版とインストーラ版のフォルダ）を包む。sign なら署名も付ける"""
    stem = f"mdyomu-{version}-windows-{arch}"
    tree, setup_tree = os.path.join(stage_dir, stem), os.path.join(stage_dir, stem + "-setup")
    for d in (tree, setup_tree):
        if not os.path.isdir(d):
            die(f"{d} が無い（先にビルドの側で package.py を走らせる）")
    if not find_iscc():
        die("Inno Setup（iscc）が無い")
    if programs(tree) != programs(setup_tree):
        die("配置版とインストーラ版で実行ファイルの顔ぶれが違う")
    for name in OWN_BINARIES:
        if name not in programs(tree):
            die(f"{tree} に {name} が無い")
    if sign:
        publisher = sign_windows.need_env("ARTIFACT_SIGNING_PUBLISHER")
        # 他社のものはその署名のまま配る。署名が無いなら、どう扱うかを人が決めるまで止める
        for name in programs(tree):
            if name not in OWN_BINARIES and sign_windows.signature(os.path.join(tree, name))["status"] != "Valid":
                die(f"{name} に有効な署名が無い（自分たちのものなら OWN_BINARIES に足す）")
        for name in OWN_BINARIES:
            # 同じものに 2 度署名しない: 配置版のものに署名し、インストーラ版には写す
            a, b = os.path.join(tree, name), os.path.join(setup_tree, name)
            if not filecmp.cmp(a, b, shallow=False):
                die(f"配置版とインストーラ版の {name} が違う")
            sign_windows.sign(a, publisher)
            shutil.copy2(a, b)
    archive = os.path.join(out_dir, stem + ".zip")
    if os.path.exists(archive):
        os.remove(archive)
    make_zip(tree, archive)
    setup = compile_installer(setup_tree, out_dir, arch, version, sign)
    if sign:
        sign_windows.verify(setup, publisher)
    return [archive, setup]


def is_program(path):
    """実行の属を立ててよいもの（ELF か #! で始まる台本）かどうか"""
    try:
        with open(path, "rb") as f:
            head = f.read(4)
    except OSError:
        return False
    return head.startswith(b"\x7fELF") or head.startswith(b"#!")


def normalize_modes(root):
    """.deb に入れるものの許可属性を揃える（フォルダ 0755・プログラム 0755・ほかは 0644）。

    ビルドのツリーや取ってきた資源は umask 次第で group 書き込み可だったり、ただのテキストに
    実行の属を持っていたりする（例: licenses/sheenbidi.txt）。そのまま包むと dpkg の決まり
    （lintian の non-standard-file-perm / executable-not-elf-or-script）に反するので、
    包む直前に揃える。
    """
    os.chmod(root, 0o755)
    for d, dirs, files in os.walk(root):
        for n in dirs:
            os.chmod(os.path.join(d, n), 0o755)
        for n in files:
            f = os.path.join(d, n)
            if os.path.islink(f):
                continue
            os.chmod(f, 0o755 if is_program(f) else 0o644)


def installer_linux(cache, build, exe, out_dir, arch, version):
    if not shutil.which("dpkg-deb"):
        warn("dpkg-deb が無いので .deb を作らない")
        return None
    debarch = "arm64" if arch == "arm64" else "amd64"
    root = os.path.join(out_dir, f"mdyomu_{version}_{debarch}")
    if os.path.exists(root):
        shutil.rmtree(root)
    stage_tree(cache, build, exe, os.path.join(root, "opt", "mdyomu"), "linux", version, "installer")
    os.makedirs(os.path.join(root, "usr", "bin"))
    os.symlink("/opt/mdyomu/mdyomu", os.path.join(root, "usr", "bin", "mdyomu"))
    apps = os.path.join(root, "usr", "share", "applications")
    os.makedirs(apps)
    shutil.copy2(os.path.join(ROOT, "packaging", "linux", "mdyomu.desktop"), apps)
    icons = os.path.join(root, "usr", "share", "icons", "hicolor", "256x256", "apps")
    os.makedirs(icons)
    shutil.copy2(os.path.join(ROOT, "packaging", "icon", "mdyomu.png"), icons)
    doc = os.path.join(root, "usr", "share", "doc", "mdyomu")
    os.makedirs(doc)
    shutil.copy2(os.path.join(root, "opt", "mdyomu", "licenses", "THIRD-PARTY.txt"), os.path.join(doc, "copyright"))
    os.makedirs(os.path.join(root, "DEBIAN"))
    size_kb = sum(os.path.getsize(os.path.join(d, n)) for d, _, fs in os.walk(root) for n in fs
                  if not os.path.islink(os.path.join(d, n))) // 1024
    with open(os.path.join(ROOT, "packaging", "linux", "control"), encoding="utf-8") as f:
        control = f.read().replace("{version}", version).replace("{arch}", debarch).replace("{size}", str(size_kb))
    control = control.replace("{depends}", linux_depends(exe))
    with open(os.path.join(root, "DEBIAN", "control"), "w", encoding="utf-8", newline="\n") as f:
        f.write(control)
    out = root + ".deb"
    normalize_modes(root)
    subprocess.run(["dpkg-deb", "--root-owner-group", "-Zxz", "--build", root, out], check=True)
    return out


def installer_macos(cache, build, exe, out_dir, arch, version):
    if not shutil.which("hdiutil"):
        warn("hdiutil が無いので .dmg を作らない")
        return None
    stem = f"mdyomu-{version}-macos-{arch}"
    stage = os.path.join(out_dir, stem + "-dmg")
    stage_tree(cache, build, exe, stage, "macos", version, "installer")
    os.symlink("/Applications", os.path.join(stage, "Applications"))
    out = os.path.join(out_dir, stem + ".dmg")
    # hdiutil は「Resource busy」でたまに失敗する（作ったばかりのファイルを Spotlight や XProtect が読んでいる間など）。
    # 間を空けて何度かやり直す
    args = ["hdiutil", "create", "-volname", "mdyomu", "-srcfolder", stage, "-ov", "-format", "UDZO", out]
    attempts = 5
    for i in range(attempts):
        if os.path.exists(out):
            os.remove(out)
        if subprocess.run(args).returncode == 0:
            return out
        if i + 1 == attempts:
            raise subprocess.CalledProcessError(1, args)
        wait = 10 * (i + 1)
        warn(f"hdiutil が失敗した。{wait} 秒待ってやり直す（{i + 2}/{attempts} 回目）")
        time.sleep(wait)
    return out


def main():
    # 日本語の print が Windows の CI（標準出力が cp1252）で UnicodeEncodeError になるので UTF-8 にする
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build", nargs="?", help="ビルドのフォルダ（build/<preset>）")
    ap.add_argument("--out", default=os.path.join(ROOT, "dist"), help="出力先（既定 dist/）")
    ap.add_argument("--version", default=None, help="版（既定は CMakeLists.txt の project VERSION）")
    ap.add_argument("--kind", choices=("all", "portable", "installer"), default="all")
    ap.add_argument("--from-stage", metavar="DIR", help="組み立て済みの中身から Windows の配布物を作る（build は渡さない）")
    ap.add_argument("--sign", action="store_true", help="署名する（--from-stage のとき。tools/sign_windows.py）")
    args = ap.parse_args()
    if bool(args.build) == bool(args.from_stage):
        ap.error("build か --from-stage のどちらか一方を渡す")
    if args.sign and not args.from_stage:
        ap.error("--sign は --from-stage と一緒に使う")

    if args.from_stage:
        out_dir = os.path.abspath(args.out)
        os.makedirs(out_dir, exist_ok=True)
        for m in windows_from_stage(os.path.abspath(args.from_stage), out_dir, "x64",
                                    args.version or project_version(), args.sign):
            print(m)
        return

    build = os.path.abspath(args.build)
    cache = read_cache(build)
    version = args.version or project_version()
    osname, arch = platform_name(cache)
    exe = find_exe(build)
    out_dir = os.path.abspath(args.out)
    os.makedirs(out_dir, exist_ok=True)

    made = []
    if args.kind in ("all", "portable"):
        made.append(portable(cache, build, exe, out_dir, osname, arch, version))
    if args.kind in ("all", "installer"):
        fn = {"windows": installer_windows, "linux": installer_linux, "macos": installer_macos}[osname]
        made.append(fn(cache, build, exe, out_dir, arch, version))
    for m in made:
        if m:
            print(m)


if __name__ == "__main__":
    main()
