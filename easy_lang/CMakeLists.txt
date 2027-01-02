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

# Private internal yyjson compilation via repository's canonical openeasy::yyjson target.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/EasyYyjson.cmake")
easy_ensure_yyjson()

add_library(easy_lang STATIC
    src/decl_line.cpp
    src/lexer.cpp
    src/ui_dsl_dom.cpp
    src/ui_dsl_parser.cpp
    src/ui_dsl_ast.cpp
    src/ui_dsl_emit.cpp
    src/source_map.cpp
    src/ez_project_manifest.cpp
    src/ez_project_workspace.cpp
    src/ez_project_scan.cpp
    src/ez_project_skeleton.cpp
    src/ez_project_export.cpp
    src/ez_compiler.cpp
    src/ez_decl_parser.cpp
    src/ez_decl_pass2.cpp
    src/ez_project_assembler.cpp
    src/ez_project_ui_forms.cpp
    src/ez_reverse_export.cpp
    src/statement_formatter_expr.cpp
    src/statement_formatter.cpp
    src/statement_compiler.cpp
    src/stmt_lexer_utf8.cpp
    src/stmt_lexer.cpp
    src/stmt_emit.cpp
    src/stmt_expr.cpp
    src/stmt_call.cpp
    src/stmt_call_assign.cpp
    src/stmt_control.cpp
    src/call_resolver.cpp
)
add_library(easy_lang::easy_lang ALIAS easy_lang)

target_include_directories(easy_lang
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_features(easy_lang PUBLIC cxx_std_20)
target_link_libraries(easy_lang
    PUBLIC
        eobjparse::eobjparse
        edk::edk
    PRIVATE
        openeasy::yyjson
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
        tests/test_lexer_and_ui_dsl.cpp
        tests/test_project_and_decls.cpp
        tests/test_conformance.cpp
        tests/test_boundary_inputs.cpp
    )
    target_link_libraries(easy_lang_tests PRIVATE easy_lang::easy_lang)
    if(MSVC)
        target_compile_options(easy_lang_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
        target_compile_definitions(easy_lang_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(easy_lang_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME easy_lang_tests COMMAND easy_lang_tests)

    add_executable(test_call_resolver
        tests/test_call_resolver.cpp
    )
    target_link_libraries(test_call_resolver PRIVATE easy_lang::easy_lang)
    if(MSVC)
        target_compile_options(test_call_resolver PRIVATE /W4 /permissive- /EHsc /utf-8)
        target_compile_definitions(test_call_resolver PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(test_call_resolver PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME test_call_resolver COMMAND test_call_resolver)
endif()
