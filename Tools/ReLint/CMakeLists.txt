add_library(ReLintCore STATIC Lint.cpp)
target_include_directories(ReLintCore PUBLIC .)
glassier_target_warnings(ReLintCore)

add_executable(ReLint Main.cpp)
target_link_libraries(ReLint PRIVATE ReLintCore)
glassier_target_warnings(ReLint)

add_test(NAME ReLint COMMAND ReLint ${PROJECT_SOURCE_DIR})
