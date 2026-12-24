cmake_minimum_required(VERSION 3.20)
project(EasyLibView VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core inspection (.fne/.fnl sandbox + lib.meta.json + .ec static module parser + Win32 assoc)
add_library(easy_libview_core STATIC
  binary_deps_parser.cpp
  libview_core.cpp
  ec_module_core.cpp
  fne_sandbox_client.cpp
  win_assoc.cpp
)
target_include_directories(easy_libview_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../edk/include"
)
target_link_libraries(easy_libview_core PUBLIC
  easy_libmeta::easy_libmeta
  eobjparse::eobjparse
)
if(WIN32)
  target_link_libraries(easy_libview_core PUBLIC comdlg32 shell32 advapi32)
endif()

# Flagship AlGUI Showcase Desktop Executable (bin/EasyLibView.exe)
if(TARGET algui)
  add_executable(easy_libview WIN32
    main.cpp
    libview_ui.cpp
    libview_ui_draw.cpp
    libview_ui_ec_draw.cpp
  )
  set_target_properties(easy_libview PROPERTIES OUTPUT_NAME "EasyLibView")
  target_link_libraries(easy_libview PRIVATE easy_libview_core algui)
  if(WIN32)
    target_link_libraries(easy_libview PRIVATE shell32 comdlg32)
    set(_lv_brand "${CMAKE_CURRENT_SOURCE_DIR}/../../branding")
    if(EXISTS "${_lv_brand}/icon.rc" AND EXISTS "${_lv_brand}/app.ico")
      find_program(LV_RC rc REQUIRED)
      add_custom_command(OUTPUT libview_icon.res
        COMMAND "${LV_RC}" /nologo "/fo${CMAKE_CURRENT_BINARY_DIR}/libview_icon.res" icon.rc
        WORKING_DIRECTORY "${_lv_brand}"
        DEPENDS "${_lv_brand}/app.ico" "${_lv_brand}/icon.rc" VERBATIM)
      set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/libview_icon.res"
        PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
      target_sources(easy_libview PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/libview_icon.res")
    endif()
    if(ALGUI_BACKEND STREQUAL "skia" AND DEFINED ALGUI_SKIA_ROOT AND EXISTS "${ALGUI_SKIA_ROOT}/lib/icudtl.dat")
      add_custom_command(TARGET easy_libview POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${ALGUI_SKIA_ROOT}/lib/icudtl.dat" "$<TARGET_FILE_DIR:easy_libview>/icudtl.dat")
    endif()
  endif()
endif()

# Unit & live 32/64-bit sandbox + .ec module integration tests
add_executable(easy_libview_test libview_test.cpp)
target_link_libraries(easy_libview_test PRIVATE easy_libview_core)
