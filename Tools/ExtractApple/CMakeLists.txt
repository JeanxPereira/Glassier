# The reader the tests share with the tool (the preview photograph).
add_library(ExtractAppleCore STATIC PreviewPhoto.cpp)
target_include_directories(ExtractAppleCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ExtractAppleCore PUBLIC Glassier)
glassier_target_warnings(ExtractAppleCore)

add_executable(ExtractApple Main.cpp AppleFiles.cpp)
target_link_libraries(ExtractApple PRIVATE ExtractAppleCore)
glassier_target_warnings(ExtractApple)
