cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
project(EasyIdeAlGUI VERSION 0.1.0 LANGUAGES CXX C)

include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/EasyCompilerOptions.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/EasyYyjson.cmake")

easy_set_cxx_standard(20)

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

# D2D 后端不链接预编译 /MD Skia 库，全构建统一静态链接 MSVC CRT（/MT），免装 VC++ 运行库
if(MSVC AND NOT _ALGUI_WIN_BACKEND STREQUAL "skia")
  easy_enable_static_msvc_runtime()
endif()
easy_configure_directory_compiler_options(
  ZC_CPLUSPLUS
  MP
  WIN32_COMMON
  WIN32_UNICODE
  WIN10
)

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

# ---- 跨平台 JSON 依赖（yyjson）：统一提供 openeasy::yyjson（存在 algui_yyjson 时直接桥接复用） ----
easy_ensure_yyjson()

# ---- 共享基础库：easy_libmeta (离线 lib.meta.json v2) 与 easy_lang (.eproj / .ez / .ui.ez) ----
# 先引入 easy_libmeta 再引入 easy_lang，兼容当前未改动的 easy_lang/CMakeLists.txt
# （其检测到 easy_libmeta::easy_libmeta 后自动创建 INTERFACE 桥接目标，避免重复编译 yyjson.c）。
set(EASY_LIBMETA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_libmeta" "${CMAKE_CURRENT_BINARY_DIR}/easy_libmeta")

set(EASY_LANG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_lang" "${CMAKE_CURRENT_BINARY_DIR}/easy_lang")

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
easy_suppress_third_party_c_warnings(ide_zlib_inflate)

# ---- 跨平台 IDE 业务内核（不依赖 AlGUI / MFC / Win32 头文件；Windows / Linux 均可直接编译） ----
set(IDE_CORE_OS_SOURCE app/platform/posix/ec_os_posix.cpp)
if(WIN32)
  set(IDE_CORE_OS_SOURCE app/platform/win32/ec_os_win32.cpp)
endif()

add_library(easy_ide_core STATIC
  app/platform/ec_sha256.cpp
  ${IDE_CORE_OS_SOURCE}
  app/ec_core/ec_formatter.cpp
  app/ec_core/ec_formatter_context.cpp
  app/ide_core/ide_project_store.cpp
  app/ide_core/ide_project_store_lifecycle.cpp
  app/ide_core/ide_project_store_forms.cpp
  app/ide_core/ide_project_store_forms_controls.cpp
  app/ide_core/ide_project_store_decls.cpp
  app/ide_core/ide_project_store_decls_module_inspect.cpp
  app/ide_core/ide_project_store_decls_module_stubs.cpp
  app/ide_core/ide_project_store_decls_module_refs.cpp
  app/ide_core/ide_build_service.cpp
  app/ide_core/ide_build_service_diag.cpp
  app/ide_core/ide_build_service_toolchain.cpp
  app/ide_core/ide_build_service_android.cpp
  app/ide_core/ide_debug_link.cpp
  app/ide_core/ide_debug_session.cpp
  app/ide_core/ide_debug_transport.cpp
  app/ide_core/ide_debug_live_win32.cpp
  app/ide_core/ide_debug_eval.cpp
  app/ide_core/ide_debug_step_planner.cpp
  app/ide_core/ide_debug_variables.cpp
  app/ide_core/ide_code_compiler.cpp
  app/ide_core/ide_code_compiler_target.cpp
  app/ide_core/ide_code_compiler_decls.cpp
  app/ide_core/ide_lib_hint.cpp
  app/ide_core/ide_lib_hint_table.cpp
  app/ide_core/ide_sdk_metadata.cpp
  app/ide_core/ide_boundary_gate.cpp
  app/ide_core/ide_table_commit.cpp
  app/ide_core/ide_table_commit_decls.cpp
  app/ide_core/ide_statement_env.cpp
  app/ide_core/ide_statement_env_calls.cpp
  app/ide_core/ide_statement_env_live.cpp
  app/ide_core/ide_pinyin.cpp
  app/ide_core/ide_pinyin_data.cpp
  app/ide_core/ide_text_utils.cpp
  app/ide_core/ide_live_source_index.cpp
  app/ide_core/ide_completion.cpp
  app/ide_core/ide_completion_categories.cpp
  app/ide_core/ide_completion_statement.cpp
  app/ide_core/ide_hover_tip.cpp
  app/ide_core/ide_hover_tip_context.cpp
  app/ide_core/ide_hover_tip_callable.cpp
  app/ide_core/ide_hover_tip_symbols.cpp
  app/ide_core/ide_signature_help.cpp
  app/ide_core/ide_signature_help_format.cpp
  app/ide_core/ide_smart_var.cpp
  app/ide_core/ide_smart_var_context.cpp
  app/ide_core/ide_smart_var_parser.cpp
  app/ide_core/ide_settings.cpp
  app/ide_core/ide_settings_general.cpp
  app/ide_core/ide_settings_libraries.cpp
  app/ide_core/ide_settings_ai.cpp
  app/ide_core/ide_color_share.cpp
  app/ide_core/ide_productivity.cpp
  app/ide_core/ide_productivity_workspace.cpp
  app/ide_core/ide_ai_client.cpp
  app/ide_core/ide_ai_client_protocol.cpp
  app/ide_core/ide_ai_client_stream.cpp
  app/ide_core/ide_ai_client_transport.cpp
  app/ide_core/ide_ai_mcp.cpp
  app/ide_core/ide_ai_mcp_runtime.cpp
  app/ide_core/ide_updater.cpp
  app/ide_core/ide_ai_agent.cpp
  app/ide_core/ide_ai_agent_context.cpp
  app/ide_core/ide_ai_agent_tools.cpp
  app/ide_core/ide_ai_agent_tools_inspect.cpp
  app/ide_core/ide_ai_agent_tools_workspace.cpp
  app/ide_core/ide_ai_agent_edits.cpp
  app/ide_core/ide_ai_agent_edits_code.cpp
  app/ide_core/ide_lib_usage.cpp
  app/ide_core/ide_lib_trust.cpp
  app/ide_core/ide_libmeta_adapter.cpp
  app/ide_core/ide_plugin_contributes.cpp
  app/ide_core/ide_ez_project_io.cpp
  app/ide_core/ide_ez_project_io_save.cpp
  app/ide_core/ide_ez_project_io_load.cpp
  app/ide_core/ide_ez_project_io_ui_dsl.cpp
  app/ide_core/ide_module_catalog.cpp
  app/ide_core/ide_symbol_rename.cpp
  app/ide_core/ide_diff_engine.cpp
  app/ide_core/ide_git_service.cpp
  app/ide_core/ide_git_service_branches.cpp
  app/ide_core/ide_git_service_sync.cpp
  app/ide_core/ide_git_hosting.cpp
  app/ide_core/ide_git_hosting_registry.cpp
)
target_link_libraries(easy_ide_core
  PUBLIC
    eobjparse::eobjparse
    easy_lang::easy_lang
    easy_libmeta::easy_libmeta
  PRIVATE
    openeasy::yyjson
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
  app/ide_core/ide_core_selftest_project_modules_mobile.cpp
  app/ide_core/ide_core_selftest_completion.cpp
  app/ide_core/ide_core_selftest_libraries.cpp
  app/ide_core/ide_core_selftest_designer_debug_build.cpp
  app/ide_core/ide_core_selftest_compiler.cpp
  app/ide_core/ide_core_selftest_attrs_flow.cpp
  app/ide_core/ide_core_selftest_ai_wave3.cpp
  app/ide_core/ide_core_selftest_ai_multimodal.cpp
  app/ide_core/ide_core_selftest_ai_mcp_plugins.cpp
  app/ide_core/ide_core_selftest_git.cpp
)
target_link_libraries(easy_ide_core_test PRIVATE easy_ide_core openeasy::yyjson)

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
set(IDE_FNE_HOST_SOURCES app/edk_fne_host.cpp)
if(WIN32)
  set(IDE_UI_PLATFORM_SOURCE app/platform/win32/ec_platform_win32.cpp)
  list(APPEND IDE_FNE_HOST_SOURCES
    app/fne_host/fne_bridge_process.cpp
    app/fne_host/fne_bridge_libraries.cpp
    app/fne_host/fne_bridge_forms.cpp
    app/fne_host/fne_bridge_properties.cpp
  )
endif()

add_library(easy_ide_app OBJECT
  app/theme.cpp
  app/tree_icons_data.cpp
  app/tree_icons_phosphor_data.cpp
  app/ide_state_helpers.cpp
  app/ide_designer_subsystem.cpp
  app/ide_designer_tray.cpp
  app/ide_designer_canvas.cpp
  app/ide_designer_drag.cpp
  app/ide_designer_props.cpp
  app/ide_designer_selection.cpp
  app/ide_designer_provider.cpp
  app/ide_trees_theme.cpp
  app/ide_trees_theme_models.cpp
  app/ide_trees_theme_diags.cpp
  app/ide_workspace.cpp
  app/ide_workspace_intellisense.cpp
  app/ide_workspace_sig_help.cpp
  app/ide_workspace_tooltips.cpp
  app/ide_workspace_trees.cpp
  app/ide_workspace_trees_prog.cpp
  app/ide_workspace_trees_docs.cpp
  app/ide_hint_table.cpp
  app/ide_hint_table_parser.cpp
  app/ide_hint_table_parser_dt.cpp
  app/ide_hint_table_render.cpp
  app/ide_support_libs.cpp
  app/ide_support_libs_meta_cache.cpp
  app/ide_support_libs_scan.cpp
  app/ide_support_libs_sync.cpp
  app/ide_code_workspace.cpp
  app/ide_code_appearance.cpp
  app/ide_code_live_check.cpp
  app/ide_code_diag_merge.cpp
  app/ide_code_rename.cpp
  app/ide_code_tabs.cpp
  app/ide_code_intellisense.cpp
  app/ide_code_smart_var.cpp
  app/ide_conditions.cpp
  app/ide_project_io.cpp
  app/ide_project_forms.cpp
  app/ide_project_folders.cpp
  app/ide_project_diag_map.cpp
  app/ide_project_open_save.cpp
  app/ide_project_save.cpp
  app/ide_project_import_export.cpp
  app/ide_project_migrate.cpp
  app/ide_project_build_run.cpp
  app/debug/debug_subsystem.cpp
  app/ide_debugger_ui.cpp
  app/ide_debugger_telemetry.cpp
  app/ide_debugger_source_bp.cpp
  app/ide_debugger_panels.cpp
  app/ide_commands.cpp
  app/ide_commands_insert.cpp
  app/ide_commands_find.cpp
  app/ide_commands_nav.cpp
  app/ide_commands_workspace.cpp
  app/ide_context_menu.cpp
  app/ide_context_menu_nav.cpp
  app/ide_context_menu_code.cpp
  app/ide_context_menu_panels.cpp
  app/ide_context_menu_designer.cpp
  app/ide_context_menu_trees.cpp
  app/ide_chrome.cpp
  app/ide_chrome_find_bar.cpp
  app/ide_chrome_theme_worm.cpp
  app/ide_chrome_menus.cpp
  app/ide_chrome_toolbars.cpp
  app/ide_chrome_docks.cpp
  app/ide_chrome_prop_panel.cpp
  app/ide_resource_preview.cpp
  app/ide_resource_preview_inspect.cpp
  app/ide_chrome_welcome.cpp
  app/ide_launcher.cpp
  app/ide_launcher_splash.cpp
  app/ide_launcher_pages.cpp
  app/ide_win32_dsl_panel.cpp
  app/ide_mobile_designer.cpp
  app/ide_mobile_designer_canvas.cpp
  app/ide_mobile_designer_props.cpp
  app/ide_universal_designer.cpp
  app/ide_universal_designer_preview.cpp
  app/ide_universal_designer_props.cpp
  app/ide_universal_panel.cpp
  app/ide_ai_panel.cpp
  app/ai/ai_panel_bridge.cpp
  app/ai/ai_panel_bridge_hooks.cpp
  app/ai/ai_panel_bridge_host.cpp
  app/ai/ai_panel_ui.cpp
  app/ai/ai_panel_ui_media.cpp
  app/ai/ai_panel_ui_sessions.cpp
  app/ai/ai_chat_feed.cpp
  app/ai/ai_settings_dialog.cpp
  app/ai/ai_mcp_dialog.cpp
  app/ide_diff_view.cpp
  app/ide_git_panel.cpp
  app/git/git_panel_bridge.cpp
  app/git/git_panel_ui.cpp
  app/git/git_panel_ui_actions.cpp
  app/git/git_panel_ui_events.cpp
  app/git/git_cloud_dialogs.cpp
  app/ide_productivity_ui.cpp
  app/ide_productivity_dialogs.cpp
  app/ide_productivity_const_edit.cpp
  app/ide_module_quick_bar.cpp
  app/ide_module_quick_bar_model.cpp
  app/ide_module_quick_bar_ui.cpp
  app/dialogs_ide.cpp
  app/dialogs_ide_file.cpp
  app/dialogs_ide_standard.cpp
  app/dialogs_ide_editor.cpp
  app/dialogs_ide_preferences.cpp
  app/dialogs_ide_sys_config.cpp
  app/dialogs_ide_sys_config_colors.cpp
  app/dialogs_update.cpp
  app/dialogs_pkg.cpp
  app/dialogs_config.cpp
  app/dialogs_config_lib.cpp
  app/dialogs_debug.cpp
  app/dialogs_debug_module_info.cpp
  app/dialogs_debug_module_mgr.cpp
  app/dialogs_debug_build_tools.cpp
  app/dialogs_assets.cpp
  app/dialogs_assets_media.cpp
  app/dialogs_assets_input.cpp
  app/dialogs_assets_tools.cpp
  ${IDE_FNE_HOST_SOURCES}
  ${IDE_UI_PLATFORM_SOURCE}
)
target_link_libraries(easy_ide_app PUBLIC openeasy::yyjson)
target_include_directories(easy_ide_app PUBLIC
  "${CMAKE_CURRENT_BINARY_DIR}/easycore_ide_gen")

add_executable(easy_ide_algui WIN32 app/main.cpp)
set_target_properties(easy_ide_algui PROPERTIES OUTPUT_NAME "EasyLens")
target_link_libraries(easy_ide_algui PRIVATE easy_ide_app)

add_executable(easy_ide_selftest
  app/ide_selftest.cpp
  app/ide_selftest_hint_tables.cpp
  app/ide_selftest_showcase.cpp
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
    target_sources(easy_ide_app PRIVATE
      ../thirdrt/algui/library.cpp
      ../thirdrt/algui/canvas_api.cpp
      ../thirdrt/algui/canvas_draw.cpp
      ../thirdrt/algui/canvas_objects.cpp
      ../thirdrt/algui/page_navigation.cpp
      ../thirdrt/algui/desktop_ext.cpp
      ../thirdrt/algui/desktop_tray_menu.cpp
      ../thirdrt/algui/desktop_subwindow.cpp
    )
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
