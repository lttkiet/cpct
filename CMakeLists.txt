cmake_minimum_required(VERSION 3.20)
project(cpct VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ----------------------------------------------------------------------
# Options
# ----------------------------------------------------------------------
option(BUILD_CLI "Build the CLI tool" ON)
option(BUILD_TESTS "Build unit tests" ON)
option(BUILD_EXAMPLES "Build examples" OFF)

# ----------------------------------------------------------------------
# Dependencies  (vcpkg supplies FindXXX.cmake for all of these)
# ----------------------------------------------------------------------
find_package(minizip-ng REQUIRED)
find_package(LibArchive REQUIRED)
find_package(zstd REQUIRED)
find_package(BZip2 REQUIRED)
find_package(LibLZMA REQUIRED)
find_package(fmt REQUIRED)
find_package(cxxopts REQUIRED)

# 7z backend uses LibArchive::LibArchive (required above)

# ----------------------------------------------------------------------
# Library  — libcompress
# ----------------------------------------------------------------------
add_library(libcompress STATIC
  libcompress/src/factory.cpp
  libcompress/src/format_detection.cpp
  libcompress/src/zip_archive.cpp
  libcompress/src/tar_archive.cpp
  libcompress/src/gzip_archive.cpp
  libcompress/src/bzip2_archive.cpp
  libcompress/src/xz_archive.cpp
  libcompress/src/zstd_archive.cpp
  libcompress/src/sevenz_archive.cpp
  libcompress/src/rar_archive.cpp
  libcompress/src/multipart.cpp
)

target_compile_definitions(libcompress PRIVATE _CRT_SECURE_NO_WARNINGS)

target_include_directories(libcompress
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libcompress/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(libcompress
  PUBLIC
    MINIZIP::minizip-ng
    LibArchive::LibArchive
    zstd::libzstd
    BZip2::BZip2
    LibLZMA::LibLZMA
    fmt::fmt
)

# ----------------------------------------------------------------------
# CLI
# ----------------------------------------------------------------------
if(BUILD_CLI)
  add_subdirectory(cli)
endif()

# ----------------------------------------------------------------------
# Tests
# ----------------------------------------------------------------------
if(BUILD_TESTS)
  enable_testing()
  find_package(GTest REQUIRED)
  add_subdirectory(tests)
endif()

# ----------------------------------------------------------------------
# Examples
# ----------------------------------------------------------------------
if(BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

# ----------------------------------------------------------------------
# Install
# ----------------------------------------------------------------------
include(GNUInstallDirs)

if(BUILD_CLI)
  install(TARGETS cpct RUNTIME DESTINATION bin)
endif()
