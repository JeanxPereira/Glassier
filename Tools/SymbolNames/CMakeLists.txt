# The names of the system's symbols, read from the catalogs under an assets root while the build runs: SymbolTable.h, by which a name written in
# the code is checked, and Symbols.h, a constant for each for the editor to complete. It is built from the readers themselves, before the library.
set(library "${PROJECT_SOURCE_DIR}/Libraries/Glassier")
if(WIN32)
    set(mapped "${library}/Platform/Windows/MappedFile.cpp")
else()
    set(mapped "${library}/Platform/Linux/MappedFile.cpp")
endif()
add_executable(SymbolNames Main.cpp "${library}/Asset/Bom.cpp" "${library}/Asset/PropertyList.cpp" "${mapped}")
target_include_directories(SymbolNames PRIVATE "${library}/Include")
glassier_target_warnings(SymbolNames)

glassier_find_assets("$ENV{GLASSIER_ASSETS}" "${PROJECT_SOURCE_DIR}/Assets")
set(catalogs "")
if(GLASSIER_KIT STREQUAL "none")
    message(STATUS "Glassier: no symbol catalogs at hand, the names of symbols are not checked")
else()
    set(resources "${GLASSIER_KIT}/System/Library/PrivateFrameworks/SFSymbols.framework/Versions/A/Resources")
    set(catalogs "${resources}/CoreGlyphs.bundle/Contents/Resources/Assets.car" "${resources}/CoreGlyphsPrivate.bundle/Contents/Resources/Assets.car")
endif()

set(headers "${CMAKE_CURRENT_BINARY_DIR}/Include/Glassier/Symbol")
add_custom_command(OUTPUT "${headers}/SymbolTable.h" "${headers}/Symbols.h"
    COMMAND SymbolNames "${GLASSIER_KIT}" "${headers}"
    DEPENDS SymbolNames ${catalogs}
    COMMENT "Reading the names of the system's symbols" VERBATIM)
add_custom_target(GlassierSymbolNames DEPENDS "${headers}/SymbolTable.h" "${headers}/Symbols.h")
set(GLASSIER_SYMBOL_NAMES_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/Include" CACHE INTERNAL "Where the symbols' names are generated")
