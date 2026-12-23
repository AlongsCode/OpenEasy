cmake_minimum_required(VERSION 3.22)
project(java_proxy LANGUAGES C CXX)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(YYJSON "${CMAKE_CURRENT_SOURCE_DIR}/../../../easycl/third_party/yyjson")
add_library(java_proxy MODULE proxy.cpp "${YYJSON}/yyjson.c")
target_include_directories(java_proxy PRIVATE ../../include "${YYJSON}")
target_compile_features(java_proxy PRIVATE cxx_std_20)
target_compile_options(java_proxy PRIVATE /utf-8 $<$<COMPILE_LANGUAGE:CXX>:/W4>)
target_compile_definitions(java_proxy PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    YYJSON_DISABLE_WRITER=1 YYJSON_DISABLE_UTILS=1 YYJSON_DISABLE_FILE=1
    YYJSON_DISABLE_INCR_READER=1 YYJSON_DISABLE_NON_STANDARD=1)
set_target_properties(java_proxy PROPERTIES PREFIX "" SUFFIX ".fne")

include(CTest)
if(BUILD_TESTING)
    add_executable(test_proxy test_proxy.cpp)
    target_compile_features(test_proxy PRIVATE cxx_std_20)
    target_compile_options(test_proxy PRIVATE /utf-8 /W4)
    target_include_directories(test_proxy PRIVATE ../../include)
    add_test(NAME java_proxy COMMAND test_proxy $<TARGET_FILE:java_proxy>)
endif()
