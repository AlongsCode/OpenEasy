cmake_minimum_required(VERSION 3.25)
project(EasyMaxCoreSetup LANGUAGES C CXX RC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
set(ALGUI_BACKEND d2d CACHE STRING "" FORCE)
set(ALGUI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ALGUI_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(ALGUI_BUILD_DECL OFF CACHE BOOL "" FORCE)
add_subdirectory(../../ide_algui/algui algui EXCLUDE_FROM_ALL)
add_custom_command(OUTPUT setup.res
  COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${CMAKE_CURRENT_BINARY_DIR}/setup.res" setup.rc
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  DEPENDS setup.rc setup.manifest ../../branding/app.ico VERBATIM)
add_custom_command(OUTPUT artwork.res
  COMMAND "${CMAKE_RC_COMPILER}" /nologo "/fo${CMAKE_CURRENT_BINARY_DIR}/artwork.res" artwork.rc
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  DEPENDS artwork.rc background.png ../../branding/mark.png VERBATIM)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/artwork.res" "${CMAKE_CURRENT_BINARY_DIR}/setup.res"
  PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
add_executable(EasyMaxCoreSetup WIN32
  main.cpp
  setup_probe.cpp
  setup_deploy.cpp
  setup_ui_theme.cpp
  setup_ui_pages.cpp
  shell.cpp
  folders.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/artwork.res"
  "${CMAKE_CURRENT_BINARY_DIR}/setup.res")
target_compile_features(EasyMaxCoreSetup PRIVATE cxx_std_23)
target_compile_definitions(EasyMaxCoreSetup PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_compile_options(EasyMaxCoreSetup PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/EHsc>")
target_include_directories(EasyMaxCoreSetup PRIVATE "${CMAKE_BINARY_DIR}")
target_link_options(EasyMaxCoreSetup PRIVATE /MANIFEST:NO /OPT:REF /OPT:ICF)
target_link_libraries(EasyMaxCoreSetup PRIVATE AlGUI::algui "${CMAKE_BINARY_DIR}/cargo/release/setup_payload.lib"
  dwmapi ole32 shell32 uuid advapi32 bcrypt ntdll userenv ws2_32 synchronization)

# Both utilities must start on a machine without any external C++ redistributables.
set(TC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../toolchain")
set(YYJSON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../ide_algui/algui/third_party/yyjson/src")
add_library(toolchain_yyjson STATIC "${YYJSON_DIR}/yyjson.c")
target_include_directories(toolchain_yyjson PUBLIC "${YYJSON_DIR}")
target_compile_options(toolchain_yyjson PRIVATE "$<$<COMPILE_LANGUAGE:C>:/utf-8;/W0>")
add_library(toolchain_net STATIC "${TC_DIR}/download.cpp")
target_compile_features(toolchain_net PUBLIC cxx_std_23)
target_compile_definitions(toolchain_net PUBLIC NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_compile_options(toolchain_net PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/EHsc>")
target_link_libraries(toolchain_net PUBLIC toolchain_yyjson shell32 ole32 winhttp wintrust crypt32 bcrypt)
set(TC_SDK_SOURCES
  "${TC_DIR}/msvc_sdk.cpp"
  "${TC_DIR}/msvc_sdk_manifest.cpp"
  "${TC_DIR}/msvc_sdk_extract.cpp")
add_executable(easy_toolchain WIN32 folders.cpp "${TC_DIR}/main.cpp"
  "${TC_DIR}/desktop.cpp" ${TC_SDK_SOURCES} "${TC_DIR}/android.cpp" "${TC_DIR}/harmony.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/setup.res")
target_link_options(easy_toolchain PRIVATE /MANIFEST:NO /OPT:REF /OPT:ICF)
target_link_libraries(easy_toolchain PRIVATE toolchain_net AlGUI::algui advapi32 uuid version msi setupapi)
add_executable(toolchain_download_test EXCLUDE_FROM_ALL "${TC_DIR}/download_test.cpp")
target_link_libraries(toolchain_download_test PRIVATE toolchain_net)
add_executable(toolchain_sdk_test EXCLUDE_FROM_ALL "${TC_DIR}/sdk_test.cpp" ${TC_SDK_SOURCES})
target_link_options(toolchain_sdk_test PRIVATE /MANIFEST:NO /OPT:REF /OPT:ICF)
target_link_libraries(toolchain_sdk_test PRIVATE toolchain_net msi setupapi)

add_executable(easy_pkg "${CMAKE_CURRENT_SOURCE_DIR}/../easy_pkg/main.cpp")
target_compile_features(easy_pkg PRIVATE cxx_std_23)
target_compile_definitions(easy_pkg PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_compile_options(easy_pkg PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/EHsc>")
target_link_options(easy_pkg PRIVATE /OPT:REF /OPT:ICF)
target_link_libraries(easy_pkg PRIVATE toolchain_yyjson winhttp bcrypt)
