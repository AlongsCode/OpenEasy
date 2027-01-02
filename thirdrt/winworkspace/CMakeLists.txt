cmake_minimum_required(VERSION 3.20)
project(winworkspace LANGUAGES CXX)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(WINWORKSPACE_SOURCES
    library.cpp
    workspace.cpp
    workspace_unit.cpp
    workspace_layout.cpp
    workspace_floating.cpp
    workspace_dock_drag.cpp
    workspace_chrome.cpp
    menu_strip.cpp
    doc_tabs.cpp
)
add_library(edk_dynamic SHARED ${WINWORKSPACE_SOURCES})
add_library(edk_static STATIC ${WINWORKSPACE_SOURCES})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME winworkspace SUFFIX .fne ARCHIVE_OUTPUT_NAME winworkspace_import)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME winworkspace_static)
foreach(t edk_dynamic edk_static)
    target_include_directories(${t} PRIVATE ../../edk/include)
    target_compile_features(${t} PRIVATE cxx_std_23)
    target_compile_definitions(${t} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(${t} PRIVATE /utf-8 /EHsc /W4)
    target_link_libraries(${t} PRIVATE comctl32 user32 gdi32)
endforeach()
