cmake_minimum_required(VERSION 3.24)
project(fileblast VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(FILEBLAST_BUILD_TESTS "Build FileBlast unit and integration tests" ON)
option(FILEBLAST_FETCH_LIBSMB2 "Fetch libsmb2 via KitFS for full SMB2/SMB3 browsing" ON)
option(FILEBLAST_USE_BUNDLED_SDL3 "Build SDL3 from source instead of find_package" OFF)
set(FILEBLAST_SDL3_SOURCE_DIR "" CACHE PATH "Optional path to local SDL3 checkout")
set(FILEBLAST_KIT2D_SOURCE_DIR "" CACHE PATH "Optional path to local kit2d checkout")
set(FILEBLAST_KITFS_SOURCE_DIR "" CACHE PATH "Optional path to local kitfs checkout")

find_package(Threads REQUIRED)

# -----------------------------------------------------------------------------
# SDL3
# -----------------------------------------------------------------------------
if(ANDROID OR FILEBLAST_USE_BUNDLED_SDL3)
    if(NOT TARGET SDL3::SDL3)
        if(FILEBLAST_SDL3_SOURCE_DIR AND EXISTS "${FILEBLAST_SDL3_SOURCE_DIR}/CMakeLists.txt")
            set(_fb_sdl3_dir "${FILEBLAST_SDL3_SOURCE_DIR}")
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fishing-arcade/.deps/SDL3-3.2.12/CMakeLists.txt")
            set(_fb_sdl3_dir "${CMAKE_CURRENT_SOURCE_DIR}/../fishing-arcade/.deps/SDL3-3.2.12")
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../drive-or-hyde/.deps/verified/9734f308e130c64a2b4df6bca5884c5aca577ee6c7c77ab3379474ea85e51f96/SDL3-3.2.12/CMakeLists.txt")
            set(_fb_sdl3_dir "${CMAKE_CURRENT_SOURCE_DIR}/../drive-or-hyde/.deps/verified/9734f308e130c64a2b4df6bca5884c5aca577ee6c7c77ab3379474ea85e51f96/SDL3-3.2.12")
        else()
            include(FetchContent)
            FetchContent_Declare(
                SDL3
                URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.12/SDL3-3.2.12.tar.gz
                URL_HASH SHA256=9734f308e130c64a2b4df6bca5884c5aca577ee6c7c77ab3379474ea85e51f96
            )
            set(SDL_SHARED ON CACHE BOOL "" FORCE)
            set(SDL_STATIC OFF CACHE BOOL "" FORCE)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
            set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
            FetchContent_MakeAvailable(SDL3)
        endif()

        if(DEFINED _fb_sdl3_dir)
            set(_fb_saved_shared "${BUILD_SHARED_LIBS}")
            set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
            set(SDL_SHARED ON CACHE BOOL "" FORCE)
            set(SDL_STATIC OFF CACHE BOOL "" FORCE)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
            set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
            add_subdirectory("${_fb_sdl3_dir}" "${CMAKE_CURRENT_BINARY_DIR}/sdl3-build" EXCLUDE_FROM_ALL)
            if(_fb_saved_shared)
                set(BUILD_SHARED_LIBS "${_fb_saved_shared}" CACHE BOOL "" FORCE)
            else()
                set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
            endif()
        endif()
    endif()
else()
    find_package(SDL3 3.2.12 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(SDL3_PC QUIET IMPORTED_TARGET sdl3)
            if(SDL3_PC_FOUND)
                add_library(SDL3::SDL3 ALIAS PkgConfig::SDL3_PC)
            endif()
        endif()
    endif()
endif()
if(NOT TARGET SDL3::SDL3)
    message(FATAL_ERROR "SDL3 not found. Install SDL3 (e.g. brew install sdl3) or provide SDL3_DIR.")
endif()

# -----------------------------------------------------------------------------
# kit2d (v0.7, external backend bridged over SDL3)
# -----------------------------------------------------------------------------
set(KIT2D_BACKEND "external" CACHE STRING "Use FileBlast SDL3 external backend for kit2d" FORCE)
if(ANDROID)
    set(KIT2D_BUILD_TEXT ON CACHE BOOL "Use smooth KitFS browser fonts" FORCE)
else()
    find_package(SDL3_ttf 3.2 CONFIG QUIET)
    if(TARGET SDL3_ttf::SDL3_ttf)
        set(KIT2D_BUILD_TEXT ON CACHE BOOL "Use smooth KitFS browser fonts" FORCE)
    endif()
endif()
set(KIT2D_ASYNC_ASSETS OFF CACHE BOOL "Disable kit2d async asset worker threads" FORCE)
set(KIT2D_BUILD_EXAMPLE OFF CACHE BOOL "Disable kit2d example" FORCE)
set(KIT2D_BUILD_ATLAS OFF CACHE BOOL "Disable kit2d atlas CLI" FORCE)
set(KIT2D_BUILD_COLLISION_EDITOR OFF CACHE BOOL "Disable kit2d collision editor" FORCE)

set(_fb_saved_build_testing "${BUILD_TESTING}")
set(BUILD_TESTING OFF CACHE BOOL "Temporarily disable subproject tests" FORCE)

if(FILEBLAST_KIT2D_SOURCE_DIR AND EXISTS "${FILEBLAST_KIT2D_SOURCE_DIR}/CMakeLists.txt")
    set(_fb_kit2d_dir "${FILEBLAST_KIT2D_SOURCE_DIR}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../kit2d/CMakeLists.txt")
    set(_fb_kit2d_dir "${CMAKE_CURRENT_SOURCE_DIR}/../kit2d")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../retroblast/third_party/kit2d/CMakeLists.txt")
    set(_fb_kit2d_dir "${CMAKE_CURRENT_SOURCE_DIR}/../retroblast/third_party/kit2d")
else()
    include(FetchContent)
    FetchContent_Declare(
        kit2d
        GIT_REPOSITORY https://github.com/deianvn/kit2d.git
        GIT_TAG v0.7
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(kit2d)
endif()

if(DEFINED _fb_kit2d_dir)
    add_subdirectory("${_fb_kit2d_dir}" "${CMAKE_CURRENT_BINARY_DIR}/kit2d-build" EXCLUDE_FROM_ALL)
endif()

set(BUILD_TESTING "${_fb_saved_build_testing}" CACHE BOOL "Restore BUILD_TESTING" FORCE)

# -----------------------------------------------------------------------------
# KitFS (Local, SMB/SMBS, WebDAV/WebDAVS, FTP/FTPS + adaptive TV & Phone UI)
# -----------------------------------------------------------------------------
if(FILEBLAST_KITFS_SOURCE_DIR AND EXISTS "${FILEBLAST_KITFS_SOURCE_DIR}/CMakeLists.txt")
    set(_fb_kitfs_dir "${FILEBLAST_KITFS_SOURCE_DIR}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../kitfs/CMakeLists.txt")
    set(_fb_kitfs_dir "${CMAKE_CURRENT_SOURCE_DIR}/../kitfs")
else()
    include(FetchContent)
    FetchContent_Declare(
        kitfs
        GIT_REPOSITORY https://github.com/deianvn/kitfs.git
        GIT_TAG main
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(kitfs)
endif()

if(NOT KITFS_LIBSMB2_SOURCE_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../retroblast/build/_deps/libsmb2-src/CMakeLists.txt")
        set(KITFS_LIBSMB2_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../retroblast/build/_deps/libsmb2-src"
            CACHE PATH "Reused local libsmb2 checkout" FORCE)
    endif()
endif()

set(KITFS_BUILD_UI ON CACHE BOOL "Build KitFS kit2d UI" FORCE)
set(KITFS_BUILD_DEMO OFF CACHE BOOL "Disable KitFS demo" FORCE)
set(KITFS_BUILD_TESTS OFF CACHE BOOL "Disable KitFS tests" FORCE)
set(KITFS_INSTALL OFF CACHE BOOL "Disable KitFS install rules" FORCE)
set(KITFS_ENABLE_LIBSMB2 ON CACHE BOOL "Enable SMB2/SMB3 support" FORCE)
set(KITFS_FETCH_LIBSMB2 ${FILEBLAST_FETCH_LIBSMB2} CACHE BOOL "Fetch libsmb2 if missing" FORCE)
if(DEFINED _fb_kitfs_dir)
    add_subdirectory("${_fb_kitfs_dir}" "${CMAKE_CURRENT_BINARY_DIR}/kitfs-build" EXCLUDE_FROM_ALL)
endif()

function(fileblast_enable_warnings target)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    endif()
endfunction()

# -----------------------------------------------------------------------------
# Module 1: fileblast_core (persistent config + protocol-agnostic file preview)
# -----------------------------------------------------------------------------
add_library(fileblast_core STATIC
    src/core/FileBlastConfig.cpp
    src/core/FilePreview.cpp
    src/core/LocalHttpStreamServer.cpp
)
target_include_directories(fileblast_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(fileblast_core PUBLIC
    KitFS::kitfs
    Threads::Threads
)
fileblast_enable_warnings(fileblast_core)

# -----------------------------------------------------------------------------
# Module 2: fileblast_ui (SDL3 + kit2d external backend + adaptive TV/Phone app)
# -----------------------------------------------------------------------------
add_library(fileblast_ui STATIC
    src/platform/Kit2dSdlBackend.cpp
    src/platform/SdlPlatform.cpp
    src/ui/BitmapFont.cpp
    src/ui/FileBlastApp.cpp
)
target_include_directories(fileblast_ui PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
if(WIN32)
    target_link_libraries(fileblast_ui PRIVATE shell32)
endif()
target_link_libraries(fileblast_ui PUBLIC
    fileblast_core
    KitFS::ui
    Kit2D::scene
    SDL3::SDL3
)
fileblast_enable_warnings(fileblast_ui)

# -----------------------------------------------------------------------------
# Executable / Android Shared Entry: fileblast (libmain.so on Android)
# -----------------------------------------------------------------------------
if(ANDROID)
    add_library(fileblast SHARED app/main.cpp)
    set_target_properties(fileblast PROPERTIES OUTPUT_NAME main)
    target_link_libraries(fileblast PRIVATE fileblast_ui SDL3::SDL3 log android)
else()
    add_executable(fileblast app/main.cpp)
    target_link_libraries(fileblast PRIVATE fileblast_ui SDL3::SDL3)
endif()
fileblast_enable_warnings(fileblast)

# -----------------------------------------------------------------------------
# Tests
# -----------------------------------------------------------------------------
if(FILEBLAST_BUILD_TESTS AND NOT ANDROID)
    enable_testing()

    function(fileblast_add_test target source)
        add_executable(${target} ${source})
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        fileblast_enable_warnings(${target})
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    fileblast_add_test(fileblast_core_tests tests/ConfigAndPreviewTests.cpp)
    target_link_libraries(fileblast_core_tests PRIVATE fileblast_core)

    fileblast_add_test(fileblast_app_tests tests/AppIntegrationTests.cpp)
    target_link_libraries(fileblast_app_tests PRIVATE fileblast_ui)
    if(APPLE OR UNIX)
        set_tests_properties(fileblast_app_tests PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
        )
    endif()
endif()
