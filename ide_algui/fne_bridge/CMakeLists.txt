cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
set(_fne_standalone OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_fne_standalone ON)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
project(EasyFneHost VERSION 0.2.0 LANGUAGES CXX)

if(NOT WIN32 OR (NOT CMAKE_SIZEOF_VOID_P EQUAL 4 AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8))
  message(FATAL_ERROR "easy_fne_host must be configured for 32-bit (x86) or 64-bit (x64) Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT TARGET eobjparse::eobjparse)
  set(EOBJPARSE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")
endif()

if(_fne_standalone OR NOT MSVC OR NOT TARGET eobjparse::eobjparse_mt OR (CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "^MultiThreaded" AND NOT CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "DLL"))
  set(_fne_eobjparse_target eobjparse::eobjparse)
else()
  set(_fne_eobjparse_target eobjparse::eobjparse_mt)
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(EASY_FNE_HOST_TARGET easy_fne_host64)
else()
  set(EASY_FNE_HOST_TARGET easy_fne_host32)
endif()

add_executable(${EASY_FNE_HOST_TARGET} WIN32
  easy_fne_host.cpp
  fne_host_sandbox.cpp
  fne_host_library_rpc.cpp
  fne_host_notify.cpp
  fne_host_render.cpp
  fne_host_units.cpp
  fne_host_units_create.cpp
  fne_host_units_ops.cpp
  fne_host_props.cpp
  fne_host_props_write.cpp
  fne_host_dialogs.cpp
  fne_host_dialogs_customize.cpp
  easy_fne_host.manifest
)
target_include_directories(${EASY_FNE_HOST_TARGET} PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}"
)
if(MSVC)
  target_compile_options(${EASY_FNE_HOST_TARGET} PRIVATE /utf-8 /W4 /permissive- /Zc:__cplusplus /EHsc)
endif()
target_compile_definitions(${EASY_FNE_HOST_TARGET} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(${EASY_FNE_HOST_TARGET} PRIVATE ${_fne_eobjparse_target} user32 gdi32 ole32 comctl32 shell32)
set_property(TARGET ${EASY_FNE_HOST_TARGET} PROPERTY
  MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(NOT _fne_standalone)
  set_target_properties(${EASY_FNE_HOST_TARGET} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
