cmake_minimum_required(VERSION 3.20)
project(edk_support_library LANGUAGES C CXX)

if(WIN32)
    if(NOT MSVC)
        message(FATAL_ERROR "Windows 构建需使用 MSVC 工具链。")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(NOT UNIX)
    message(FATAL_ERROR "此支持库工程支持 Windows MSVC 与 Linux GCC/Clang 工具链。")
endif()

set(library_name [[dp1]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ZLIB_SOURCES
    third_party/zlib/adler32.c
    third_party/zlib/compress.c
    third_party/zlib/crc32.c
    third_party/zlib/deflate.c
    third_party/zlib/inffast.c
    third_party/zlib/inflate.c
    third_party/zlib/inftrees.c
    third_party/zlib/trees.c
    third_party/zlib/uncompr.c
    third_party/zlib/zutil.c
)

add_library(edk_dp1_zlib OBJECT ${ZLIB_SOURCES})
target_include_directories(edk_dp1_zlib PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zlib")
target_compile_features(edk_dp1_zlib PRIVATE c_std_11)
if(MSVC)
    target_compile_definitions(edk_dp1_zlib PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
    target_compile_options(edk_dp1_zlib PRIVATE /utf-8 /W3)
else()
    target_compile_options(edk_dp1_zlib PRIVATE -fPIC -Wall -fvisibility=hidden)
    set_target_properties(edk_dp1_zlib PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
set_target_properties(edk_dp1_zlib PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)

set(core_sources
    dp1_codec.cpp
    dp1_rsa.cpp
)
file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

add_library(edk_dynamic SHARED library.cpp ${core_sources} ${commands} ${records} $<TARGET_OBJECTS:edk_dp1_zlib>)
if(WIN32)
    set_target_properties(edk_dynamic PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${library_name}"
        SUFFIX ".fne"
        ARCHIVE_OUTPUT_NAME "${library_name}_import")
else()
    set_target_properties(edk_dynamic PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${library_name}"
        SUFFIX ".so")
endif()

add_library(edk_static STATIC library.cpp ${core_sources} ${commands} $<TARGET_OBJECTS:edk_dp1_zlib>)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${library_name}_static")

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    else()
        target_compile_options(${target} PRIVATE -fPIC -Wall)
        set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
