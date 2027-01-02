cmake_minimum_required(VERSION 3.23)
project(easy_migrate LANGUAGES C CXX)

if(NOT MSVC)
  message(FATAL_ERROR "Legacy FNE conversion needs the Windows FNE host.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(IDE "${ROOT}/ide_algui/app")

set(EDK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(EOBJPARSE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(EASY_LANG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(EASY_LIBMETA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${ROOT}/eobjparse" eobjparse)
add_subdirectory("${ROOT}/easy_lang" easy_lang)
add_subdirectory("${ROOT}/easy_libmeta" easy_libmeta)

add_library(migration_support STATIC
  bridge.cpp
  declarations.cpp
  statements_reconnect.cpp
  statements_resolver.cpp
  statements_relocate.cpp
  statements.cpp
  ez_export_meta.cpp
  ez_export_forms.cpp
  ez_export.cpp
  "${IDE}/ec_core/ec_formatter.cpp"
  "${IDE}/edk_fne_host.cpp"
  "${IDE}/fne_host/fne_bridge_process.cpp"
  "${IDE}/fne_host/fne_bridge_libraries.cpp"
  "${IDE}/fne_host/fne_bridge_forms.cpp"
  "${IDE}/fne_host/fne_bridge_properties.cpp"
  "${IDE}/ide_core/ide_code_compiler.cpp"
  "${IDE}/ide_core/ide_sdk_metadata.cpp"
  "${IDE}/ide_core/ide_boundary_gate.cpp"
  "${IDE}/ide_core/ide_table_commit.cpp"
  "${IDE}/ide_core/ide_statement_env.cpp"
  "${IDE}/ide_core/ide_settings.cpp"
  "${IDE}/ide_core/ide_settings_general.cpp"
  "${IDE}/ide_core/ide_settings_libraries.cpp"
  "${IDE}/ide_core/ide_settings_ai.cpp"
  "${IDE}/ide_core/ide_project_store.cpp"
  "${IDE}/ide_core/ide_project_store_forms.cpp"
  "${IDE}/ide_core/ide_project_store_decls.cpp"
  "${IDE}/ide_core/ide_project_store_decls_module_inspect.cpp"
  "${IDE}/ide_core/ide_project_store_decls_module_stubs.cpp"
  "${IDE}/ide_core/ide_project_store_decls_module_refs.cpp"
  "${IDE}/platform/ec_sha256.cpp"
  "${IDE}/platform/win32/ec_os_win32.cpp")
target_include_directories(migration_support PUBLIC
  "${IDE}" "${ROOT}/ide_algui/algui/include" "${ROOT}/ide_algui")
target_compile_definitions(migration_support PUBLIC EASY_FNE_METADATA_ONLY NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(migration_support PUBLIC /utf-8 /Gy /bigobj)
target_link_options(migration_support INTERFACE /OPT:REF /INCREMENTAL:NO)
target_link_libraries(migration_support PUBLIC
  eobjparse::eobjparse
  easy_lang::easy_lang
  openeasy::yyjson
  easy_libmeta::easy_libmeta
  advapi32 userenv shell32)
add_executable(easy_migrate main.cpp)
target_link_libraries(easy_migrate PRIVATE migration_support)
add_executable(easy_migrate_test EXCLUDE_FROM_ALL test.cpp test_cases_ext.cpp)
target_link_libraries(easy_migrate_test PRIVATE migration_support)
