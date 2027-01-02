cmake_minimum_required(VERSION 3.20)
project(edk_support_library LANGUAGES CXX)

if(WIN32)
    if(NOT MSVC)
        message(FATAL_ERROR "Windows 构建需使用 MSVC 工具链。")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(NOT UNIX)
    message(FATAL_ERROR "此支持库工程支持 Windows MSVC 与 Linux GCC/Clang 工具链。")
endif()

set(library_name [[eCalc]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_CXX_EXTENSIONS OFF)

set(engine_sources
    ecalc_core.cpp
    ecalc_linalg.cpp
    ecalc_analysis_num.cpp
    ecalc_analysis_expr.cpp
    ecalc_special_bessel.cpp
    ecalc_special_poly.cpp
    ecalc_unlnum_conv.cpp
    ecalc_unlnum_arith.cpp
    ecalc_unlnum_math.cpp
)
file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

add_library(edk_dynamic SHARED library.cpp ${engine_sources} ${commands} ${records})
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

add_library(edk_static STATIC library.cpp ${engine_sources} ${commands})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${library_name}_static")

if(NOT WIN32)
    target_link_libraries(edk_dynamic PRIVATE m)
    target_link_libraries(edk_static INTERFACE m)
endif()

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
