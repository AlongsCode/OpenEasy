cmake_minimum_required(VERSION 3.22)
project(algui_fne LANGUAGES C CXX)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  # 仅 MSVC 的常规体积优化：函数/数据级链接、内联冗余 COMDAT 消除；不影响其他平台
  string(APPEND CMAKE_CXX_FLAGS_RELEASE " /Gy /Gw /Zc:inline")
  string(APPEND CMAKE_C_FLAGS_RELEASE " /Gy /Gw")
endif()
if(WIN32)
  set(ALGUI_BACKEND d2d CACHE STRING "Windows renderer")
endif()
set(ALGUI_BUILD_DECL ON CACHE BOOL "" FORCE)
set(ALGUI_BUILD_DEMO OFF CACHE BOOL "" FORCE)
add_subdirectory(../../ide_algui/algui along EXCLUDE_FROM_ALL)

set(ALGUI_BINDING_SOURCES
  library.cpp
  canvas_api.cpp
  canvas_draw.cpp
  canvas_objects.cpp
  page_navigation.cpp
  desktop_ext.cpp
  desktop_tray_menu.cpp
  desktop_subwindow.cpp
)

add_library(algui_static STATIC ${ALGUI_BINDING_SOURCES})
if(ANDROID)
  # Compile the maintained bitmap/touch bridge with a dedicated application JNI namespace.
  set(host "${CMAKE_CURRENT_SOURCE_DIR}/../../ide_algui/algui/examples/mobile")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${host}/android/android_host.cpp")
  file(READ "${host}/android/android_host.cpp" bridge)
  string(REPLACE "Java_org_alongscode_algui_demo_" "Java_org_alongscode_openeasy_" bridge "${bridge}")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/android_host.cpp" "${bridge}")
  target_sources(algui_static PRIVATE
    android_scene.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/android_host.cpp"
  )
  target_include_directories(algui_static PRIVATE "${host}/android" "${host}")
  target_compile_features(algui_static PRIVATE cxx_std_20)
  target_compile_definitions(algui_static PRIVATE __E_STATIC_LIB)
  target_include_directories(algui_static PRIVATE ../../edk/include)
  target_link_libraries(algui_static PRIVATE AlGUI::algui algui_yyjson)
  return()
endif()
add_library(algui_fne SHARED ${ALGUI_BINDING_SOURCES})
target_compile_definitions(algui_static PRIVATE __E_STATIC_LIB)
foreach(t algui_fne algui_static)
  target_include_directories(${t} PRIVATE ../../edk/include)
  target_compile_features(${t} PRIVATE cxx_std_23)
  target_link_libraries(${t} PRIVATE AlGUI::algui algui_yyjson)
  if(MSVC)
    target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(${t} PRIVATE /utf-8 /W4)
  endif()
endforeach()
if(WIN32)
  # EasyCL resolves one archive per library. Include renderer, CSS, JSON and SVG
  # objects so that the standalone toolchain does not need this build tree.
  set_target_properties(algui_static PROPERTIES OUTPUT_NAME algui_binding)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/algui_static.lib"
    COMMAND "${CMAKE_AR}" /NOLOGO "/OUT:${CMAKE_CURRENT_BINARY_DIR}/algui_static.lib"
            "$<TARGET_FILE:algui_static>" "$<TARGET_FILE:algui>" "$<TARGET_FILE:algui_svg>"
            "$<TARGET_FILE:algui_lexbor>" "$<TARGET_FILE:algui_yyjson>"
    DEPENDS algui_static algui algui_svg algui_lexbor algui_yyjson VERBATIM)
  add_custom_target(algui_package ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/algui_static.lib" algui_fne)
  set_target_properties(algui_fne PROPERTIES PREFIX "" OUTPUT_NAME algui SUFFIX .fne ARCHIVE_OUTPUT_NAME algui_import)
else()
  set_target_properties(algui_fne PROPERTIES OUTPUT_NAME algui_fne)
endif()
