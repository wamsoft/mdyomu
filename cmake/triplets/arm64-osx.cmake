# vcpkg の arm64-osx に、配布物の最低の macOS（packaging/macos/Info.plist の LSMinimumSystemVersion）を足したもの。
# 指定しないと vcpkg のライブラリはビルドした Mac の版向けになり、それより古い macOS で起動できない
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 11.0)
