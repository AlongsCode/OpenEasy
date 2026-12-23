cmake_minimum_required(VERSION 3.20)
project(edk_modular_lib LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# CONFIGURE_DEPENDS: 新增/删除 .cpp 文件时构建系统自动感知
file(GLOB_RECURSE MODLIB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/library.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmds/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/types/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/consts/*.cpp"
)

add_library(modlib_fne SHARED ${MODLIB_SOURCES})
target_include_directories(modlib_fne PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
set_target_properties(modlib_fne PROPERTIES OUTPUT_NAME "modlib" SUFFIX ".fne")

add_library(modlib_static STATIC ${MODLIB_SOURCES})
target_include_directories(modlib_static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
target_compile_definitions(modlib_static PRIVATE __E_STATIC_LIB)
set_target_properties(modlib_static PROPERTIES OUTPUT_NAME "modlib_static")

if (MSVC)
    foreach(t modlib_fne modlib_static)
        target_compile_options(${t} PRIVATE /utf-8 /EHsc /MT)
    endforeach()
endif()
