cmake_minimum_required(VERSION 3.20)
project(EVectorAFrame LANGUAGES C CXX RC)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "此支持库使用 Windows MSVC 工具链。")
endif()
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

# Reuse the zlib already used by the scanner support library.
set(zlib "${CMAKE_CURRENT_SOURCE_DIR}/../dp1/third_party/zlib")
add_library(eva_zlib OBJECT
    "${zlib}/deflate.c" "${zlib}/compress.c" "${zlib}/trees.c"
    "${zlib}/adler32.c" "${zlib}/crc32.c" "${zlib}/inffast.c"
    "${zlib}/inflate.c" "${zlib}/inftrees.c" "${zlib}/uncompr.c" "${zlib}/zutil.c")
target_include_directories(eva_zlib PRIVATE "${zlib}")
# Use a private zlib namespace even if an application links both dp1 and EVectorAFrame.
file(READ "${zlib}/dp1_zprefix.h" zsymbols)
string(REPLACE "edk_dp1_z_" "edk_eva_z_" zsymbols "${zsymbols}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/eva_zprefix.h" "${zsymbols}")
target_compile_definitions(eva_zlib PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_options(eva_zlib PRIVATE "/FI${CMAKE_CURRENT_BINARY_DIR}/eva_zprefix.h")
set_source_files_properties(units/eva.cpp units/swf.cpp PROPERTIES COMPILE_OPTIONS "/FI${CMAKE_CURRENT_BINARY_DIR}/eva_zprefix.h" SKIP_PRECOMPILE_HEADERS ON)
target_compile_features(eva_zlib PRIVATE c_std_11)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")
set(playback units/playback.cpp units/eva.cpp units/swf.cpp ../win32_units/native.cpp ../win32_units/appearance.cpp)
set(toolbox_res "${CMAKE_CURRENT_BINARY_DIR}/EVectorAFrame_toolbox.res")
add_custom_command(OUTPUT "${toolbox_res}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${toolbox_res}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/toolbox.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/toolbox.rc resources/animation.bmp VERBATIM)
set_source_files_properties("${toolbox_res}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
add_library(edk_dynamic SHARED "${toolbox_res}" library.cpp ${playback} ${commands} ${records} $<TARGET_OBJECTS:eva_zlib>)
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME EVectorAFrame
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME EVectorAFrame_import)
add_library(edk_static STATIC library.cpp ${playback} ${commands} $<TARGET_OBJECTS:eva_zlib>)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME EVectorAFrame_static)

foreach(target edk_dynamic edk_static)
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=EVectorAFrame_native
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN support_components=eva_components)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" ../win32_units "${zlib}")
    target_link_libraries(${target} PRIVATE comctl32 user32 gdi32)
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
