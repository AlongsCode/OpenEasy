cmake_minimum_required(VERSION 3.20)
project(HtmlView LANGUAGES CXX RC)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "HtmlView 使用 Windows MSVC 工具链。")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)
set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(WEBVIEW2_SDK_ROOT "" CACHE PATH "Microsoft.Web.WebView2 NuGet 包的解压目录")

if(NOT WEBVIEW2_SDK_ROOT)
    set(webview2_version "1.0.3650.58")
    set(webview2_name "microsoft.web.webview2.${webview2_version}")
    set(webview2_url "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/${webview2_version}/${webview2_name}.nupkg")
    set(webview2_archive "${CMAKE_CURRENT_BINARY_DIR}/${webview2_name}.zip")
    set(WEBVIEW2_SDK_ROOT "${CMAKE_CURRENT_BINARY_DIR}/webview2-${webview2_version}")
    if(NOT EXISTS "${WEBVIEW2_SDK_ROOT}/build/native/include/WebView2.h")
        file(DOWNLOAD "${webview2_url}" "${webview2_archive}"
            EXPECTED_HASH SHA256=911a472128c82ac8baa0c486c23342cc9dd6e7dc50d754e676726642ca065c60
            TLS_VERIFY ON
            TIMEOUT 90)
        file(MAKE_DIRECTORY "${WEBVIEW2_SDK_ROOT}")
        file(ARCHIVE_EXTRACT INPUT "${webview2_archive}" DESTINATION "${WEBVIEW2_SDK_ROOT}")
    endif()
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(webview2_arch x64)
else()
    set(webview2_arch x86)
endif()
set(webview2_native "${WEBVIEW2_SDK_ROOT}/build/native")
set(webview2_loader "${webview2_native}/${webview2_arch}/WebView2LoaderStatic.lib")
if(NOT EXISTS "${webview2_native}/include/WebView2.h" OR NOT EXISTS "${webview2_loader}")
    message(FATAL_ERROR "WEBVIEW2_SDK_ROOT 缺少当前平台的 WebView2 SDK。")
endif()

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")
set(unit_sources units/viewer.cpp units/browser.cpp units/archive.cpp
    ../win32_units/native.cpp ../win32_units/appearance.cpp)

set(toolbox "${CMAKE_CURRENT_BINARY_DIR}/HtmlView_toolbox.res")
add_custom_command(OUTPUT "${toolbox}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${toolbox}" "${CMAKE_CURRENT_SOURCE_DIR}/resources/toolbox.rc"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS resources/toolbox.rc resources/toolbox.bmp VERBATIM)
set_source_files_properties("${toolbox}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)

add_library(edk_dynamic SHARED "${toolbox}" library.cpp ${commands} ${records} ${unit_sources})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "HtmlView"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "HtmlView_import")
target_link_libraries(edk_dynamic PRIVATE "${webview2_loader}")

# 静态库直接合并官方 loader，供 easycl 直接调用 MSVC 链接器时使用。
set_source_files_properties("${webview2_loader}" PROPERTIES EXTERNAL_OBJECT TRUE)
add_library(edk_static STATIC library.cpp ${commands} ${unit_sources} "${webview2_loader}")
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "HtmlView_static")

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}"
        "${webview2_native}/include" "../win32_units")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_definitions(${target} PRIVATE THIRDRT_UNIT_NAMESPACE=htmlview UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    target_link_libraries(${target} PRIVATE comctl32 ole32 oleaut32 shlwapi version uuid)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
