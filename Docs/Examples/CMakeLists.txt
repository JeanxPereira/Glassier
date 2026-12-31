# Every example of the reference, compiled, and the pictures of those that have one (Scripts/Examples.mjs writes the source and runs this).
add_executable(DocsExamples EXCLUDE_FROM_ALL Main.cpp ../Generated/Examples.cpp)
target_link_libraries(DocsExamples PRIVATE GlassierApp)
target_compile_options(DocsExamples PRIVATE -Wall -Wextra -Werror -ferror-limit=0 -Wno-unused-lambda-capture)

# The pictures of the README.
add_executable(ReadmePictures EXCLUDE_FROM_ALL Readme.cpp)
target_link_libraries(ReadmePictures PRIVATE GlassierApp)
glassier_target_warnings(ReadmePictures)
