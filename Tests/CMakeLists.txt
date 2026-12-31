# A folder for each part of the library a test is of; WithAssets/ is what reads Apple's files while it runs.
file(GLOB GLASSIER_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/Test*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/Reference/*.cpp")
list(FILTER GLASSIER_TEST_SOURCES EXCLUDE REGEX "/WithAssets/")
if(NOT WIN32)
    # Those of what only Windows has: Direct3D's textures, its presenter, the windows of others.
    list(FILTER GLASSIER_TEST_SOURCES EXCLUDE REGEX "/(TestDestinationHalves|TestGpuLinearHalves|TestPipelineCache|TestPresenterConversion|TestScreenTexture|TestFramePaintReuse|TestShadowCut)\\.cpp$")
endif()
add_executable(GlassierTests ${GLASSIER_TEST_SOURCES})
target_link_libraries(GlassierTests PRIVATE GlassierApp Shard ExtractAppleCore ReLintCore doctest::doctest_with_main)
# The kit's own headers are tested too.
target_include_directories(GlassierTests PRIVATE "${PROJECT_SOURCE_DIR}/Libraries/Glassier" $<TARGET_PROPERTY:Glassier,GLASSIER_KERNELS>)
glassier_target_warnings(GlassierTests)
# doctest numbers its test cases with __COUNTER__.
target_compile_options(GlassierTests PRIVATE -Wno-c2y-extensions)
glassier_strings(GlassierTests Strings.xcstrings)
add_test(NAME GlassierTests COMMAND GlassierTests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

# Tests that read run-time assets (Assets/, GLASSIER_ASSETS) have their own main.
# The text layer's asset tests are their own executable (their own main, their own asset: the font).
file(GLOB GLASSIER_ASSET_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/WithAssets/Test*.cpp")
file(GLOB GLASSIER_TEXT_ASSET_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/WithAssets/TestText*.cpp")
if(GLASSIER_TEXT_ASSET_TEST_SOURCES)
    list(REMOVE_ITEM GLASSIER_ASSET_TEST_SOURCES ${GLASSIER_TEXT_ASSET_TEST_SOURCES})
    add_executable(GlassierTextAssetTests ${GLASSIER_TEXT_ASSET_TEST_SOURCES})
    target_link_libraries(GlassierTextAssetTests PRIVATE GlassierApp doctest::doctest)
    target_include_directories(GlassierTextAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/Libraries/Glassier")
    glassier_target_warnings(GlassierTextAssetTests)
    target_compile_options(GlassierTextAssetTests PRIVATE -Wno-c2y-extensions)
    add_test(NAME GlassierTextAssetTests COMMAND GlassierTextAssetTests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()
if(GLASSIER_ASSET_TEST_SOURCES)
    add_executable(GlassierAssetTests ${GLASSIER_ASSET_TEST_SOURCES})
    target_link_libraries(GlassierAssetTests PRIVATE GlassierApp ReLintCore doctest::doctest)
    target_include_directories(GlassierAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/Libraries/Glassier")
    glassier_target_warnings(GlassierAssetTests)
    target_compile_options(GlassierAssetTests PRIVATE -Wno-c2y-extensions)
    add_test(NAME GlassierAssetTests COMMAND GlassierAssetTests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

# The symbol asset tests: their own main and their own assets (the symbol catalogs under Assets).
add_executable(GlassierSymbolAssetTests WithAssets/Symbol/TestSymbolAssets.cpp WithAssets/Symbol/TestCatalogAssets.cpp)
target_link_libraries(GlassierSymbolAssetTests PRIVATE GlassierApp ExtractAppleCore doctest::doctest)
target_include_directories(GlassierSymbolAssetTests PRIVATE "${PROJECT_SOURCE_DIR}/Libraries/Glassier")
glassier_target_warnings(GlassierSymbolAssetTests)
target_compile_options(GlassierSymbolAssetTests PRIVATE -Wno-c2y-extensions)
add_test(NAME GlassierSymbolAssetTests COMMAND GlassierSymbolAssetTests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

# The parity entries of the kernels (Tests/Kernels): Material/Kernels' bodies with their per-pixel arguments read from a
# texture, embedded as Glassier::ParityKernels::<Name>Frag() (GlassierParityKernels.h).
glassier_kernels(GlassierTests SOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Kernels" HEADER GlassierParityKernels.h
                 NAMESPACE Glassier::ParityKernels INCLUDE_DIRS "${PROJECT_SOURCE_DIR}/Libraries/Glassier/Material/Kernels")
