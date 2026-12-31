# What looks at Starter's view and at what a view brings with it, for the bench: it stays in the build tree.
add_executable(StarterCheck Main.cpp)
target_include_directories(StarterCheck PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../Starter")
target_link_libraries(StarterCheck PRIVATE GlassierApp)
glassier_target_warnings(StarterCheck)
glassier_strings(StarterCheck ../Starter/Strings.xcstrings NAMESPACE Starter)
