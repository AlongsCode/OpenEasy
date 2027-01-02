cmake_minimum_required(VERSION 3.20)
project(CnCalendar LANGUAGES CXX)

set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    # Only the global date algorithms are portable. Do not link the two controls.
    file(GLOB calculations CONFIGURE_DEPENDS "commands/fn_Global_*.cpp")
    add_library(edk_static STATIC library.cpp units/calendar_dates.cpp units/calendar_tables.cpp ${calculations})
    target_include_directories(edk_static PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
    target_compile_features(edk_static PRIVATE cxx_std_23)
    target_precompile_headers(edk_static PRIVATE <library.hpp>)
    set_target_properties(edk_static PROPERTIES CXX_EXTENSIONS OFF PREFIX "" OUTPUT_NAME "CnCalendar_static")
    return()
endif()
if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "CnCalendar 的日期控件需要 Windows MSVC。")
endif()
enable_language(RC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")
file(GLOB calendar_sources CONFIGURE_DEPENDS "units/*.cpp")
set(sources library.cpp ${commands} ${calendar_sources}
    ../win32_units/native.cpp ../win32_units/appearance.cpp)

set(toolbox "${CMAKE_CURRENT_BINARY_DIR}/CnCalendar_toolbox.res")
add_custom_command(OUTPUT "${toolbox}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${toolbox}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/toolbox.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/toolbox.rc resources/date.bmp resources/month.bmp VERBATIM)
set_source_files_properties("${toolbox}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)

add_library(edk_dynamic SHARED "${toolbox}" ${sources} ${records})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "CnCalendar"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "CnCalendar_import")
add_library(edk_static STATIC ${sources})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "CnCalendar_static")

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}" ../win32_units)
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=cncalendar UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    target_link_libraries(${target} PRIVATE comctl32 oleaut32)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
