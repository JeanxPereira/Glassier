include(FetchContent)
set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps")

# Pinned to commit hashes. volk and FreeType and HarfBuzz are built (the Glassier library links them); VMA is fetched and not built yet.
FetchContent_Declare(volk
    GIT_REPOSITORY https://github.com/zeux/volk.git
    GIT_TAG        3ca312a4f38baa63d8006b6905abbeeb89c8087d # vulkan-sdk-1.4.350.0
    GIT_SHALLOW    TRUE)
FetchContent_Declare(VulkanMemoryAllocator
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG        0f1a757da579831283413295cc7f3b47eb521c77 # v3.5.0
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  NoBuild)
FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        1da23a3e8119ec5cce4f9388e91b065e20bf06f5 # v2.4.12
    GIT_SHALLOW    TRUE)
FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        37515cf56ba3349656049edbed89ffc6f6466f2d # VER-2-15-0
    GIT_SHALLOW    TRUE)
FetchContent_Declare(harfbuzz
    GIT_REPOSITORY https://github.com/harfbuzz/harfbuzz.git
    GIT_TAG        ed51d202cfd0c29372d3ee056eb0dc715688a410 # 15.2.0
    GIT_SHALLOW    TRUE)
# Apple's LZFSE (CoreUI's CUIUncompressDataWithLZFSE): the compressed payloads of catalog renditions.
FetchContent_Declare(lzfse
    GIT_REPOSITORY https://github.com/lzfse/lzfse.git
    GIT_TAG        e634ca58b4821d9f3d560cdc6df5dec02ffc93fd
    GIT_SHALLOW    TRUE)
# wlroots' protocols, of which wayland-protocols has none like it: the layers of the desktop.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    FetchContent_Declare(WlrProtocols
        GIT_REPOSITORY https://gitlab.freedesktop.org/wlroots/wlr-protocols.git
        GIT_TAG        1106a4a1c57562ddd438c547da4c0d6dc150d624
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  NoBuild)
    FetchContent_MakeAvailable(WlrProtocols)
endif()
# Their options are told here alone: a project that takes Glassier in finds none of them in its cache.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
set(VOLK_INSTALL OFF)
set(LZFSE_BUNDLE_MODE ON)
# Its own tests run its command-line tool, which is not built here.
set(LZFSE_DISABLE_TESTS ON)

# Text stack: static, with none of the optional dependencies (no ICU, glib, zlib, png, bzip2, brotli).
set(BUILD_SHARED_LIBS OFF)
set(FT_DISABLE_ZLIB ON)
set(FT_DISABLE_BZIP2 ON)
set(FT_DISABLE_PNG ON)
set(FT_DISABLE_HARFBUZZ ON)
set(FT_DISABLE_BROTLI ON)
set(HB_HAVE_FREETYPE OFF)
set(HB_HAVE_GLIB OFF)
set(HB_HAVE_ICU OFF)
set(HB_HAVE_GDI OFF)
set(HB_HAVE_DIRECTWRITE OFF)
set(HB_HAVE_CORETEXT OFF)
set(HB_BUILD_UTILS OFF)
set(HB_BUILD_SUBSET OFF)
set(HB_BUILD_RASTER OFF)
set(HB_BUILD_VECTOR OFF)
set(HB_BUILD_GPU OFF)
set(HB_BUILD_TESTS OFF)
set(HB_BUILD_FUZZERS OFF)
set(HB_BUILD_DOCS OFF)
set(SKIP_INSTALL_ALL ON)
set(DOCTEST_NO_INSTALL ON)

FetchContent_MakeAvailable(volk VulkanMemoryAllocator doctest freetype harfbuzz)
# lzfse's own CMakeLists asks for CMake 2.8, which CMake 4 refuses without a floor.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(lzfse)
unset(CMAKE_POLICY_VERSION_MINIMUM)
# lzfse names no include directory and builds a command-line tool beside its library.
target_include_directories(lzfse INTERFACE "$<BUILD_INTERFACE:${lzfse_SOURCE_DIR}/src>")
set_target_properties(lzfse_cli PROPERTIES EXCLUDE_FROM_ALL TRUE)
# In the package none of the text stack's headers are.
foreach(library freetype harfbuzz)
    get_target_property(folders ${library} INTERFACE_INCLUDE_DIRECTORIES)
    list(FILTER folders EXCLUDE REGEX "INSTALL_INTERFACE")
    set_target_properties(${library} PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${folders}")
endforeach()
# In the package volk's header is in a folder of ours, and Vulkan's are the consumer's own.
set_target_properties(volk PROPERTIES INTERFACE_INCLUDE_DIRECTORIES
    "$<BUILD_INTERFACE:${volk_SOURCE_DIR}>;$<BUILD_INTERFACE:${Vulkan_INCLUDE_DIRS}>;$<INSTALL_INTERFACE:include/GlassierThirdParty>")
set_property(TARGET volk APPEND PROPERTY INTERFACE_LINK_LIBRARIES "$<INSTALL_INTERFACE:Vulkan::Headers>")
# Their headers are system headers to our targets, so third-party warnings never meet our -Werror.
set_target_properties(freetype harfbuzz lzfse PROPERTIES SYSTEM TRUE)
# doctest includes <ciso646>, of which libstdc++ warns in C++26.
target_compile_options(doctest INTERFACE "-Wno-#warnings")
