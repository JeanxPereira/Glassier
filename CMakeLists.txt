cmake_minimum_required(VERSION 3.28)

# Refuse MSVC before anything else is probed.
if(CMAKE_CXX_COMPILER MATCHES "[/\]cl(\.exe)?$" OR CMAKE_GENERATOR MATCHES "Visual Studio")
    message(FATAL_ERROR "MSVC is refused: Glassier builds with Clang only (use a preset from CMakePresets.json).")
endif()

project(Glassier VERSION 0.1.0 LANGUAGES CXX)

if(MSVC OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "Clang is required, found ${CMAKE_CXX_COMPILER_ID}: use a preset from CMakePresets.json.")
endif()

# wayland-scanner writes C.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    enable_language(C)
endif()

find_package(Vulkan QUIET)
if(NOT Vulkan_FOUND)
    message(FATAL_ERROR "The Vulkan SDK is missing: install it and set VULKAN_SDK (https://vulkan.lunarg.com/).")
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No source is a module: looking in each for what it imports is half of the steps of a build.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(WIN32)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

function(glassier_target_warnings target)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
endfunction()

# The programs a person opens go to one folder, in Release, whatever project builds them; empty, each stays in its build tree.
set(GLASSIER_PROGRAMS_DIR "" CACHE PATH "Where the Release programs are put")
set(GLASSIER_MAP "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Shard/Maps/26B131.shard" CACHE FILEPATH "The release of macOS the programs take their files from")
# What a program over Glassier is built with, from this tree and from the package alike.
include(CMake/GlassierAssets.cmake)
include(CMake/GlassierKernels.cmake)
include(CMake/GlassierProgram.cmake)
include(CMake/GlassierStrings.cmake)

# A program that asks for the package (find_package(Glassier)) is given this tree when it is built with it.
file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/GlassierConfig.cmake" "")
file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/GlassierConfigVersion.cmake" "set(PACKAGE_VERSION ${PROJECT_VERSION})\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n")

if(PROJECT_IS_TOP_LEVEL)
    enable_testing()
endif()
add_subdirectory(Libraries/ThirdParty)
add_subdirectory(Tools/SymbolNames)
add_subdirectory(Tools/Strings)
add_subdirectory(Libraries/Glassier)
add_subdirectory(Libraries/Shard)
add_subdirectory(Tools/Shard)
add_subdirectory(Libraries/GlassierApp)
# Another project that takes this one in (add_subdirectory) gets the libraries alone.
if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(Apps)
    add_subdirectory(Tools/ReLint)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Docs/Generated/Examples.cpp")
        add_subdirectory(Docs/Examples)
    endif()
    add_subdirectory(Tools/ExtractApple)
    add_subdirectory(Tests)
endif()
option(GLASSIER_INSTALL "The kit can be installed as a package" ${PROJECT_IS_TOP_LEVEL})
if(GLASSIER_INSTALL)
    include(CMake/GlassierInstall.cmake)
endif()
