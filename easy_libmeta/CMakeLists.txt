cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

project(easy_libmeta VERSION 0.1.0 LANGUAGES C CXX)

include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/EasyCompilerOptions.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/EasyYyjson.cmake")

if(NOT TARGET edk::edk)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../edk" "${CMAKE_CURRENT_BINARY_DIR}/edk")
endif()

if(NOT TARGET eobjparse::eobjparse)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")
endif()

easy_ensure_yyjson()

add_library(easy_libmeta STATIC
    src/meta_json_read.cpp
    src/meta_json_read_ext.cpp
    src/meta_json_write.cpp
    src/meta_catalog.cpp
    src/meta_cache.cpp
    src/meta_abi_view.cpp
)
add_library(easy_libmeta::easy_libmeta ALIAS easy_libmeta)

target_include_directories(easy_libmeta
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(easy_libmeta
    PUBLIC
        edk::edk
        eobjparse::eobjparse
    PRIVATE
        openeasy::yyjson
)

target_compile_features(easy_libmeta PUBLIC cxx_std_20)
easy_apply_target_compiler_options(easy_libmeta EHSC PEDANTIC)

set(_easy_libmeta_is_top_level OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_easy_libmeta_is_top_level ON)
endif()

option(EASY_LIBMETA_BUILD_TESTS "Build easy_libmeta unit tests" ${_easy_libmeta_is_top_level})

if(EASY_LIBMETA_BUILD_TESTS)
    include(CTest)
    add_executable(easy_libmeta_tests tests/test_easy_libmeta.cpp)
    target_link_libraries(easy_libmeta_tests PRIVATE easy_libmeta::easy_libmeta)
    easy_apply_target_compiler_options(easy_libmeta_tests EHSC PEDANTIC)
    add_test(NAME easy_libmeta_tests COMMAND easy_libmeta_tests)

    add_executable(easy_libmeta_ext_tests tests/test_meta_cache_and_abi_view.cpp)
    target_link_libraries(easy_libmeta_ext_tests PRIVATE easy_libmeta::easy_libmeta)
    easy_apply_target_compiler_options(easy_libmeta_ext_tests EHSC PEDANTIC)
    add_test(NAME easy_libmeta_ext_tests COMMAND easy_libmeta_ext_tests)
endif()
