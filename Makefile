SHELL = /bin/bash

# ローカルの設定（依存の checkout の場所など。コミットしない）
-include local.mk

ifeq ($(VCPKG_ROOT),)
ifeq ($(filter fontdata ui,$(MAKECMDGOALS)),)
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

.PHONY: all prebuild build clean run fontdata ui package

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
	sh tools/build_ui.sh $(POCKETJS_DIR)

# 配布物（dist/mdyomu-<版>-<OS>-<arch>.zip / .tar.gz。macOS は mdyomu.app）。先に make fontdata と make build
package:
	python3 tools/package.py $(BUILD_PATH)
