cmake_minimum_required(VERSION 3.24)

# mdyomu — jtypeset で Markdown を組んで読むデスクトップ用ビューワー
#
# 依存のソース（jtypeset / glyphware / kzpocket / PocketJS）は「ローカルの checkout があればそれ、無ければ GitHub」。
# 場所は TYPESET_DIR / GLYPHWARE_DIR / KZPOCKET_DIR / POCKETJS_DIR（既定はこのリポジトリの隣）。
# ほかの依存（FreeType・HarfBuzz・md4c・SDL3 など）は vcpkg（vcpkg.json）。

add_compile_options("$<$<AND:$<C_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:C>>:/utf-8>")
add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")
add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:__cplusplus>")

# MSVC の /showIncludes を英語に（Ninja のヘッダ依存の記録漏れ対策。cmake/msvc_english_output.cmake）
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/msvc_english_output.cmake)

if(NOT CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT} AND EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "vcpkg toolchain")
endif()

project(mdyomu VERSION 0.1.0 LANGUAGES C CXX)
mdyomu_msvc_english_output()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

set(TYPESET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../typeset" CACHE PATH "jtypeset source (fetched from GitHub if missing)")
# jtypeset はコミットに固定する（リリースを作り直しても同じものができるように。上げるときは make pin-typeset）。
# 隣に checkout（TYPESET_DIR）があればそちらを使うので、開発中はこの値に縛られない
set(MDYOMU_TYPESET_TAG "7ef6a963434c2282d3770b1f5236a92cfe280904" CACHE STRING "wamsoft/jtypeset git revision when fetched")
set(GLYPHWARE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../glyphware" CACHE PATH "glyphware source (fetched from GitHub if missing)")
set(MDYOMU_GLYPHWARE_TAG "master" CACHE STRING "wamsoft/glyphware git revision when fetched")
set(KZPOCKET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../kzpocket" CACHE PATH "kzpocket source (fetched from GitHub if missing)")
set(MDYOMU_KZPOCKET_TAG "main" CACHE STRING "wamsoft/kzpocket git revision when fetched")
set(MDYOMU_POCKET_SDK_DIR "" CACHE PATH "Prebuilt PocketJS C SDK directory (empty: build it from POCKETJS_DIR)")
set(POCKETJS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pocketjs" CACHE PATH "PocketJS source (fetched from GitHub if missing)")
set(MDYOMU_POCKETJS_TAG "krkrz-text-provider" CACHE STRING "wamsoft/pocketjs git revision when fetched")

# ローカルの checkout があれば add_subdirectory、無ければ GitHub から FetchContent
function(mdyomu_add_source name dir repo tag)
    if(EXISTS "${dir}/CMakeLists.txt")
        message(STATUS "mdyomu: ${name} from ${dir}")
        add_subdirectory("${dir}" "${CMAKE_BINARY_DIR}/_local/${name}")
    else()
        message(STATUS "mdyomu: ${name} not found at ${dir}, fetching ${repo}@${tag}")
        # コミットの hash は浅い clone で取れない（git が枝やタグの名前しか浅く取れない）ので、そのときは全部取る
        if(tag MATCHES "^[0-9a-f]+$")
            set(shallow FALSE)
        else()
            set(shallow TRUE)
        endif()
        FetchContent_Declare(${name} GIT_REPOSITORY ${repo} GIT_TAG ${tag} GIT_SHALLOW ${shallow})
        FetchContent_MakeAvailable(${name})
    endif()
endfunction()

# SDL3 が BUILD_SHARED_LIBS をキャッシュに残すことがあるので、依存は静的ライブラリで作る
set(BUILD_SHARED_LIBS OFF)

#------------------------------------------------------------------------------
# glyphware（jtypeset と kzpocket で共有するフォントエンジン。先に作っておくと両方がこれを使う）
#------------------------------------------------------------------------------
set(GLYPHWARE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLYPHWARE_INSTALL OFF CACHE BOOL "" FORCE)
mdyomu_add_source(glyphware "${GLYPHWARE_DIR}" https://github.com/wamsoft/glyphware.git ${MDYOMU_GLYPHWARE_TAG})

#------------------------------------------------------------------------------
# jtypeset（組版と Markdown 変換 typeset_md）
#------------------------------------------------------------------------------
set(TYPESET_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(TYPESET_BUILD_VIEWER OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_PYTHON OFF CACHE BOOL "" FORCE)
mdyomu_add_source(typeset "${TYPESET_DIR}" https://github.com/wamsoft/jtypeset.git ${MDYOMU_TYPESET_TAG})

#------------------------------------------------------------------------------
# PocketJS（UI）と kzpocket（組み込みの共通部）
#------------------------------------------------------------------------------
include(cmake/pocket_sdk.cmake)
set(KZPOCKET_SDK_DIR "${MDYOMU_POCKET_SDK_RESOLVED}" CACHE PATH "" FORCE)
mdyomu_add_source(kzpocket "${KZPOCKET_DIR}" https://github.com/wamsoft/kzpocket.git ${MDYOMU_KZPOCKET_TAG})
if(NOT TARGET kzpocket_glyphware)
    message(FATAL_ERROR "kzpocket_glyphware was not built (glyphware target missing)")
endif()

unset(BUILD_SHARED_LIBS)

find_package(SDL3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

#------------------------------------------------------------------------------
# mdyomu
#------------------------------------------------------------------------------
add_executable(mdyomu
    src/main.cpp
    src/app.cpp
    src/document.cpp
    src/library.cpp
    src/marks.cpp
    src/sdl_mesh2d.cpp
    src/ui_layer.cpp)
if(WIN32)
    target_sources(mdyomu PRIVATE src/mdyomu.rc)   # アイコン（packaging/icon。tools/make_icons.py）
endif()
target_include_directories(mdyomu PRIVATE src host/export)
target_compile_definitions(mdyomu PRIVATE MDYOMU_VERSION="${PROJECT_VERSION}")
target_link_libraries(mdyomu PRIVATE typeset_md kzpocket_glyphware SDL3::SDL3 nlohmann_json::nlohmann_json)
if(MSVC)
    target_compile_options(mdyomu PRIVATE /W3 /permissive-)
else()
    target_compile_options(mdyomu PRIVATE -Wall -Wextra)
endif()
