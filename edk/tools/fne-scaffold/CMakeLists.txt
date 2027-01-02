cmake_minimum_required(VERSION 3.20)
project(edk_fne_scaffold LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "使用 Windows MSVC 构建 FNE 工程生成器。")
endif()

add_subdirectory(../.. edk)

add_executable(fne-scaffold
    main.cpp
    probe.cpp
    classes.cpp
    components.cpp
    commands.cpp
    flags.cpp
    meta_export.cpp
    metadata.cpp
    rust_gen.cpp
    rust_gen_commands.cpp
    rust_gen_format.cpp
    rust_gen_types.cpp
    types.cpp
    ../../../easycl/src/util/text.cpp
)
add_executable(fne-scaffold-gui WIN32
    gui.cpp
    launcher.cpp
    ../../../easycl/src/util/text.cpp
)
target_link_libraries(fne-scaffold-gui PRIVATE comctl32 ole32 shell32 uuid)
target_compile_definitions(fne-scaffold-gui PRIVATE UNICODE _UNICODE)
foreach(target IN ITEMS fne-scaffold fne-scaffold-gui)
    target_link_libraries(${target} PRIVATE edk::edk)
    target_include_directories(${target} PRIVATE ../../../easycl/include ../../../eobjparse/include)
    target_compile_options(${target} PRIVATE /utf-8 /W4 /permissive-)
    target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    set_target_properties(${target} PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
endforeach()
add_custom_command(TARGET fne-scaffold POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
        "$<TARGET_FILE_DIR:fne-scaffold>/include"
    COMMAND "${CMAKE_COMMAND}" -E remove_directory
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/crates"
    COMMAND "${CMAKE_COMMAND}" -E copy
        "${CMAKE_CURRENT_SOURCE_DIR}/rust-sdk-workspace.toml"
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/Cargo.toml"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../rust/crates/edk-abi"
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/crates/edk-abi"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../rust/crates/edk-macros"
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/crates/edk-macros"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../rust/crates/edk"
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/crates/edk"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../../rust/tools"
        "$<TARGET_FILE_DIR:fne-scaffold>/rust-sdk/tools"
    VERBATIM
)
