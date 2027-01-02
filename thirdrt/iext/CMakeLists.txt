cmake_minimum_required(VERSION 3.20)
project(edk_support_library LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "此支持库工程使用 Windows MSVC 工具链。")
endif()


set(library_name [[iext]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

set(native_units
    units/appearance.cpp
    units/designer.cpp
    units/designer_listview.cpp
    units/label.cpp
    units/native.cpp
    units/status.cpp
    units/toolbar.cpp
    units/tree.cpp
)
set(list_view ${native_units} list_view/window.cpp list_view/appearance.cpp list_view/properties.cpp
              list_view/events.cpp list_view/control.cpp list_view/sorting.cpp list_view/editing.cpp
              list_view/data_io.cpp)

add_library(edk_dynamic SHARED library.cpp ${list_view} ${commands} ${records})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "${library_name}_import")
add_library(edk_static STATIC library.cpp ${list_view} ${commands})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}_static")

option(EASY_SUPPORT_ERT "Build this library for ERT and the Win32 provider" OFF)
foreach(target edk_dynamic edk_static)
    if(EASY_SUPPORT_ERT)
        target_compile_definitions(${target} PRIVATE EASY_SUPPORT_ERT=1)
    endif()
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(${target} PRIVATE comctl32 shlwapi gdi32 user32)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()

# 显式构建此目标可用独立宿主验证动态库、静态入口及 Rust 核心库联调。
add_executable(list_view_basic_test EXCLUDE_FROM_ALL tests/list_view_basic_test.cpp)
target_link_libraries(list_view_basic_test PRIVATE edk_static ole32)
target_include_directories(list_view_basic_test PRIVATE "${EDK_INCLUDE_DIR}")
target_compile_features(list_view_basic_test PRIVATE cxx_std_23)
target_compile_options(list_view_basic_test PRIVATE /utf-8)
target_compile_definitions(list_view_basic_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

# 比较窗体、选择夹和同级图片框的像素，并检查列表框原生扩展样式。
add_executable(paint_basic_test EXCLUDE_FROM_ALL tests/paint_basic_test.cpp)
target_link_libraries(paint_basic_test PRIVATE edk_static dwmapi)
target_include_directories(paint_basic_test PRIVATE "${EDK_INCLUDE_DIR}")
target_compile_features(paint_basic_test PRIVATE cxx_std_23)
target_compile_options(paint_basic_test PRIVATE /utf-8 /EHsc /W3)
target_compile_definitions(paint_basic_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
