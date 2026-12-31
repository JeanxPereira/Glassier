# A program's strings, from its String Catalog: built from the readers themselves, before the library, as SymbolNames is.
set(library "${PROJECT_SOURCE_DIR}/Libraries/Glassier")
add_executable(StringsTool Main.cpp "${library}/Asset/StringCatalog.cpp" "${library}/Asset/Json.cpp" "${library}/Asset/PropertyList.cpp")
target_include_directories(StringsTool PRIVATE "${library}/Include")
glassier_target_warnings(StringsTool)
add_executable(Glassier::StringsTool ALIAS StringsTool)
