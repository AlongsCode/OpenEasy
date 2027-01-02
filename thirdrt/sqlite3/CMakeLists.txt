cmake_minimum_required(VERSION 3.20)
project(edk_support_library LANGUAGES C CXX)

if(WIN32)
    if(NOT MSVC)
        message(FATAL_ERROR "Windows 构建需使用 MSVC 工具链。")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(NOT UNIX)
    message(FATAL_ERROR "此支持库工程支持 Windows MSVC 与 Linux GCC/Clang 工具链。")
endif()

set(library_name [[sqlite3]])
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

# 内嵌 SQLite 3.54.1，静态内部链接避免导出第三方符号
add_library(edk_sqlite3_engine OBJECT
    "third_party/sqlite3/edk_sqlite3_bridge.c"
)
target_compile_features(edk_sqlite3_engine PRIVATE c_std_11)
target_compile_definitions(edk_sqlite3_engine PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_DQS=3
    SQLITE_ENABLE_FTS5=1
    SQLITE_ENABLE_RTREE=1
    SQLITE_ENABLE_MATH_FUNCTIONS=1
    SQLITE_DEFAULT_MEMSTATUS=0
)
if(MSVC)
    target_compile_options(edk_sqlite3_engine PRIVATE /utf-8 /W0)
else()
    target_compile_options(edk_sqlite3_engine PRIVATE -fPIC -w)
endif()
set_target_properties(edk_sqlite3_engine PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    UNITY_BUILD OFF
    INTERPROCEDURAL_OPTIMIZATION OFF
)

set(core_sources
    sqlite3_core.cpp
    sqlite3_db.cpp
    sqlite3_table.cpp
    sqlite3_query.cpp
)
file(GLOB real_commands CONFIGURE_DEPENDS "commands/fn_*.cpp")
set(placeholder_commands "commands/reserved.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

add_library(edk_dynamic SHARED
    library.cpp
    ${core_sources}
    ${real_commands}
    ${placeholder_commands}
    ${records}
    $<TARGET_OBJECTS:edk_sqlite3_engine>
)
if(WIN32)
    set_target_properties(edk_dynamic PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${library_name}"
        SUFFIX ".fne"
        ARCHIVE_OUTPUT_NAME "${library_name}_import")
else()
    set_target_properties(edk_dynamic PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${library_name}"
        SUFFIX ".so")
    target_link_libraries(edk_dynamic PRIVATE pthread dl m)
endif()

add_library(edk_static STATIC
    library.cpp
    ${core_sources}
    ${real_commands}
    $<TARGET_OBJECTS:edk_sqlite3_engine>
)
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${library_name}_static")
if(UNIX AND NOT WIN32)
    target_link_libraries(edk_static INTERFACE pthread dl m)
endif()

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    else()
        target_compile_options(${target} PRIVATE -fPIC -Wall -Wextra)
        set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
