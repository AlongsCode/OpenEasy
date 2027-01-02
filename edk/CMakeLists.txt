cmake_minimum_required(VERSION 3.20)
project(edk VERSION 0.1.0 LANGUAGES CXX)

add_library(edk INTERFACE)
add_library(edk::edk ALIAS edk)

target_include_directories(edk INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(edk INTERFACE cxx_std_23)

set(_edk_is_top_level OFF)
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_edk_is_top_level ON)
endif()

option(EDK_BUILD_TESTS "Build EDK unit tests" ${_edk_is_top_level})

if (EDK_BUILD_TESTS)
    include(CTest)

    add_executable(test_edk_abi_layout tests/test_edk_abi_layout.cpp)
    target_link_libraries(test_edk_abi_layout PRIVATE edk::edk)
    add_test(NAME test_edk_abi_layout COMMAND test_edk_abi_layout)

    add_executable(test_edk_text tests/test_edk_text.cpp)
    target_link_libraries(test_edk_text PRIVATE edk::edk)
    add_test(NAME test_edk_text COMMAND test_edk_text)

    add_executable(test_edk_bytes tests/test_edk_bytes.cpp)
    target_link_libraries(test_edk_bytes PRIVATE edk::edk)
    add_test(NAME test_edk_bytes COMMAND test_edk_bytes)

    add_executable(test_edk_archive tests/test_edk_archive.cpp)
    target_link_libraries(test_edk_archive PRIVATE edk::edk)
    add_test(NAME test_edk_archive COMMAND test_edk_archive)

    add_executable(test_edk_form_layout tests/test_edk_form_layout.cpp)
    target_link_libraries(test_edk_form_layout PRIVATE edk::edk)
    add_test(NAME test_edk_form_layout COMMAND test_edk_form_layout)

    add_executable(test_edk_platform tests/test_edk_platform.cpp)
    target_link_libraries(test_edk_platform PRIVATE edk::edk)
    add_test(NAME test_edk_platform COMMAND test_edk_platform)

    add_executable(test_edk_meta_json tests/test_edk_meta_json.cpp)
    target_link_libraries(test_edk_meta_json PRIVATE edk::edk)
    add_test(NAME test_edk_meta_json COMMAND test_edk_meta_json)

    add_executable(test_edk_service_registry tests/test_edk_service_registry.cpp)
    target_link_libraries(test_edk_service_registry PRIVATE edk::edk)
    add_test(NAME test_edk_service_registry COMMAND test_edk_service_registry)

    add_executable(test_edk_lib_package tests/test_lib_package.cpp)
    target_link_libraries(test_edk_lib_package PRIVATE edk::edk)
    add_test(NAME test_edk_lib_package COMMAND test_edk_lib_package)

    set(_edk_image_test_sources
        tests/test_edk_image.cpp
        tests/test_edk_image_impl.cpp)
    if (WIN32)
        list(APPEND _edk_image_test_sources tests/test_edk_image_win32.cpp)
    endif()
    add_executable(test_edk_image ${_edk_image_test_sources})
    target_link_libraries(test_edk_image PRIVATE edk::edk)
    if (WIN32)
        target_link_libraries(test_edk_image PRIVATE user32 gdi32 comctl32)
    endif()
    add_test(NAME test_edk_image COMMAND test_edk_image)

    add_executable(test_edk_image_header_only
        tests/test_edk_image_hdr_a.cpp
        tests/test_edk_image_hdr_b.cpp)
    target_link_libraries(test_edk_image_header_only PRIVATE edk::edk)
    if (WIN32)
        target_link_libraries(test_edk_image_header_only PRIVATE user32 gdi32 comctl32)
    endif()
    add_test(NAME test_edk_image_header_only COMMAND test_edk_image_header_only)

    if (MSVC)
        foreach(_t test_edk_abi_layout test_edk_text test_edk_bytes test_edk_archive test_edk_form_layout test_edk_platform test_edk_meta_json test_edk_service_registry test_edk_lib_package)
            target_compile_options(${_t} PRIVATE /utf-8 /EHsc)
        endforeach()
        foreach(_t test_edk_image test_edk_image_header_only)
            target_compile_options(${_t} PRIVATE /utf-8 /EHsc /W4)
        endforeach()
    else()
        foreach(_t test_edk_image test_edk_image_header_only)
            target_compile_options(${_t} PRIVATE -Wall -Wextra)
        endforeach()
    endif()

    if (WIN32)
        add_executable(test_edk_win32_ui
            tests/test_edk_win32_ui.cpp
            tests/test_edk_ui_handle_neutral.cpp)
        target_link_libraries(test_edk_win32_ui PRIVATE edk::edk user32 gdi32 comctl32)
        if (MSVC)
            target_compile_options(test_edk_win32_ui PRIVATE /utf-8 /EHsc /W4)
        else()
            target_compile_options(test_edk_win32_ui PRIVATE -Wall -Wextra)
        endif()
        add_test(NAME test_edk_win32_ui COMMAND test_edk_win32_ui)
    endif()
endif()
