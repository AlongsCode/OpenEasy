cmake_minimum_required(VERSION 3.20)
project(edk_demo_lib LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 1. Dynamic Support Library (.fne)
add_library(demo_lib_fne SHARED demo_lib.cpp)
target_include_directories(demo_lib_fne PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
set_target_properties(demo_lib_fne PROPERTIES
    OUTPUT_NAME "demo_lib"
    SUFFIX ".fne"
)

# 2. Static Support Library (_static.lib)
add_library(demo_lib_static STATIC demo_lib.cpp)
target_include_directories(demo_lib_static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
target_compile_definitions(demo_lib_static PRIVATE __E_STATIC_LIB)
set_target_properties(demo_lib_static PROPERTIES
    OUTPUT_NAME "demo_lib_static"
)

if (MSVC)
    foreach(t demo_lib_fne demo_lib_static)
        target_compile_options(${t} PRIVATE /utf-8 /EHsc /MT)
    endforeach()
endif()
