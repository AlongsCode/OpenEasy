function(add_easyc_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE easyc_core)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

add_easyc_test(command_line_tests command_line_tests.cpp)
add_easyc_test(target_spec_tests target_spec_tests.cpp)
add_easyc_test(settings_tests settings_tests.cpp)
add_easyc_test(program_tests program_tests.cpp)
add_easyc_test(project_tests project_tests.cpp)
add_easyc_test(sema_tests
  sema_tests.cpp
  sema_test_helpers.cpp
  sema_expr_stmt_tests.cpp
  sema_attr_modern_tests.cpp
)
add_easyc_test(analysis_tests analysis_tests.cpp)
add_easyc_test(module_merge_tests module_merge_tests.cpp)

foreach(name IN ITEMS source_map_tests epk_tests saved_statement_tests)
  add_executable(${name} ${name}.cpp)
  target_include_directories(${name} PRIVATE "${CMAKE_SOURCE_DIR}/src/codegen")
  target_link_libraries(${name} PRIVATE easyc_driver easyc_core)
  add_test(NAME ${name} COMMAND ${name})
endforeach()
target_compile_definitions(epk_tests PRIVATE EASYCL_TESTS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(ez_project_tests ez_project_tests.cpp)
target_include_directories(ez_project_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/codegen")
target_compile_definitions(ez_project_tests PRIVATE
  EASYCL_TESTS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
  EASYCL_EXE_PATH="$<TARGET_FILE:easycl>"
)
target_link_libraries(ez_project_tests PRIVATE easyc_driver easyc_core)
add_dependencies(ez_project_tests easycl)
if(TARGET sdkprobe)
  add_dependencies(ez_project_tests sdkprobe)
endif()
add_test(NAME ez_project_tests COMMAND ez_project_tests)

add_executable(codegen_regression_tests
  codegen_regression_tests.cpp
  codegen_test_helpers.cpp
  codegen_inline_asm_tests.cpp
  codegen_dll_abi_tests.cpp
  codegen_compat_tests.cpp
  codegen_calling_reflect_tests.cpp
)
target_include_directories(codegen_regression_tests PRIVATE "${CMAKE_SOURCE_DIR}/src/codegen")
target_compile_definitions(codegen_regression_tests PRIVATE
  EASYCL_CLANG_PATH="${EASYCL_CLANG}"
)
target_link_libraries(codegen_regression_tests PRIVATE easyc_codegen easyc_core)
add_test(NAME codegen_regression_tests COMMAND codegen_regression_tests)
