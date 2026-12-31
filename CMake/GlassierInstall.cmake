# The package (cmake --install): the kit, what a program is built with, and the program to start one from. The system's surfaces, the programs and
# the tests are not in it, and nothing of Apple's is.
include(CMakePackageConfigHelpers)

if(GLASSIER_ASSETS_HINT)
    install(CODE "message(WARNING \"This package holds the path of the computer it was built on: configure with the package preset.\")")
endif()
set(package lib/cmake/Glassier)
set(libraries Glassier GlassierApp Shard volk freetype harfbuzz lzfse)
if(TARGET GlassierWayland)
    list(APPEND libraries GlassierWayland)
    get_directory_property(GLASSIER_SYSTEM_MODULES DIRECTORY Libraries/Glassier DEFINITION GLASSIER_SYSTEM_MODULES)
    get_directory_property(SHARD_SYSTEM_MODULES DIRECTORY Libraries/Shard DEFINITION SHARD_SYSTEM_MODULES)
    list(JOIN GLASSIER_SYSTEM_MODULES " " GLASSIER_SYSTEM_MODULES)
    list(JOIN SHARD_SYSTEM_MODULES " " SHARD_SYSTEM_MODULES)
endif()
# Each configuration has its archives: on Windows an object of one does not link with the other's.
install(TARGETS ${libraries} EXPORT GlassierTargets ARCHIVE DESTINATION "lib/Glassier/$<CONFIG>")
install(TARGETS ShardTool StringsTool SymbolNames EXPORT GlassierTools RUNTIME DESTINATION lib/Glassier/Tools)
install(EXPORT GlassierTargets NAMESPACE Glassier:: DESTINATION ${package})
install(EXPORT GlassierTools NAMESPACE Glassier:: DESTINATION ${package})

install(DIRECTORY Libraries/Glassier/Include/ Libraries/GlassierApp/Include/ Libraries/Shard/Include/ DESTINATION include FILES_MATCHING PATTERN "*.h")
install(FILES "${volk_SOURCE_DIR}/volk.h" DESTINATION include/GlassierThirdParty)

configure_package_config_file(CMake/GlassierConfig.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/Package/GlassierConfig.cmake" INSTALL_DESTINATION ${package})
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/Package/GlassierConfigVersion.cmake" COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Package/GlassierConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/Package/GlassierConfigVersion.cmake"
    CMake/GlassierAssets.cmake CMake/GlassierProgram.cmake CMake/GlassierStrings.cmake CMake/GlassierKernels.cmake CMake/EmbedSpirv.cmake DESTINATION ${package})

install(FILES "${GLASSIER_MAP}" DESTINATION share/Glassier RENAME Map.shard)
install(FILES Apps/Starter/CMakeLists.txt Apps/Starter/CMakePresets.json Apps/Starter/Main.cpp Apps/Starter/StarterView.h Apps/Starter/Strings.xcstrings
    DESTINATION share/Glassier/Starter)
install(FILES LICENSE DESTINATION share/Glassier/Licenses RENAME Glassier.txt)
install(FILES "${volk_SOURCE_DIR}/LICENSE.md" DESTINATION share/Glassier/Licenses RENAME volk.txt)
install(FILES "${freetype_SOURCE_DIR}/LICENSE.TXT" DESTINATION share/Glassier/Licenses RENAME FreeType.txt)
install(FILES "${freetype_SOURCE_DIR}/docs/FTL.TXT" DESTINATION share/Glassier/Licenses RENAME FreeType-FTL.txt)
install(FILES "${harfbuzz_SOURCE_DIR}/COPYING" DESTINATION share/Glassier/Licenses RENAME HarfBuzz.txt)
install(FILES "${lzfse_SOURCE_DIR}/LICENSE" DESTINATION share/Glassier/Licenses RENAME LZFSE.txt)
