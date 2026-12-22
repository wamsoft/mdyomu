SHELL = /bin/bash

# ローカルの設定（依存の checkout の場所など。コミットしない）
-include local.mk

ifeq ($(VCPKG_ROOT),)
# deb / deb-image はコンテナの中の vcpkg を使うので、手元の VCPKG_ROOT は要らない
ifeq ($(filter fontdata ui deb deb-image,$(MAKECMDGOALS)),)
$(error Variables VCPKG_ROOT not set correctly.)
endif
endif

ifeq ($(OS),Windows_NT)
	PRESET?=x64-windows
else
	UNAME_S := $(shell uname -s)
	UNAME_M := $(shell uname -m)
	ifeq ($(UNAME_S),Linux)
		ifeq ($(UNAME_M),aarch64)
			PRESET?=arm64-linux
		else
			PRESET?=x64-linux
		endif
	else ifeq ($(UNAME_S),Darwin)
		ifeq ($(UNAME_M),arm64)
			PRESET?=arm64-osx
		else
			PRESET?=x64-osx
		endif
	endif
endif

BUILD_TYPE?=Release
BUILD_PATH=build/$(PRESET)

# 依存の checkout（空なら既定: このリポジトリの隣、無ければ GitHub から取る）
CMAKEOPT?=
ifneq ($(TYPESET_DIR),)
CMAKEOPT+=-DTYPESET_DIR=$(TYPESET_DIR)
endif
ifneq ($(GLYPHWARE_DIR),)
CMAKEOPT+=-DGLYPHWARE_DIR=$(GLYPHWARE_DIR)
endif
ifneq ($(KZPOCKET_DIR),)
CMAKEOPT+=-DKZPOCKET_DIR=$(KZPOCKET_DIR)
endif
ifneq ($(POCKETJS_DIR),)
CMAKEOPT+=-DPOCKETJS_DIR=$(POCKETJS_DIR)
endif
ifneq ($(POCKET_SDK_DIR),)
CMAKEOPT+=-DMDYOMU_POCKET_SDK_DIR=$(POCKET_SDK_DIR)
endif

.PHONY: all prebuild build clean run fontdata ui package pin

all: build

prebuild:
	cmake --preset $(PRESET) $(CMAKEOPT)

build:
	cmake --build $(BUILD_PATH) --config $(BUILD_TYPE)

clean:
	cmake --build $(BUILD_PATH) --config $(BUILD_TYPE) --target clean

run:
	$(BUILD_PATH)/$(BUILD_TYPE)/mdyomu $(ARGS)

# 本文・UI のフォント（Noto）を data/ に取る
fontdata:
	python3 data/download_fonts.py

# UI（ui/）を data/mdyomu.pkb にする（PocketJS の checkout は POCKETJS_DIR、既定は隣の ../pocketjs）
ui:
	KZPOCKET_DIR=$(KZPOCKET_DIR) sh tools/build_ui.sh $(POCKETJS_DIR)

# 配布物（配置版とインストーラ版。dist/ に。README の「配布」）。先に make fontdata と make build
package:
	python3 tools/package.py $(BUILD_PATH)

# Linux の配布物を古い glibc 向けに作る（README の「Linux の配布物と glibc」）。
# 手元のディストリビューションに関係なく、Debian 11 / glibc 2.31 のコンテナで作る。
# 先に make deb-image（初回のみ）。成果物は dist-sniper/。
deb-image:
	docker build -t mdyomu-build packaging/linux

deb:
	sh packaging/linux/build-in-container.sh

# GitHub から取るときの依存の版（cmake/pins.cmake）を上げる。隣の checkout があればその HEAD（push 済みであること）、
# 無ければ GitHub の枝の先。DEPS="typeset kzpocket" で一部だけ、DEPS="typeset=<hash>" で任意のコミット。
# 依存を進めて mdyomu で確かめたら、これで上げてコミットする（リリースはこの値で作る）
pin:
	python3 tools/pin_deps.py $(DEPS)
