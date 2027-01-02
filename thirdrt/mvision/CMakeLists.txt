cmake_minimum_required(VERSION 3.21)
project(mvision LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "mvision 仅支持 Windows MSVC 工具链。")
endif()

set(library_name [[mvision]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

set(MV_CORE_SOURCES
    core/mv_ai.cpp
    core/mv_capture.cpp
    core/mv_color.cpp
    core/mv_file_ini.cpp
    core/mv_input.cpp
    core/mv_memory.cpp
    core/mv_ocr.cpp
    core/mv_ocr_dict.cpp
    core/mv_pic.cpp
    core/mv_system.cpp
    core/mv_window.cpp
)
file(GLOB MV_METHOD_SOURCES CONFIGURE_DEPENDS "lib/methods_*.cpp")

add_library(mvision_core OBJECT ${MV_CORE_SOURCES})

add_library(edk_dynamic SHARED
    lib/library.cpp
    lib/types_mv.cpp
    lib/consts.cpp
    ${MV_METHOD_SOURCES}
    $<TARGET_OBJECTS:mvision_core>
)
set_target_properties(edk_dynamic PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${library_name}"
    SUFFIX ".fne"
    ARCHIVE_OUTPUT_NAME "${library_name}_import"
)

add_library(edk_static STATIC
    lib/library.cpp
    lib/types_mv.cpp
    ${MV_METHOD_SOURCES}
    $<TARGET_OBJECTS:mvision_core>
)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${library_name}_static"
)

target_link_libraries(edk_dynamic PRIVATE
    user32 gdi32 gdiplus bcrypt shell32 imm32 comdlg32
    winmm advapi32 ole32 iphlpapi winhttp psapi
)

foreach(target mvision_core edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE
        "${EDK_INCLUDE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/core"
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
    )
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_compile_definitions(${target} PRIVATE NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()

add_executable(mvision_verify EXCLUDE_FROM_ALL tests/verify.cpp)
add_dependencies(mvision_verify edk_dynamic)
target_include_directories(mvision_verify PRIVATE "${EDK_INCLUDE_DIR}")
target_compile_features(mvision_verify PRIVATE cxx_std_20)
target_compile_definitions(mvision_verify PRIVATE NOMINMAX UNICODE _UNICODE)
target_compile_options(mvision_verify PRIVATE /utf-8 /EHsc /W3)
