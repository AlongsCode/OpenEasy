cmake_minimum_required(VERSION 3.20)
project(eMMedia LANGUAGES CXX RC)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "eMMedia requires Windows and MSVC.")
endif()
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK headers")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")
set(implementation units/component.cpp units/mci.cpp units/capture.cpp units/mixer_midi.cpp
    units/instruments.cpp units/convert.cpp ../win32_units/native.cpp ../win32_units/appearance.cpp)
set(toolbox_res "${CMAKE_CURRENT_BINARY_DIR}/eMMedia_toolbox.res")
add_custom_command(OUTPUT "${toolbox_res}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${toolbox_res}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/toolbox.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/toolbox.rc resources/media.bmp VERBATIM)
set_source_files_properties("${toolbox_res}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
add_library(edk_dynamic SHARED library.cpp "${toolbox_res}" ${commands} ${records} ${implementation})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME eMMedia SUFFIX ".fne"
    ARCHIVE_OUTPUT_NAME eMMedia_import)
add_library(edk_static STATIC library.cpp ${commands} ${implementation})
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME eMMedia_static)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" . ../win32_units)
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=EMMediaNative
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    target_link_libraries(${target} PRIVATE user32 gdi32 comctl32 winmm msacm32 ole32 mfplat mfreadwrite mfuuid)
endforeach()


