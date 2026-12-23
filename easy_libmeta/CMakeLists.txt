cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

project(easy_libmeta VERSION 0.1.0 LANGUAGES C CXX)

if(NOT TARGET edk::edk)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../edk" "${CMAKE_CURRENT_BINARY_DIR}/edk")
endif()

if(NOT TARGET eobjparse::eobjparse)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")
endif()

set(_easy_libmeta_yyjson_dir "${CMAKE_CURRENT_SOURCE_DIR}/../easycl/third_party/yyjson")

add_library(easy_libmeta STATIC
    src/meta_json_io.cpp
    src/meta_catalog.cpp
    "${_easy_libmeta_yyjson_dir}/yyjson.c"
)
add_library(easy_libmeta::easy_libmeta ALIAS easy_libmeta)

target_include_directories(easy_libmeta
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${_easy_libmeta_yyjson_dir}"
)

target_link_libraries(easy_libmeta
    PUBLIC
        edk::edk
        eobjparse::eobjparse
)

target_compile_features(easy_libmeta PUBLIC cxx_std_20)

target_compile_options(easy_libmeta PRIVATE
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:MSVC>>:/W4 /permissive- /EHsc /utf-8>
    $<$<AND:$<COMPILE_LANGUAGE:C>,$<C_COMPILER_ID:MSVC>>:/W0 /utf-8>
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<NOT:$<CXX_COMPILER_ID:MSVC>>>:-Wall -Wextra -Wpedantic>
    $<$<AND:$<COMPILE_LANGUAGE:C>,$<NOT:$<C_COMPILER_ID:MSVC>>>:-w>
)

set(_easy_libmeta_is_top_level OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_easy_libmeta_is_top_level ON)
endif()

option(EASY_LIBMETA_BUILD_TESTS "Build easy_libmeta unit tests" ${_easy_libmeta_is_top_level})

if(EASY_LIBMETA_BUILD_TESTS)
    include(CTest)
    add_executable(easy_libmeta_tests tests/test_easy_libmeta.cpp)
    target_link_libraries(easy_libmeta_tests PRIVATE easy_libmeta::easy_libmeta)
    target_compile_options(easy_libmeta_tests PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /EHsc /utf-8>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )
    add_test(NAME easy_libmeta_tests COMMAND easy_libmeta_tests)
endif()
