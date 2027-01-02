cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()
project(eobjparse VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT TARGET edk::edk)
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../edk" "${CMAKE_CURRENT_BINARY_DIR}/edk")
endif()

set(_eobjparse_sources
    src/text.cpp
    src/binary_io.cpp
    src/archive/format.cpp
    src/archive/reader.cpp
    src/archive/writer.cpp
    src/archive/loader.cpp
    src/crypto/md5.cpp
    src/crypto/wtle.cpp
    src/program/token.cpp
    src/program/statement_expr.cpp
    src/program/statement.cpp
    src/program/statement_refs.cpp
    src/sections/system_info.cpp
    src/sections/user_info.cpp
    src/sections/program.cpp
    src/sections/resource.cpp
    src/sections/lost_program.cpp
    src/sections/edit_info.cpp
    src/sections/initial_modules.cpp
    src/sections/aux_info1.cpp
    src/sections/aux_info2.cpp
    src/sections/module_record.cpp
    src/sections/package_info.cpp
    src/sections/edit_filter.cpp
    src/sections/aux_info3.cpp
    src/sections/compile_conditions.cpp
    src/sections/extended_attributes.cpp
    src/project.cpp
)

add_library(eobjparse STATIC ${_eobjparse_sources})
add_library(eobjparse::eobjparse ALIAS eobjparse)

target_include_directories(eobjparse PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(eobjparse PUBLIC edk::edk)

if(MSVC)
    target_compile_options(eobjparse PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_compile_definitions(eobjparse PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)

    # Static-CRT sibling for /MT helpers (e.g. easy_fne_host) embedded inside /MD superbuilds.
    add_library(eobjparse_mt STATIC EXCLUDE_FROM_ALL ${_eobjparse_sources})
    add_library(eobjparse::eobjparse_mt ALIAS eobjparse_mt)
    target_include_directories(eobjparse_mt PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    target_link_libraries(eobjparse_mt PUBLIC edk::edk)
    target_compile_options(eobjparse_mt PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_compile_definitions(eobjparse_mt PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    set_property(TARGET eobjparse_mt PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    target_compile_options(eobjparse PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(EOBJPARSE_BUILD_TESTS "Build eobjparse unit and corpus verification tests" ON)
if(EOBJPARSE_BUILD_TESTS AND PROJECT_IS_TOP_LEVEL)
    enable_testing()
    add_executable(eobjparse_tests
        tests/eobjparse_tests.cpp
        tests/test_archive_crypto.cpp
        tests/test_sections_roundtrip.cpp
        tests/test_statements.cpp
        tests/test_compatibility_boundary.cpp
    )
    target_link_libraries(eobjparse_tests PRIVATE eobjparse::eobjparse)
    if(MSVC)
        target_compile_options(eobjparse_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
    endif()
    add_test(NAME eobjparse_tests COMMAND eobjparse_tests)
endif()
