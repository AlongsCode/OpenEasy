cmake_minimum_required(VERSION 3.24)
project(btdownload LANGUAGES CXX)
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)
if(CMAKE_SYSROOT AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include '${CMAKE_CURRENT_SOURCE_DIR}/glibc-config.h'>")
endif()
set(BUILD_SHARED_LIBS OFF)
set(static_runtime ${MSVC} CACHE BOOL "")
set(logging OFF CACHE BOOL "")
set(i2p OFF CACHE BOOL "")
set(deprecated-functions OFF CACHE BOOL "")
include(dependencies.cmake)
if(MSVC)
    target_compile_options(torrent-rasterbar PRIVATE /Zc:preprocessor /Gy /Gw)
    target_compile_definitions(torrent-rasterbar PUBLIC _WIN32_WINNT=0x0A00)
endif()
target_precompile_headers(torrent-rasterbar PRIVATE
    <boost/asio.hpp> <libtorrent/torrent_handle.hpp> <libtorrent/torrent_info.hpp>)

file(GLOB commands CONFIGURE_DEPENDS commands/*.cpp)
file(GLOB types CONFIGURE_DEPENDS types/*.cpp)
add_library(bt_engine OBJECT engine.cpp metainfo.cpp)
target_link_libraries(bt_engine PUBLIC torrent-rasterbar)
add_library(edk_static STATIC library.cpp bindings.cpp ${commands} $<TARGET_OBJECTS:bt_engine>)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES OUTPUT_NAME btdownload_static PREFIX "")
add_dependencies(edk_static torrent-rasterbar)
set(targets edk_static bt_engine)
if(WIN32)
    add_library(edk_dynamic SHARED library.cpp bindings.cpp ${commands} ${types})
    target_link_libraries(edk_dynamic PRIVATE bt_engine crypt32 ws2_32 mswsock iphlpapi bcrypt advapi32 user32)
    set_target_properties(edk_dynamic PROPERTIES PREFIX "" SUFFIX .fne OUTPUT_NAME btdownload ARCHIVE_OUTPUT_NAME btdownload_import)
    list(APPEND targets edk_dynamic)
    # The standalone compiler consumes one archive per FNE.
    add_custom_command(TARGET edk_static POST_BUILD
        COMMAND "${CMAKE_AR}" /NOLOGO /OUT:${CMAKE_CURRENT_BINARY_DIR}/combined.lib
                "$<TARGET_FILE:edk_static>" "$<TARGET_FILE:torrent-rasterbar>" "$<TARGET_FILE:OpenSSL::SSL>" "$<TARGET_FILE:OpenSSL::Crypto>"
        COMMAND "${CMAKE_COMMAND}" -E rename "${CMAKE_CURRENT_BINARY_DIR}/combined.lib" "$<TARGET_FILE:edk_static>"
        VERBATIM)
else()
    add_custom_command(TARGET edk_static POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DAR=${CMAKE_AR}" "-DARCHIVE=$<TARGET_FILE:edk_static>"
            "-DTORRENT=$<TARGET_FILE:torrent-rasterbar>" "-DSSL=$<TARGET_FILE:OpenSSL::SSL>"
            "-DCRYPTO=$<TARGET_FILE:OpenSSL::Crypto>" -P "${CMAKE_CURRENT_SOURCE_DIR}/merge.cmake"
        VERBATIM)
endif()
foreach(target IN LISTS targets)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(${target} PRIVATE cxx_std_23)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /EHsc /bigobj /Zc:__cplusplus)
        target_compile_definitions(${target} PRIVATE NOMINMAX)
    endif()
    if(MSVC AND NOT target STREQUAL "bt_engine")
        target_precompile_headers(${target} PRIVATE <edk.hpp>)
    endif()
endforeach()
