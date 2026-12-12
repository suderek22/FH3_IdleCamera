cmake_minimum_required(VERSION 3.20)
project(FH3_IdleCamera VERSION 1.0.0 LANGUAGES CXX)

include(CTest)
set(FH3MOD_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../FH3_ModPlatform-1.4.2/include"
    CACHE PATH "Directory containing the FH3 Mod Platform SDK headers")
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build the mod using MSVC for 64-bit Windows.")
endif()
if(NOT EXISTS "${FH3MOD_INCLUDE_DIR}/fh3mod.h" OR NOT EXISTS "${FH3MOD_INCLUDE_DIR}/fh3game.h")
    message(FATAL_ERROR "Set FH3MOD_INCLUDE_DIR to the FH3 Mod Platform SDK include directory.")
endif()
enable_language(RC)
configure_file(src/version.rc.in version.rc @ONLY)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_library(FH3_IdleCamera SHARED src/IdleCamera.cpp src/NativeCamera.cpp src/NativeGarage.cpp src/NativeHud.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
target_compile_features(FH3_IdleCamera PRIVATE cxx_std_17)
target_compile_definitions(FH3_IdleCamera PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    IDLE_CAMERA_VERSION="${PROJECT_VERSION}")
target_include_directories(FH3_IdleCamera PRIVATE "${FH3MOD_INCLUDE_DIR}")
target_compile_options(FH3_IdleCamera PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4;/WX;/permissive->)
target_link_libraries(FH3_IdleCamera PRIVATE user32 xinput)

if(BUILD_TESTING)
    add_executable(idle_detector_tests tests/idle_detector_tests.cpp)
    target_compile_features(idle_detector_tests PRIVATE cxx_std_17)
    target_include_directories(idle_detector_tests PRIVATE src)
    add_test(NAME idle_detector COMMAND idle_detector_tests)
endif()
