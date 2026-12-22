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
# Kit2D owns the window, native entry point, rendering and input.
if(NOT FILEBLAST_KIT2D_SOURCE_DIR)
    set(FILEBLAST_KIT2D_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../kit2d")
endif()
include("${FILEBLAST_KIT2D_SOURCE_DIR}/cmake-modules/Kit2DApplication.cmake")
kit2d_add_application_runtime()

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
else()
    FetchContent_MakeAvailable(kitfs)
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
    KitFS::core
    Threads::Threads
)
fileblast_enable_warnings(fileblast_core)

# -----------------------------------------------------------------------------
# Module 2: fileblast_ui (Kit2D + adaptive TV/Phone app)
# -----------------------------------------------------------------------------
add_library(fileblast_ui STATIC
    src/platform/AppPlatform.cpp
    src/platform/FileLaunch.cpp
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
)
fileblast_enable_warnings(fileblast_ui)

# -----------------------------------------------------------------------------
# Executable / Android Shared Entry: fileblast (libmain.so on Android)
# -----------------------------------------------------------------------------
if(ANDROID)
    add_library(fileblast SHARED app/main.cpp)
    set_target_properties(fileblast PROPERTIES OUTPUT_NAME main)
    target_link_libraries(fileblast PRIVATE fileblast_ui Kit2D::game-runtime log android)
else()
    add_executable(fileblast app/main.cpp)
    target_link_libraries(fileblast PRIVATE fileblast_ui Kit2D::game-runtime)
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
    kit2d_headless_test(fileblast_app_tests)
endif()
