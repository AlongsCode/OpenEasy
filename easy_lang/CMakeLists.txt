cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

project(easy_lang VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Cleanly bring in edk and eobjparse only when not already defined by a parent superbuild.
if(NOT TARGET edk::edk)
    set(EDK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../edk" "${CMAKE_CURRENT_BINARY_DIR}/edk")
endif()

if(NOT TARGET eobjparse::eobjparse)
    set(EOBJPARSE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")
endif()

# Private internal yyjson compilation (strictly isolated, zero public header leak).
# When included alongside easy_libmeta in a superbuild, reuse its yyjson object to avoid
# duplicate symbol collisions on MSVC static linking while keeping `easy_lang_yyjson` valid.
set(_easy_lang_yyjson_dir "${CMAKE_CURRENT_SOURCE_DIR}/../easycl/third_party/yyjson")
if(TARGET easy_libmeta::easy_libmeta)
    add_library(easy_lang_yyjson INTERFACE)
    target_include_directories(easy_lang_yyjson INTERFACE "${_easy_lang_yyjson_dir}")
    target_link_libraries(easy_lang_yyjson INTERFACE easy_libmeta::easy_libmeta)
else()
    add_library(easy_lang_yyjson STATIC "${_easy_lang_yyjson_dir}/yyjson.c")
    target_include_directories(easy_lang_yyjson PUBLIC "${_easy_lang_yyjson_dir}")
    if(MSVC)
        target_compile_options(easy_lang_yyjson PRIVATE /W0 /utf-8)
        target_compile_definitions(easy_lang_yyjson PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(easy_lang_yyjson PRIVATE -w)
    endif()
endif()

add_library(easy_lang STATIC
    src/lexer.cpp
    src/ui_dsl.cpp
    src/source_map.cpp
    src/ez_project.cpp
    src/ez_compiler.cpp
    src/statement_formatter.cpp
    src/statement_compiler.cpp
)
add_library(easy_lang::easy_lang ALIAS easy_lang)

target_include_directories(easy_lang
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${_easy_lang_yyjson_dir}"
)

target_compile_features(easy_lang PUBLIC cxx_std_20)
target_link_libraries(easy_lang
    PUBLIC
        eobjparse::eobjparse
        edk::edk
    PRIVATE
        easy_lang_yyjson
)

if(MSVC)
    target_compile_options(easy_lang PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_compile_definitions(easy_lang PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(easy_lang PRIVATE -Wall -Wextra -Wpedantic)
endif()

set(_easy_lang_is_top_level OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_easy_lang_is_top_level ON)
endif()

option(EASY_LANG_BUILD_TESTS "Build easy_lang unit tests" ${_easy_lang_is_top_level})

if(EASY_LANG_BUILD_TESTS)
    include(CTest)
    add_executable(easy_lang_tests
        tests/test_easy_lang.cpp
    )
    target_link_libraries(easy_lang_tests PRIVATE easy_lang::easy_lang)
    if(MSVC)
        target_compile_options(easy_lang_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        target_compile_definitions(easy_lang_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(easy_lang_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME easy_lang_tests COMMAND easy_lang_tests)
endif()
