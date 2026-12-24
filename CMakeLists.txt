cmake_minimum_required(VERSION 3.24)

# mdyomu — jtypeset で Markdown を組んで読むデスクトップ用ビューワー
#
# 依存のソース（jtypeset / glyphware / kzpocket / PocketJS）は「ローカルの checkout があればそれ、無ければ GitHub」。
# 場所は TYPESET_DIR / GLYPHWARE_DIR / KZPOCKET_DIR / POCKETJS_DIR（既定はこのリポジトリの隣）。
# GitHub から取るときの版はコミットに固定（cmake/pins.cmake。上げるのは make pin）。
# ほかの依存（FreeType・HarfBuzz・md4c・SDL3 など）は vcpkg（vcpkg.json）。

add_compile_options("$<$<AND:$<C_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:C>>:/utf-8>")
add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")
add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/Zc:__cplusplus>")

# MSVC の /showIncludes を英語に（Ninja のヘッダ依存の記録漏れ対策。cmake/msvc_english_output.cmake）
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/msvc_english_output.cmake)

if(NOT CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT} AND EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "vcpkg toolchain")
endif()

project(mdyomu VERSION 0.2.0 LANGUAGES C CXX)
mdyomu_msvc_english_output()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

include(cmake/pins.cmake)
# *_REV は空なら cmake/pins.cmake の固定の版。試しに別の版で作るときだけ -D で渡す（リリースでは渡さない）
set(TYPESET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../typeset" CACHE PATH "jtypeset source (fetched from GitHub if missing)")
set(MDYOMU_TYPESET_REV "" CACHE STRING "wamsoft/jtypeset git revision when fetched (empty: cmake/pins.cmake)")
set(GLYPHWARE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../glyphware" CACHE PATH "glyphware source (fetched from GitHub if missing)")
set(MDYOMU_GLYPHWARE_REV "" CACHE STRING "wamsoft/glyphware git revision when fetched (empty: cmake/pins.cmake)")
set(KZPOCKET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../kzpocket" CACHE PATH "kzpocket source (fetched from GitHub if missing)")
set(MDYOMU_KZPOCKET_REV "" CACHE STRING "wamsoft/kzpocket git revision when fetched (empty: cmake/pins.cmake)")
set(MDYOMU_POCKET_SDK_DIR "" CACHE PATH "Prebuilt PocketJS C SDK directory (empty: build it from POCKETJS_DIR)")
set(POCKETJS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pocketjs" CACHE PATH "PocketJS source (fetched from GitHub if missing)")
set(MDYOMU_POCKETJS_REV "" CACHE STRING "wamsoft/pocketjs git revision when fetched (empty: cmake/pins.cmake)")
foreach(_dep TYPESET GLYPHWARE KZPOCKET POCKETJS)
    if(NOT MDYOMU_${_dep}_REV)
        set(MDYOMU_${_dep}_REV "${MDYOMU_PIN_${_dep}}")
    endif()
endforeach()

# コミットの hash は浅い clone で取れない（git が浅く取れるのは枝やタグの名前だけ）ので、そのときは全部取る
function(mdyomu_shallow tag out)
    if(tag MATCHES "^[0-9a-f]+$")
        set(${out} FALSE PARENT_SCOPE)
    else()
        set(${out} TRUE PARENT_SCOPE)
    endif()
endfunction()

# 隣の checkout の HEAD が固定の版と違えば警告する（依存を進めたのに cmake/pins.cmake を上げ忘れると、
# リリースは古い版で作られてしまう）。checkout が git でなければ何もしない
function(mdyomu_check_pin name dir tag)
    find_package(Git QUIET)
    if(NOT GIT_FOUND OR NOT tag MATCHES "^[0-9a-f]+$")
        return()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse HEAD
        OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE r)
    if(r EQUAL 0 AND NOT head STREQUAL tag)
        message(WARNING "mdyomu: ${name} の checkout（${dir}）は ${head} で、固定の版 ${tag}（cmake/pins.cmake）と違う。"
            "この版で確かめ終えたら、push してから make pin で固定を上げてコミットする")
    endif()
endfunction()

# ローカルの checkout があれば add_subdirectory、無ければ GitHub から FetchContent
function(mdyomu_add_source name dir repo tag)
    if(EXISTS "${dir}/CMakeLists.txt")
        message(STATUS "mdyomu: ${name} from ${dir}")
        mdyomu_check_pin(${name} "${dir}" "${tag}")
        add_subdirectory("${dir}" "${CMAKE_BINARY_DIR}/_local/${name}")
    else()
        message(STATUS "mdyomu: ${name} not found at ${dir}, fetching ${repo}@${tag}")
        mdyomu_shallow("${tag}" shallow)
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
mdyomu_add_source(glyphware "${GLYPHWARE_DIR}" https://github.com/wamsoft/glyphware.git ${MDYOMU_GLYPHWARE_REV})

#------------------------------------------------------------------------------
# jtypeset（組版と Markdown 変換 typeset_md）
#------------------------------------------------------------------------------
set(TYPESET_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(TYPESET_BUILD_VIEWER OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TYPESET_BUILD_PYTHON OFF CACHE BOOL "" FORCE)
mdyomu_add_source(typeset "${TYPESET_DIR}" https://github.com/wamsoft/jtypeset.git ${MDYOMU_TYPESET_REV})

#------------------------------------------------------------------------------
# PocketJS（UI）と kzpocket（組み込みの共通部）
#------------------------------------------------------------------------------
if(EXISTS "${POCKETJS_DIR}/tools/pocket.ts")
    mdyomu_check_pin(pocketjs "${POCKETJS_DIR}" "${MDYOMU_POCKETJS_REV}")   # UI のコンパイラと SDK の元
endif()
# PocketJS の C SDK は kzpocket が用意する（渡したもの → ビルドフォルダの pocket-sdk → PocketJS のソースから作る）
set(KZPOCKET_SDK_DIR "${MDYOMU_POCKET_SDK_DIR}" CACHE PATH "" FORCE)
set(KZPOCKET_POCKETJS_REV "${MDYOMU_POCKETJS_REV}")
mdyomu_add_source(kzpocket "${KZPOCKET_DIR}" https://github.com/wamsoft/kzpocket.git ${MDYOMU_KZPOCKET_REV})
if(NOT TARGET kzpocket_glyphware)
    message(FATAL_ERROR "kzpocket_glyphware was not built (glyphware target missing)")
endif()

unset(BUILD_SHARED_LIBS)

find_package(SDL3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

#------------------------------------------------------------------------------
# mdyomu
#------------------------------------------------------------------------------
add_executable(mdyomu WIN32   # Windows は GUI サブシステム（コンソール窓を出さない。出力は main.cpp で親のコンソールへ繋ぐ）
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
target_link_libraries(mdyomu PRIVATE typeset_md kzpocket_sdl kzpocket_glyphware SDL3::SDL3 nlohmann_json::nlohmann_json)
if(MSVC)
    target_compile_options(mdyomu PRIVATE /W3 /permissive-)
    target_link_options(mdyomu PRIVATE /STACK:8388608)   # UI の入れ子が深いと JS がスタックを多く使う。既定の 1 MB を macOS / Linux と同じ 8 MB に
else()
    target_compile_options(mdyomu PRIVATE -Wall -Wextra)
endif()
