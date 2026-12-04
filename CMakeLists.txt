cmake_minimum_required(VERSION 3.18)
project(reztop_anticrash LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Source2Mod's SDK is pinned as a git submodule.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/source2mod-sdk/CMakeLists.txt")
    message(FATAL_ERROR
        "Source2Mod SDK submodule is missing. Clone with --recurse-submodules "
        "or run: git submodule update --init --recursive")
endif()

# The SDK is built with the static MSVC runtime on Windows.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

add_subdirectory(vendor/source2mod-sdk)

add_source2mod_plugin(reztop_anticrash
    src/plugin.cpp
)

set_target_properties(reztop_anticrash PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/addons/source2mod/plugins"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/addons/source2mod/plugins"
)
