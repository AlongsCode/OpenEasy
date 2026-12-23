cmake_minimum_required(VERSION 3.20)
project(CodeStyleEdit LANGUAGES CXX RC)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "此支持库工程使用 Windows MSVC 工具链。")
endif()

set(library_name [[CodeStyleEdit]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

file(GLOB scintilla CONFIGURE_DEPENDS "scintilla/src/*.cpp")
add_library(editor_engine OBJECT ${scintilla})
target_include_directories(editor_engine PRIVATE scintilla/include)
target_compile_definitions(editor_engine PRIVATE SCI_LEXER NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(editor_engine PRIVATE /utf-8 /EHsc /W3)

file(GLOB native CONFIGURE_DEPENDS "units/*.cpp")
set(unit_sources ${native} ../win32_units/native.cpp ../win32_units/appearance.cpp)
set(editor_res "${CMAKE_CURRENT_BINARY_DIR}/CodeStyleEdit_editor.res")
add_custom_command(OUTPUT "${editor_res}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${editor_res}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/editor.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/editor.rc resources/editor.bmp VERBATIM)
set_source_files_properties("${editor_res}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
add_library(edk_dynamic SHARED "${editor_res}" library.cpp ${commands} ${records} ${unit_sources}
    $<TARGET_OBJECTS:editor_engine>)
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "${library_name}_import")
add_library(edk_static STATIC library.cpp ${commands} ${unit_sources} $<TARGET_OBJECTS:editor_engine>)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}_static")

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/scintilla/include" "../win32_units")
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=codestyleedit
        NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    target_link_libraries(${target} PRIVATE comctl32 imm32 ole32 uuid)
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
