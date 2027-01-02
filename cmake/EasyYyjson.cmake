include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/EasyCompilerOptions.cmake")

# Provide the canonical openeasy::yyjson target backed by the repository's single
# vendored yyjson 0.13.0 source (easycl/third_party/yyjson/yyjson.c).
#
# Supported modes:
#   1. Standalone subprojects (e.g. easy_libmeta) and superbuilds without AlGUI
#      (e.g. easycl, or Linux IDE linking prebuilt libalgui.so):
#      creates static target `openeasy_yyjson` and aliases `openeasy::yyjson`.
#   2. Superbuilds that already added upstream `algui` (defining `algui_yyjson`):
#      repoints `algui_yyjson` cleanly to the repository's canonical yyjson 0.13.0
#      source and headers, suppresses third-party C warnings / CRT noise, and
#      exposes `openeasy::yyjson` as an ALIAS to `algui_yyjson` so only one
#      yyjson.c object is ever compiled and linked across the entire build graph.
function(easy_ensure_yyjson)
  if(TARGET openeasy::yyjson)
    return()
  endif()

  get_filename_component(_repo_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(_yyjson_dir "${_repo_root}/easycl/third_party/yyjson")
  set(_yyjson_src "${_yyjson_dir}/yyjson.c")
  if(NOT EXISTS "${_yyjson_src}")
    message(FATAL_ERROR "EasyYyjson: canonical yyjson source not found at ${_yyjson_src}")
  endif()

  if(TARGET algui_yyjson)
    set_target_properties(algui_yyjson PROPERTIES
      SOURCES "${_yyjson_src}"
      INCLUDE_DIRECTORIES "${_yyjson_dir}"
      INTERFACE_INCLUDE_DIRECTORIES "$<BUILD_INTERFACE:${_yyjson_dir}>"
      INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "$<BUILD_INTERFACE:${_yyjson_dir}>"
    )
    easy_suppress_third_party_c_warnings(algui_yyjson)
    if(TARGET algui_controls_obj)
      # Ensure AlGUI's dock control also compiles against the canonical 0.13.0 header
      # (use non-SYSTEM BEFORE so it precedes algui's own -I third_party/yyjson/src).
      target_include_directories(algui_controls_obj BEFORE PRIVATE
        "$<BUILD_INTERFACE:${_yyjson_dir}>"
      )
    endif()
    add_library(openeasy::yyjson ALIAS algui_yyjson)
  else()
    if(NOT TARGET openeasy_yyjson)
      add_library(openeasy_yyjson STATIC "${_yyjson_src}")
      set_target_properties(openeasy_yyjson PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        C_VISIBILITY_PRESET hidden
      )
      target_include_directories(openeasy_yyjson SYSTEM PUBLIC
        "$<BUILD_INTERFACE:${_yyjson_dir}>"
      )
      easy_suppress_third_party_c_warnings(openeasy_yyjson)
    endif()
    add_library(openeasy::yyjson ALIAS openeasy_yyjson)
  endif()
endfunction()
