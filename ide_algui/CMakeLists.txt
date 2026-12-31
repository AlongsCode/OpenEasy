cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
project(EasyIdeAlGUI VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 后端选择：Windows 默认使用 Direct2D（配合静态 CRT /MT，零 VC++ 运行库依赖且免携 icudtl.dat）；
# Linux x64 使用 Skia m153。如需 Windows 侧显式切回 Skia，传 -DEASY_IDE_ALGUI_BACKEND=skia。
set(EASY_IDE_ALGUI_BACKEND "AUTO" CACHE STRING "AlGUI Windows backend: AUTO (d2d on Windows), d2d, or skia")
if(WIN32)
  if(EASY_IDE_ALGUI_BACKEND STREQUAL "AUTO")
    set(_ALGUI_WIN_BACKEND "d2d")
  else()
    string(TOLOWER "${EASY_IDE_ALGUI_BACKEND}" _ALGUI_WIN_BACKEND)
  endif()
else()
  set(_ALGUI_WIN_BACKEND "skia")
endif()

if(MSVC)
  # D2D 后端不链接预编译 /MD Skia 库，全构建统一静态链接 MSVC CRT（/MT），免装 VC++ 运行库
  if(NOT _ALGUI_WIN_BACKEND STREQUAL "skia")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  add_compile_options(/utf-8 /W4 /permissive- /Zc:__cplusplus /MP)
  add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
                          WINVER=0x0A00 _WIN32_WINNT=0x0A00)
endif()

# ---- 共享前端：edk & eobjparse（与 easycl 共用同一套定义） ----
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")

# ---- AlGUI：git subtree（上游 https://gitee.com/alongscode/along），直接使用它自带的 CMakeLists ----
# 新增 GUI 源文件只需登记到 algui/CMakeLists.txt 一处。
set(EASY_IDE_ALGUI_PREBUILT_LIB "" CACHE FILEPATH "Optional path to prebuilt shared libalgui.so (pure C ABI) for Linux/POSIX builds")
set(ALGUI_SKIA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/algui/third_party/skia" CACHE PATH "Skia headers and libraries")

set(_ALGUI_BUILD_NATIVE OFF)
if(WIN32)
  set(_ALGUI_BUILD_NATIVE ON)
elseif(UNIX AND NOT APPLE AND NOT EASY_IDE_ALGUI_PREBUILT_LIB)
  if(EXISTS "${ALGUI_SKIA_ROOT}/lib/libskia.a")
    set(_ALGUI_BUILD_NATIVE ON)
  endif()
endif()

if(_ALGUI_BUILD_NATIVE)
  set(ALGUI_BACKEND "${_ALGUI_WIN_BACKEND}" CACHE STRING "AlGUI renderer: skia or Windows d2d" FORCE)
  set(ALGUI_BUILD_DEMO OFF CACHE BOOL "" FORCE)
  add_subdirectory(algui)
  message(STATUS "EasyIdeAlGUI: AlGUI backend = ${ALGUI_BACKEND}")
endif()

# ---- 跨平台 JSON 依赖（yyjson）：全构建统一复用唯一一份 0.13.0 yyjson.c，避免 MSVC 与 easy_lang / easy_libmeta / algui 符号碰撞 ----
set(_shared_yyjson_dir "${CMAKE_CURRENT_SOURCE_DIR}/../easycl/third_party/yyjson")
if(TARGET algui_yyjson)
  set_target_properties(algui_yyjson PROPERTIES
    SOURCES "${_shared_yyjson_dir}/yyjson.c"
    INTERFACE_INCLUDE_DIRECTORIES "$<BUILD_INTERFACE:${_shared_yyjson_dir}>"
  )
  if(MSVC)
    target_compile_definitions(algui_yyjson PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  set(_ide_yyjson algui_yyjson)
else()
  add_library(yyjson STATIC "${_shared_yyjson_dir}/yyjson.c")
  target_include_directories(yyjson SYSTEM PUBLIC "${_shared_yyjson_dir}")
  if(MSVC)
    target_compile_options(yyjson PRIVATE /W0 /utf-8)
    target_compile_definitions(yyjson PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(yyjson PRIVATE -w)
  endif()
  set(_ide_yyjson yyjson)
endif()

# ---- 共享基础库：easy_lang (.eproj / .ez / .ui.ez) 与 easy_libmeta (离线 lib.meta.json v2) ----
set(EASY_LANG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_lang" "${CMAKE_CURRENT_BINARY_DIR}/easy_lang")
if(TARGET easy_lang_yyjson)
  get_target_property(_ely_type easy_lang_yyjson TYPE)
  if(NOT _ely_type STREQUAL "INTERFACE_LIBRARY")
    set_target_properties(easy_lang_yyjson PROPERTIES EXCLUDE_FROM_ALL TRUE)
  endif()
  foreach(_prop IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
    get_target_property(_el_libs easy_lang ${_prop})
    if(_el_libs)
      string(REPLACE "easy_lang_yyjson" "${_ide_yyjson}" _el_libs "${_el_libs}")
      set_target_properties(easy_lang PROPERTIES ${_prop} "${_el_libs}")
    endif()
  endforeach()
endif()

set(EASY_LIBMETA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_libmeta" "${CMAKE_CURRENT_BINARY_DIR}/easy_libmeta")
if(TARGET easy_libmeta)
  get_target_property(_elm_sources easy_libmeta SOURCES)
  if(_elm_sources)
    list(FILTER _elm_sources EXCLUDE REGEX "yyjson\\.c$")
    set_target_properties(easy_libmeta PROPERTIES SOURCES "${_elm_sources}")
  endif()
  target_link_libraries(easy_libmeta PRIVATE ${_ide_yyjson})
endif()

# ---- 精简 zlib 解压子集（供自更新器纯原生解压 .zip，彻底摆脱 PowerShell 签名策略限制） ----
set(_ide_zlib_dir "${CMAKE_CURRENT_SOURCE_DIR}/../thirdrt/dp1/third_party/zlib")
add_library(ide_zlib_inflate STATIC
  "${_ide_zlib_dir}/adler32.c"
  "${_ide_zlib_dir}/crc32.c"
  "${_ide_zlib_dir}/inffast.c"
  "${_ide_zlib_dir}/inflate.c"
  "${_ide_zlib_dir}/inftrees.c"
  "${_ide_zlib_dir}/zutil.c"
)
target_include_directories(ide_zlib_inflate PUBLIC "${_ide_zlib_dir}")
if(MSVC)
  target_compile_options(ide_zlib_inflate PRIVATE /W0 /utf-8)
  target_compile_definitions(ide_zlib_inflate PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(ide_zlib_inflate PRIVATE -w)
endif()

# ---- 跨平台 IDE 业务内核（不依赖 AlGUI / MFC / Win32 头文件；Windows / Linux 均可直接编译） ----
set(IDE_CORE_OS_SOURCE app/platform/posix/ec_os_posix.cpp)
if(WIN32)
  set(IDE_CORE_OS_SOURCE app/platform/win32/ec_os_win32.cpp)
endif()

add_library(easy_ide_core STATIC
  app/platform/ec_sha256.cpp
  ${IDE_CORE_OS_SOURCE}
  app/ide_core/ide_project_store.cpp
  app/ide_core/ide_build_service.cpp
  app/ide_core/ide_debug_link.cpp
  app/ide_core/ide_debug_session.cpp
  app/ide_core/ide_code_compiler.cpp
  app/ide_core/ide_sdk_metadata.cpp
  app/ide_core/ide_boundary_gate.cpp
  app/ide_core/ide_table_commit.cpp
  app/ide_core/ide_statement_env.cpp
  app/ide_core/ide_pinyin.cpp
  app/ide_core/ide_text_utils.cpp
  app/ide_core/ide_live_source_index.cpp
  app/ide_core/ide_completion.cpp
  app/ide_core/ide_hover_tip.cpp
  app/ide_core/ide_signature_help.cpp
  app/ide_core/ide_smart_var.cpp
  app/ide_core/ide_settings.cpp
  app/ide_core/ide_color_share.cpp
  app/ide_core/ide_productivity.cpp
  app/ide_core/ide_ai_client.cpp
  app/ide_core/ide_ai_mcp.cpp
  app/ide_core/ide_updater.cpp
  app/ide_core/ide_ai_agent.cpp
  app/ide_core/ide_lib_usage.cpp
  app/ide_core/ide_lib_trust.cpp
  app/ide_core/ide_libmeta_adapter.cpp
  app/ide_core/ide_plugin_contributes.cpp
  app/ide_core/ide_ez_project_io.cpp
  app/ide_core/ide_module_catalog.cpp
  app/ide_core/ide_symbol_rename.cpp
  app/ide_core/ide_diff_engine.cpp
  app/ide_core/ide_git_service.cpp
  app/ide_core/ide_git_hosting.cpp
)
target_link_libraries(easy_ide_core
  PUBLIC
    eobjparse::eobjparse
    easy_lang::easy_lang
    easy_libmeta::easy_libmeta
  PRIVATE
    ${_ide_yyjson}
    ide_zlib_inflate
)
if(WIN32)
  target_link_libraries(easy_ide_core PRIVATE ws2_32 winhttp bcrypt crypt32)
endif()
if(UNIX AND NOT APPLE)
  find_package(Threads REQUIRED)
  target_link_libraries(easy_ide_core PUBLIC dl Threads::Threads)
endif()
target_include_directories(easy_ide_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/app"
  "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include")

add_executable(easy_ide_core_test
  app/ide_core/ide_core_selftest.cpp
  app/ide_core/ide_core_selftest_project_io.cpp
  app/ide_core/ide_core_selftest_completion.cpp
  app/ide_core/ide_core_selftest_libraries.cpp
  app/ide_core/ide_core_selftest_designer_debug_build.cpp
  app/ide_core/ide_core_selftest_compiler.cpp
  app/ide_core/ide_core_selftest_attrs_flow.cpp
  app/ide_core/ide_core_selftest_ai_wave3.cpp
  app/ide_core/ide_core_selftest_git.cpp
)
target_link_libraries(easy_ide_core_test PRIVATE easy_ide_core ${_ide_yyjson})

if(_ALGUI_BUILD_NATIVE)
# ---- AlGUI 控件演示与回归测试（IDE 侧维护，默认不参与 all） ----
if(NOT WIN32)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(EASY_IDE_X11 REQUIRED IMPORTED_TARGET x11)
endif()

add_executable(algui_roll_menu_demo_test EXCLUDE_FROM_ALL tests/roll_menu_demo_test.cpp)
if(WIN32)
  target_link_libraries(algui_roll_menu_demo_test PRIVATE algui user32 gdi32 windowscodecs)
else()
  target_link_libraries(algui_roll_menu_demo_test PRIVATE algui PkgConfig::EASY_IDE_X11)
endif()

if(WIN32)
  add_executable(algui_rich_text_compat_test EXCLUDE_FROM_ALL tests/rich_text_compat_test.cpp)
  target_link_libraries(algui_rich_text_compat_test PRIVATE algui user32 windowscodecs)
  add_executable(algui_rich_text_rtf_test EXCLUDE_FROM_ALL tests/rich_text_rtf_test.cpp)
  target_link_libraries(algui_rich_text_rtf_test PRIVATE algui user32)
  add_executable(algui_list_view_grid_test EXCLUDE_FROM_ALL tests/list_view_grid_test.cpp)
  target_link_libraries(algui_list_view_grid_test PRIVATE algui user32)
endif()

if(_ALGUI_WIN_BACKEND STREQUAL "skia")
  set(_sk_icu "${ALGUI_SKIA_ROOT}/lib/icudtl.dat")
  if(EXISTS "${_sk_icu}")
    set(_sk_test_targets algui_roll_menu_demo_test)
    if(WIN32)
      list(APPEND _sk_test_targets algui_rich_text_compat_test algui_rich_text_rtf_test algui_list_view_grid_test)
    endif()
    foreach(_test IN ITEMS ${_sk_test_targets})
      add_custom_command(TARGET ${_test} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${_sk_icu}" "$<TARGET_FILE_DIR:${_test}>/icudtl.dat")
    endforeach()
  endif()
endif()
endif() # _ALGUI_BUILD_NATIVE


# ---- 跨平台 AlGUI 易语言 IDE（Windows / Linux 原生静态编入 algui，或 Linux 经纯 C ABI 链接 libalgui.so） ----

if(_ALGUI_BUILD_NATIVE OR EASY_IDE_ALGUI_PREBUILT_LIB)
set(ec_toolbar_atlas "${CMAKE_CURRENT_SOURCE_DIR}/app/assets/toolbar_icons.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ec_toolbar_atlas}")
file(READ "${ec_toolbar_atlas}" toolbar_png HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," toolbar_png "${toolbar_png}")
configure_file(app/assets/toolbar_icons.h.in "${CMAKE_CURRENT_BINARY_DIR}/easycore_ide_gen/toolbar_icons.h" @ONLY)
set(oe_brand "${CMAKE_CURRENT_SOURCE_DIR}/../branding")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${oe_brand}/mark.png")
file(READ "${oe_brand}/mark.png" oe_mark_png HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," oe_mark_png "${oe_mark_png}")
configure_file(app/assets/title_icon.h.in "${CMAKE_CURRENT_BINARY_DIR}/easycore_ide_gen/title_icon.h" @ONLY)
include(app/embed_dialogs.cmake)

set(IDE_UI_PLATFORM_SOURCE app/platform/posix/ec_platform_posix.cpp)
if(WIN32)
  set(IDE_UI_PLATFORM_SOURCE app/platform/win32/ec_platform_win32.cpp)
endif()

add_library(easy_ide_app OBJECT
  app/ide_state_helpers.cpp
  app/ide_designer.cpp
  app/ide_designer_provider.cpp
  app/ide_trees_theme.cpp
  app/ide_workspace_trees.cpp
  app/ide_hint_table.cpp
  app/ide_support_libs.cpp
  app/ide_code_workspace.cpp
  app/ide_code_intellisense.cpp
  app/ide_code_smart_var.cpp
  app/ide_conditions.cpp
  app/ide_project_io.cpp
  app/ide_debugger_ui.cpp
  app/ide_commands.cpp
  app/ide_context_menu.cpp
  app/ide_chrome.cpp
  app/ide_launcher.cpp
  app/ide_win32_dsl_panel.cpp
  app/ide_mobile_designer.cpp
  app/ide_universal_designer.cpp
  app/ide_universal_panel.cpp
  app/ide_ai_panel.cpp
  app/ide_diff_view.cpp
  app/ide_git_panel.cpp
  app/ide_productivity_ui.cpp
  app/ide_module_quick_bar.cpp
  app/dialogs_ide.cpp
  app/dialogs_update.cpp
  app/dialogs_pkg.cpp
  app/dialogs_config.cpp
  app/dialogs_debug.cpp
  app/dialogs_assets.cpp
  app/edk_fne_host.cpp
  ${IDE_UI_PLATFORM_SOURCE}
)
target_link_libraries(easy_ide_app PUBLIC ${_ide_yyjson})
target_include_directories(easy_ide_app PUBLIC
  "${CMAKE_CURRENT_BINARY_DIR}/easycore_ide_gen")

add_executable(easy_ide_algui WIN32 app/main.cpp)
set_target_properties(easy_ide_algui PROPERTIES OUTPUT_NAME "EasyLens")
target_link_libraries(easy_ide_algui PRIVATE easy_ide_app)

add_executable(easy_ide_selftest
  app/ide_selftest.cpp
  app/ide_selftest_workspace.cpp
  app/ide_selftest_editor_ux.cpp
  app/ide_selftest_editor_flow.cpp
  app/ide_selftest_designer_project.cpp
  app/ide_selftest_e2e.cpp
  app/ide_selftest_nonwin.cpp
)
target_link_libraries(easy_ide_selftest PRIVATE easy_ide_app)

if(WIN32)
  find_program(OE_RC rc REQUIRED)
  add_custom_command(OUTPUT ide_icon.res
    COMMAND "${OE_RC}" /nologo "/fo${CMAKE_CURRENT_BINARY_DIR}/ide_icon.res" icon.rc
    WORKING_DIRECTORY "${oe_brand}"
    DEPENDS "${oe_brand}/app.ico" "${oe_brand}/icon.rc" VERBATIM)
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/ide_icon.res" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(easy_ide_algui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ide_icon.res")
  target_link_libraries(easy_ide_app PUBLIC easy_ide_core algui ole32 shell32 uuid)
  target_compile_definitions(easy_ide_app PUBLIC ALGUI_EC_BODY_FONT_UTF8="Microsoft YaHei UI")
  # 构建与当前架构一致的独立沙盒宿主（x64 -> easy_fne_host64.exe，x86 -> easy_fne_host32.exe）
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(_native_fne_host_target easy_fne_host64)
  else()
    set(_native_fne_host_target easy_fne_host32)
  endif()
  add_subdirectory(fne_bridge)
  if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    add_library(gbk_mock_fne32 SHARED EXCLUDE_FROM_ALL tests/gbk_mock_fne.cpp)
    set_target_properties(gbk_mock_fne32 PROPERTIES PREFIX "" SUFFIX ".fne")
    target_include_directories(gbk_mock_fne32 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include")
    target_link_libraries(gbk_mock_fne32 PRIVATE user32 gdi32)
  endif()
  foreach(_ide_exe IN ITEMS easy_ide_algui easy_ide_selftest)
    add_dependencies(${_ide_exe} ${_native_fne_host_target})
    if(_ALGUI_WIN_BACKEND STREQUAL "skia")
      set(_sk_icu "${ALGUI_SKIA_ROOT}/lib/icudtl.dat")
      if(EXISTS "${_sk_icu}")
        add_custom_command(TARGET ${_ide_exe} POST_BUILD
          COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_sk_icu}" "$<TARGET_FILE_DIR:${_ide_exe}>/icudtl.dat"
          COMMENT "Copy icudtl.dat next to ${_ide_exe}")
      endif()
    endif()
    # 若跨位宽沙盒宿主已构建，一并拷贝到输出目录（支持 32/64 位支持库切换）
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      foreach(_cand
        "${CMAKE_CURRENT_SOURCE_DIR}/build-fne-host32/easy_fne_host32.exe"
        "${CMAKE_CURRENT_SOURCE_DIR}/build-x86/easy_fne_host32.exe")
        if(EXISTS "${_cand}")
          add_custom_command(TARGET ${_ide_exe} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_cand}" "$<TARGET_FILE_DIR:${_ide_exe}>/easy_fne_host32.exe"
            COMMENT "Copy easy_fne_host32.exe next to ${_ide_exe}")
          break()
        endif()
      endforeach()
    else()
      foreach(_cand
        "${CMAKE_CURRENT_SOURCE_DIR}/build-x64/easy_fne_host64.exe"
        "${CMAKE_CURRENT_SOURCE_DIR}/build-fne-host64/easy_fne_host64.exe")
        if(EXISTS "${_cand}")
          add_custom_command(TARGET ${_ide_exe} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_cand}" "$<TARGET_FILE_DIR:${_ide_exe}>/easy_fne_host64.exe"
            COMMENT "Copy easy_fne_host64.exe next to ${_ide_exe}")
          break()
        endif()
      endforeach()
    endif()
  endforeach()
else()
  target_compile_definitions(easy_ide_app PUBLIC
    ALGUI_EC_BODY_FONT_UTF8="Noto Sans CJK SC")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(EASY_IDE_ERT_STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../ert/out/ert/linux-x64-glibc/libert_static.a"
        CACHE FILEPATH "Linux ERT archive for the IDE")
    if(NOT EXISTS "${EASY_IDE_ERT_STATIC}")
      message(FATAL_ERROR "Build Linux ERT first or set EASY_IDE_ERT_STATIC to libert_static.a")
    endif()
    target_sources(easy_ide_app PRIVATE ../thirdrt/algui/library.cpp)
    target_link_libraries(easy_ide_app PUBLIC "${EASY_IDE_ERT_STATIC}" Threads::Threads dl)
  endif()
  if(_ALGUI_BUILD_NATIVE)
    target_link_libraries(easy_ide_app PUBLIC easy_ide_core algui)
    foreach(_ide_exe IN ITEMS easy_ide_algui easy_ide_selftest)
      set_target_properties(${_ide_exe} PROPERTIES
        BUILD_RPATH "\$ORIGIN"
        INSTALL_RPATH "\$ORIGIN")
    endforeach()
  else()
    target_include_directories(easy_ide_app PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/algui/include")
    target_compile_definitions(easy_ide_app PUBLIC ALGUI_USE_SHARED)
    target_link_libraries(easy_ide_app PUBLIC easy_ide_core "${EASY_IDE_ALGUI_PREBUILT_LIB}")
    get_filename_component(_algui_lib_dir "${EASY_IDE_ALGUI_PREBUILT_LIB}" DIRECTORY)
    foreach(_ide_exe IN ITEMS easy_ide_algui easy_ide_selftest)
      set_target_properties(${_ide_exe} PROPERTIES
        BUILD_RPATH "\$ORIGIN;${_algui_lib_dir}"
        INSTALL_RPATH "\$ORIGIN")
    endforeach()
  endif()
endif()
endif()

# ---- 独立支持库检查器（EasyLibView.exe，复用预编译 Skia AlGUI + easy_libmeta） ----
if(_ALGUI_BUILD_NATIVE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../tools/libview/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../tools/libview" "${CMAKE_CURRENT_BINARY_DIR}/libview")
endif()
