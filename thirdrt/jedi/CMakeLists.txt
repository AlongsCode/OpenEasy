cmake_minimum_required(VERSION 3.20)
project(jedi LANGUAGES CXX RC)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "此支持库工程使用 Windows MSVC 工具链。")
endif()

set(library_name [[jedi]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

file(GLOB native CONFIGURE_DEPENDS "units/*.cpp")
set(win32_units "../win32_units/native.cpp" "../win32_units/appearance.cpp")
file(GLOB toolbox_bitmaps CONFIGURE_DEPENDS "resources/*.bmp")
set(toolbox_res "${CMAKE_CURRENT_BINARY_DIR}/jedi_toolbox.res")
add_custom_command(OUTPUT "${toolbox_res}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${toolbox_res}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/toolbox.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/toolbox.rc ${toolbox_bitmaps} VERBATIM)
set_source_files_properties("${toolbox_res}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
add_library(edk_dynamic SHARED "${toolbox_res}" library.cpp ${win32_units} ${native} ${commands} ${records})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "${library_name}_import")
add_library(edk_static STATIC library.cpp ${win32_units} ${native} ${commands})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}_static")

foreach(target edk_dynamic edk_static)
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=jedi UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(${target} PRIVATE comctl32 comdlg32 shell32 shlwapi ole32 uuid gdiplus gdi32 user32 msimg32)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" "../win32_units")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
