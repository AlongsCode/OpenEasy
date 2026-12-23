# Reuse the IDE's non-UI assembly compiler and its layout parser.
set(_eproject_ide "${CMAKE_CURRENT_LIST_DIR}/../../ide_algui/app")
set(_eproject_lang "${CMAKE_CURRENT_LIST_DIR}/../../easy_lang")
set(_eproject_json "${CMAKE_CURRENT_LIST_DIR}/../../easycl/third_party/yyjson")
target_sources(eproject_core PRIVATE
  "${_eproject_lang}/src/statement_formatter.cpp"
  "${_eproject_lang}/src/statement_compiler.cpp"
  "${_eproject_ide}/ide_core/ide_code_compiler.cpp"
  "${_eproject_ide}/ide_core/ide_sdk_metadata.cpp"
  "${_eproject_ide}/ide_core/ide_boundary_gate.cpp"
  "${_eproject_ide}/ide_core/ide_table_commit.cpp"
  "${_eproject_ide}/ide_core/ide_statement_env.cpp"
  "${_eproject_ide}/ide_core/ide_project_store.cpp"
  "${_eproject_ide}/platform/ec_sha256.cpp"
  "${_eproject_ide}/platform/win32/ec_os_win32.cpp"
  "${_eproject_json}/yyjson.c")
target_include_directories(eproject_core PRIVATE "${_eproject_ide}" "${_eproject_lang}/include" "${_eproject_json}")
if(MSVC)
  target_compile_options(eproject_core PRIVATE /Gy /bigobj)
  target_link_options(edk_dynamic PRIVATE /OPT:REF /INCREMENTAL:NO)
endif()
