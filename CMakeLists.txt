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
set(FILEBLAST_KIT2D_SOURCE_DIR "" CACHE PATH "Optional path to local kit2d checkout")
set(FILEBLAST_KITFS_SOURCE_DIR "" CACHE PATH "Optional path to local kitfs checkout")

find_package(Threads REQUIRED)

# -----------------------------------------------------------------------------
# SDL3
# -----------------------------------------------------------------------------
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
if(NOT TARGET SDL3::SDL3)
    message(FATAL_ERROR "SDL3 not found. Install SDL3 (e.g. brew install sdl3) or provide SDL3_DIR.")
endif()

# -----------------------------------------------------------------------------
# kit2d (v0.7, external backend bridged over SDL3)
# -----------------------------------------------------------------------------
set(KIT2D_BACKEND "external" CACHE STRING "Use FileBlast SDL3 external backend for kit2d" FORCE)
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
target_link_libraries(fileblast_ui PUBLIC
    fileblast_core
    KitFS::ui
    Kit2D::scene
    SDL3::SDL3
)
fileblast_enable_warnings(fileblast_ui)

# -----------------------------------------------------------------------------
# Executable: fileblast
# -----------------------------------------------------------------------------
add_executable(fileblast app/main.cpp)
target_link_libraries(fileblast PRIVATE fileblast_ui SDL3::SDL3)
fileblast_enable_warnings(fileblast)

# -----------------------------------------------------------------------------
# Tests
# -----------------------------------------------------------------------------
if(FILEBLAST_BUILD_TESTS)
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
