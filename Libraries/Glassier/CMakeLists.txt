file(GLOB GLASSIER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Asset/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/Blur/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/Recipe/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/Filter/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/Glow/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/SdfEffect/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Material/Tint/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Text/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Symbol/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Icon/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Window/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Platform/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Components/*/*.cpp")
# What each system gives has a folder of its own beside what they share, where the device, the windows and the services are.
if(WIN32)
    set(GLASSIER_PLATFORM Windows)
else()
    set(GLASSIER_PLATFORM Linux)
endif()
file(GLOB GLASSIER_PLATFORM_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Platform/${GLASSIER_PLATFORM}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Render/${GLASSIER_PLATFORM}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/Window/${GLASSIER_PLATFORM}/*.cpp")
list(APPEND GLASSIER_SOURCES ${GLASSIER_PLATFORM_SOURCES})

add_library(Glassier STATIC ${GLASSIER_SOURCES})
add_library(Glassier::Glassier ALIAS Glassier)
target_compile_features(Glassier PUBLIC cxx_std_26)
# A header that no program needs lies beside its source, and is included from here.
target_include_directories(Glassier
    PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>" "$<BUILD_INTERFACE:${GLASSIER_SYMBOL_NAMES_INCLUDE}>" "$<INSTALL_INTERFACE:include>"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
add_dependencies(Glassier GlassierSymbolNames)
# The names are the binaries' own, older ones too.
target_compile_definitions(Glassier PRIVATE GLASSIER_OLDER_SYMBOL_NAMES)
if(WIN32)
    target_compile_definitions(Glassier PUBLIC VK_USE_PLATFORM_WIN32_KHR)
    target_link_libraries(Glassier PUBLIC volk PRIVATE d3d11 dxgi dcomp dwmapi windowscodecs mfplat mfuuid propsys user32 ole32 shell32 imm32 icu advapi32 runtimeobject coremessaging gdi32 comdlg32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include("${PROJECT_SOURCE_DIR}/CMake/WaylandProtocols.cmake")
    include(FetchContent)
    FetchContent_GetProperties(WlrProtocols SOURCE_DIR wlrProtocols)
    glassier_wayland(GlassierWayland stable/xdg-shell/xdg-shell stable/viewporter/viewporter stable/tablet/tablet-v2
        staging/fractional-scale/fractional-scale-v1 staging/alpha-modifier/alpha-modifier-v1 staging/cursor-shape/cursor-shape-v1
        unstable/xdg-decoration/xdg-decoration-unstable-v1 unstable/pointer-gestures/pointer-gestures-unstable-v1
        unstable/text-input/text-input-unstable-v3
        staging/ext-idle-notify/ext-idle-notify-v1 staging/ext-image-capture-source/ext-image-capture-source-v1
        staging/ext-image-copy-capture/ext-image-copy-capture-v1 staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1
        "${wlrProtocols}/unstable/wlr-layer-shell-unstable-v1.xml")
    find_package(PkgConfig REQUIRED)
    set(GLASSIER_SYSTEM_MODULES xkbcommon libpng libjpeg libheif icu-uc icu-i18n libsystemd)
    pkg_check_modules(GlassierSystem REQUIRED IMPORTED_TARGET ${GLASSIER_SYSTEM_MODULES})
    target_link_libraries(Glassier PUBLIC volk PRIVATE GlassierWayland PkgConfig::GlassierSystem)
    # A program loads only what it uses.
    target_link_options(Glassier INTERFACE LINKER:--as-needed)
endif()
glassier_target_warnings(Glassier)
# FreeType, HarfBuzz and LZFSE stay private: no public header names their types.
target_link_libraries(Glassier PRIVATE freetype harfbuzz lzfse)

# The kernels: Material/Kernels compiled to SPIR-V and embedded as Glassier::Kernels::<Name><Stage>() (GlassierKernels.h).
glassier_kernels(Glassier SOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Material/Kernels" HEADER GlassierKernels.h NAMESPACE Glassier::Kernels)

# The kit's own words ("..."_localized of GlassierWords/Strings.h); Apple's are read in its bundles.
glassier_strings(Glassier Strings.xcstrings NAMESPACE GlassierWords LIBRARY)
