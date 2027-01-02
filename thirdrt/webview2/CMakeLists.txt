cmake_minimum_required(VERSION 3.20)
project(WebView2 LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "webview2 使用 Windows MSVC 工具链。")
endif()

set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include" CACHE PATH "EDK 头文件目录")
set(WEBVIEW2_SDK_ROOT "" CACHE PATH "Microsoft.Web.WebView2 NuGet 包的解压目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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

set(webview2_native "${WEBVIEW2_SDK_ROOT}/build/native")
set(webview2_arch "x64")
if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(webview2_arch "x86")
endif()
set(webview2_loader "${webview2_native}/${webview2_arch}/WebView2LoaderStatic.lib")
if(NOT EXISTS "${webview2_native}/include/WebView2.h" OR NOT EXISTS "${webview2_loader}")
    message(FATAL_ERROR "WEBVIEW2_SDK_ROOT 缺少当前平台的 WebView2 SDK。")
endif()

set(webview2_sources "${CMAKE_CURRENT_SOURCE_DIR}/webview2.cpp")

add_library(edk_dynamic SHARED ${webview2_sources})
set_target_properties(edk_dynamic PROPERTIES
    PREFIX ""
    OUTPUT_NAME "webview2"
    SUFFIX ".fne"
    ARCHIVE_OUTPUT_NAME "webview2_import"
    INTERPROCEDURAL_OPTIMIZATION OFF)
target_include_directories(edk_dynamic PRIVATE
    "${EDK_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${webview2_native}/include")
target_compile_options(edk_dynamic PRIVATE /Od /GS- /GR- /EHs-c- /utf-8 /DUNICODE /D_UNICODE)
target_compile_definitions(edk_dynamic PRIVATE WEBVIEW2_STATIC_LOADER)
target_compile_features(edk_dynamic PRIVATE cxx_std_17)
target_link_options(edk_dynamic PRIVATE /EXPORT:GetNewInf)
target_link_libraries(edk_dynamic PRIVATE "${webview2_loader}" kernel32 user32 gdi32 ole32 oleaut32 shell32 shlwapi advapi32 comdlg32 libucrt libvcruntime)

set_source_files_properties("${webview2_loader}" PROPERTIES EXTERNAL_OBJECT TRUE)
add_library(edk_static STATIC ${webview2_sources} "${webview2_loader}")
set_target_properties(edk_static PROPERTIES
    PREFIX ""
    OUTPUT_NAME "webview2_static"
    INTERPROCEDURAL_OPTIMIZATION OFF)
target_include_directories(edk_static PRIVATE
    "${EDK_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${webview2_native}/include")
target_compile_options(edk_static PRIVATE /Od /GS- /GR- /EHs-c- /utf-8 /DUNICODE /D_UNICODE)
target_compile_definitions(edk_static PRIVATE WEBVIEW2_STATIC_LOADER)
target_compile_features(edk_static PRIVATE cxx_std_17)
