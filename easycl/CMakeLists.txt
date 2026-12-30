cmake_minimum_required(VERSION 3.25)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(easycl LANGUAGES C CXX VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
  # /utf-8: 源码与执行字符集都用 UTF-8（源码里有中文注释与字符串）
  # /external:W0: third_party/e_sdk 等外部厂商头不产生海量 C4828/C4819 噪音
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/EHsc;/external:W0>")
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
  # Debug instantiations of the shared operation stream exceed the COFF section limit.
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Configure with the MSVC x86 developer environment")
endif()
# The program object linked by easycl is compiled from semantic LLVM IR.
find_program(EASYCL_CLANG NAMES clang HINTS "$ENV{VCINSTALLDIR}/Tools/Llvm/x64/bin" REQUIRED)
get_filename_component(EASYCL_CLANG_DIR "${EASYCL_CLANG}" DIRECTORY)
find_program(EASYCL_DLLTOOL NAMES llvm-dlltool HINTS "${EASYCL_CLANG_DIR}" REQUIRED)
add_library(easyc_codegen STATIC src/codegen/llvm/module.cpp)
target_compile_definitions(easyc_codegen PRIVATE EASYC_CODEGEN_LIBRARY _MBCS _WIN32_WINNT=0x0601)
target_include_directories(easyc_codegen PRIVATE src/codegen)
target_compile_options(easyc_codegen PRIVATE /utf-8 /wd4996 /wd4819 /wd4505)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")

# 共享跨平台基础 ABI（edk）、全 17 段 .e/.ec 解析前端（eobjparse）、
# 离线支持库元数据（easy_libmeta）与 e26 文本语言层（easy_lang）。
set(EOBJPARSE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../eobjparse" "${CMAKE_CURRENT_BINARY_DIR}/eobjparse")
set(EASY_LIBMETA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_libmeta" "${CMAKE_CURRENT_BINARY_DIR}/easy_libmeta")
set(EASY_LANG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../easy_lang" "${CMAKE_CURRENT_BINARY_DIR}/easy_lang")

# ---- 核心库：所有可测试的部分都在这里，CLI 只是薄壳 ----
add_library(easyc_core STATIC
  src/command/builtin.cpp
  src/command/preprocess.cpp
  src/config/command_line.cpp
  src/config/options.cpp
  src/config/settings.cpp
  src/config/target_spec.cpp
  src/semantics/macro_plugin.cpp
  src/semantics/preprocess.cpp
  src/program/calls.cpp
  src/program/classes.cpp
  src/program/decode.cpp
  src/program/names.cpp
  src/program/remap.cpp
  src/program/statement.cpp
  src/program/statement_index.cpp
  src/program/static_locals.cpp
  src/program/types.cpp
  src/program/variables.cpp
  src/project/compile_conditions.cpp
  src/project/entry.cpp
  src/project/events.cpp
  src/project/ez_bridge.cpp
  src/project/module_loader.cpp
  src/project/module_merge.cpp
  src/project/model.cpp
  src/project/package_functions.cpp
  src/project/reachability.cpp
  src/project/support_library.cpp
  src/rt/platform_stub.cpp
  src/rt/support_library_host.cpp
  src/semantics/checker.cpp
  src/semantics/symbols.cpp
  src/util/prompt.cpp
  src/util/reader.cpp
  src/util/text.cpp
)
target_include_directories(easyc_core PUBLIC include)
target_include_directories(easyc_core SYSTEM PUBLIC third_party)
target_link_libraries(easyc_core PUBLIC eobjparse::eobjparse easy_libmeta::easy_libmeta easy_lang::easy_lang)
target_link_libraries(easyc_codegen PRIVATE easyc_core)

# Precompile the freestanding pure-char* dynamic bootstrap (EXE + DLL, x86 + x64) once at build time
# and embed the COFF objects and system import archives directly into easycl.exe.
set(EASYCL_DYN_EXE_OBJ "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_dyn_exe_x86.obj")
set(EASYCL_DYN_DLL_OBJ "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_dyn_dll_x86.obj")
set(EASYCL_DYN_EXE_X64_OBJ "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_dyn_exe_x64.obj")
set(EASYCL_DYN_DLL_X64_OBJ "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_dyn_dll_x64.obj")
set(EASYCL_DYN_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/dynamic_bootstrap_objs.hpp")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(OUTPUT "${EASYCL_DYN_EXE_OBJ}"
  COMMAND "${EASYCL_CLANG}" --target=i686-pc-windows-msvc -O2 -mno-sse -mno-sse2 -fno-addrsig
          -ffreestanding -Wall -Wextra -Werror -DEASY_DYNAMIC_TARGET_DLL=0
          -I "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include"
          -c "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_dynamic_bootstrap.c"
          -o "${EASYCL_DYN_EXE_OBJ}"
  DEPENDS runtime/easy_dynamic_bootstrap.c ../edk/include/edk/dynamic_runtime_abi.h
  COMMENT "Compiling x86 dynamic EXE bootstrap"
  VERBATIM)
add_custom_command(OUTPUT "${EASYCL_DYN_DLL_OBJ}"
  COMMAND "${EASYCL_CLANG}" --target=i686-pc-windows-msvc -O2 -mno-sse -mno-sse2 -fno-addrsig
          -ffreestanding -Wall -Wextra -Werror -DEASY_DYNAMIC_TARGET_DLL=1
          -I "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include"
          -c "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_dynamic_bootstrap.c"
          -o "${EASYCL_DYN_DLL_OBJ}"
  DEPENDS runtime/easy_dynamic_bootstrap.c ../edk/include/edk/dynamic_runtime_abi.h
  COMMENT "Compiling x86 dynamic DLL bootstrap"
  VERBATIM)
add_custom_command(OUTPUT "${EASYCL_DYN_EXE_X64_OBJ}"
  COMMAND "${EASYCL_CLANG}" --target=x86_64-pc-windows-msvc -O2 -fno-addrsig
          -ffreestanding -Wall -Wextra -Werror -DEASY_DYNAMIC_TARGET_DLL=0
          -I "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include"
          -c "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_dynamic_bootstrap.c"
          -o "${EASYCL_DYN_EXE_X64_OBJ}"
  DEPENDS runtime/easy_dynamic_bootstrap.c ../edk/include/edk/dynamic_runtime_abi.h
  COMMENT "Compiling x64 dynamic EXE bootstrap"
  VERBATIM)
add_custom_command(OUTPUT "${EASYCL_DYN_DLL_X64_OBJ}"
  COMMAND "${EASYCL_CLANG}" --target=x86_64-pc-windows-msvc -O2 -fno-addrsig
          -ffreestanding -Wall -Wextra -Werror -DEASY_DYNAMIC_TARGET_DLL=1
          -I "${CMAKE_CURRENT_SOURCE_DIR}/../edk/include"
          -c "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_dynamic_bootstrap.c"
          -o "${EASYCL_DYN_DLL_X64_OBJ}"
  DEPENDS runtime/easy_dynamic_bootstrap.c ../edk/include/edk/dynamic_runtime_abi.h
  COMMENT "Compiling x64 dynamic DLL bootstrap"
  VERBATIM)
set(EASYCL_WIN_IMPORTS)
set(EASYCL_WIN_IMPORT_ARGS)
foreach(dll IN ITEMS kernel32 user32 msvcrt ntdll)
  set(def32 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_win32_${dll}.def")
  set(archive32 "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_win32_${dll}.lib")
  add_custom_command(OUTPUT "${archive32}"
    COMMAND "${EASYCL_DLLTOOL}" -m i386 -k -d "${def32}" -l "${archive32}"
    DEPENDS "${def32}"
    COMMENT "Generating x86 ${dll} import archive"
    VERBATIM)
  list(APPEND EASYCL_WIN_IMPORTS "${archive32}")
  list(APPEND EASYCL_WIN_IMPORT_ARGS "-D${dll}_LIB=${archive32}")

  set(def64 "${CMAKE_CURRENT_SOURCE_DIR}/runtime/easy_win64_${dll}.def")
  set(archive64 "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_win64_${dll}.lib")
  add_custom_command(OUTPUT "${archive64}"
    COMMAND "${EASYCL_DLLTOOL}" -m i386:x86-64 -d "${def64}" -l "${archive64}"
    DEPENDS "${def64}"
    COMMENT "Generating x64 ${dll} import archive"
    VERBATIM)
  list(APPEND EASYCL_WIN_IMPORTS "${archive64}")
  list(APPEND EASYCL_WIN_IMPORT_ARGS "-D${dll}_X64_LIB=${archive64}")
endforeach()
add_custom_command(OUTPUT "${EASYCL_DYN_HEADER}"
  COMMAND "${CMAKE_COMMAND}"
          "-DEXE_OBJ=${EASYCL_DYN_EXE_OBJ}"
          "-DDLL_OBJ=${EASYCL_DYN_DLL_OBJ}"
          "-DEXE_X64_OBJ=${EASYCL_DYN_EXE_X64_OBJ}"
          "-DDLL_X64_OBJ=${EASYCL_DYN_DLL_X64_OBJ}"
          ${EASYCL_WIN_IMPORT_ARGS}
          "-DOUTPUT=${EASYCL_DYN_HEADER}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_bootstrap.cmake"
  DEPENDS "${EASYCL_DYN_EXE_OBJ}" "${EASYCL_DYN_DLL_OBJ}"
          "${EASYCL_DYN_EXE_X64_OBJ}" "${EASYCL_DYN_DLL_X64_OBJ}"
          ${EASYCL_WIN_IMPORTS} cmake/embed_bootstrap.cmake
  COMMENT "Embedding x86 and x64 dynamic linker inputs"
  VERBATIM)

# ---- 可执行文件----
add_library(easyc_driver STATIC
  src/codegen/packaging/pe_resources.cpp
  src/codegen/driver/compile.cpp
  src/codegen/driver/event_binding.cpp
  src/codegen/driver/llvm_debug_map.cpp
  src/codegen/driver/module_compile.cpp
  src/codegen/driver/pe_link_utils.cpp
  src/codegen/driver/static_link.cpp
  src/codegen/driver/module_projection.cpp
  src/codegen/driver/module_properties.cpp
  src/codegen/driver/saved_statement.cpp
  src/codegen/driver/restore_statements.cpp
  "${EASYCL_DYN_HEADER}"
)
set_property(SOURCE src/codegen/driver/static_link.cpp APPEND PROPERTY OBJECT_DEPENDS "${EASYCL_DYN_HEADER}")
target_include_directories(easyc_driver PRIVATE src resources src/codegen "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(easyc_driver PUBLIC easyc_core PRIVATE easyc_codegen ole32 advapi32)
add_executable(easycl src/cli/main.cpp src/cli/source_export.cpp src/cli/mcp_server.cpp)
target_link_libraries(easycl PRIVATE easyc_driver)

find_program(EASYCL_RC rc REQUIRED)
set(resource_object "${CMAKE_CURRENT_BINARY_DIR}/easycl-resources.res")
add_custom_command(OUTPUT "${resource_object}"
  COMMAND "${EASYCL_RC}" /nologo /fo "${resource_object}" defaults.rc
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
  DEPENDS resources/defaults.rc resources/resource_ids.h ../branding/app.ico resources/default.manifest
  VERBATIM)
set_source_files_properties("${resource_object}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(easyc_driver INTERFACE "${resource_object}")

# ---- 测试 ----
enable_testing()
add_subdirectory(tests)

# The inspection commands use the same standalone SDK metadata probe as easyc.
add_executable(sdkprobe tools/sdkprobe/sdkprobe.cpp)
target_link_libraries(sdkprobe PRIVATE easyc_core)
add_dependencies(easycl sdkprobe)

# Freestanding Win64 helper for 32-bit easycl.exe to inspect lib_x64/*.fne 64-bit ABI layouts.
find_program(EASYCL_LLD_LINK NAMES lld-link HINTS "${EASYCL_CLANG_DIR}" REQUIRED)
set(EASYCL_WIN64_K32_LIB "${CMAKE_CURRENT_BINARY_DIR}/generated/easy_win64_kernel32.lib")
set(EASYCL_SDKPROBE64_OBJ "${CMAKE_CURRENT_BINARY_DIR}/generated/sdkprobe64.obj")
set(EASYCL_SDKPROBE64_EXE "${CMAKE_CURRENT_BINARY_DIR}/sdkprobe64.exe")
add_custom_command(OUTPUT "${EASYCL_SDKPROBE64_OBJ}"
  COMMAND "${EASYCL_CLANG}" --target=x86_64-pc-windows-msvc -O2 -fno-addrsig -ffreestanding
          -fno-stack-protector -mno-stack-arg-probe -Wall -Wextra -Werror
          -std=c++17 -fno-rtti -fno-exceptions "-I${CMAKE_CURRENT_SOURCE_DIR}/../edk/include"
          -c "${CMAKE_CURRENT_SOURCE_DIR}/tools/sdkprobe64/sdkprobe64.cpp"
          -o "${EASYCL_SDKPROBE64_OBJ}"
  DEPENDS tools/sdkprobe64/sdkprobe64.cpp ../edk/include/edk/abi.hpp
  COMMENT "Compiling freestanding Win64 sdkprobe64"
  VERBATIM)
add_custom_command(OUTPUT "${EASYCL_SDKPROBE64_EXE}"
  COMMAND "${EASYCL_LLD_LINK}" /NOLOGO /SUBSYSTEM:CONSOLE /MACHINE:X64 /NODEFAULTLIB
          /ENTRY:sdkprobe64_entry "/OUT:${EASYCL_SDKPROBE64_EXE}"
          "${EASYCL_SDKPROBE64_OBJ}" "${EASYCL_WIN64_K32_LIB}"
  DEPENDS "${EASYCL_SDKPROBE64_OBJ}" "${EASYCL_WIN64_K32_LIB}"
  COMMENT "Linking freestanding Win64 sdkprobe64.exe"
  VERBATIM)
add_custom_target(sdkprobe64 ALL DEPENDS "${EASYCL_SDKPROBE64_EXE}")
add_dependencies(easycl sdkprobe64)
