include_guard(GLOBAL)

# Shared CMake compiler option and MSVC runtime helpers for OpenEasy projects.
# Keeps C++ standard selection explicit per project (e.g. C++20 for ide_algui /
# easy_libmeta / libview, C++23 for easycl) while unifying UTF-8, static CRT,
# warning levels, and third-party C warning suppression.

macro(easy_enable_static_msvc_runtime)
  set(_easy_rt_force FALSE)
  foreach(_easy_rt_arg IN LISTS ARGV)
    if(_easy_rt_arg STREQUAL "FORCE")
      set(_easy_rt_force TRUE)
    endif()
  endforeach()
  if(_easy_rt_force OR NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  unset(_easy_rt_force)
  unset(_easy_rt_arg)
endmacro()

macro(easy_set_cxx_standard std_version)
  set(CMAKE_CXX_STANDARD ${std_version})
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
endmacro()

function(_easy_collect_compiler_flags out_msvc_cxx out_msvc_all out_non_msvc_cxx out_defs)
  set(options
    EHSC
    ZC_CPLUSPLUS
    MP
    EXTERNAL_W0
    PEDANTIC
    WIN32_COMMON
    WIN32_UNICODE
    WIN10
    NO_CRT_SECURE_WARNINGS
  )
  cmake_parse_arguments(ARG "${options}" "" "" ${ARGN})

  set(_msvc_cxx /W4 /permissive-)
  set(_msvc_all /utf-8)
  if(ARG_EHSC)
    list(APPEND _msvc_cxx /EHsc)
  endif()
  if(ARG_ZC_CPLUSPLUS)
    list(APPEND _msvc_cxx /Zc:__cplusplus)
  endif()
  if(ARG_EXTERNAL_W0)
    list(APPEND _msvc_cxx /external:W0)
  endif()
  if(ARG_MP)
    list(APPEND _msvc_all /MP)
  endif()

  set(_non_msvc_cxx -Wall -Wextra)
  if(ARG_PEDANTIC)
    list(APPEND _non_msvc_cxx -Wpedantic)
  endif()

  set(_defs)
  if(MSVC AND ARG_NO_CRT_SECURE_WARNINGS)
    list(APPEND _defs _CRT_SECURE_NO_WARNINGS)
  endif()
  if(WIN32)
    if(ARG_WIN32_UNICODE)
      list(APPEND _defs UNICODE _UNICODE)
    endif()
    if(ARG_WIN32_COMMON)
      list(APPEND _defs NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    if(ARG_WIN10)
      list(APPEND _defs WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    endif()
  endif()

  set(${out_msvc_cxx} "${_msvc_cxx}" PARENT_SCOPE)
  set(${out_msvc_all} "${_msvc_all}" PARENT_SCOPE)
  set(${out_non_msvc_cxx} "${_non_msvc_cxx}" PARENT_SCOPE)
  set(${out_defs} "${_defs}" PARENT_SCOPE)
endfunction()

# Apply unified compiler options and definitions at directory scope
# (suitable for top-level superbuilds such as ide_algui and easycl).
function(easy_configure_directory_compiler_options)
  _easy_collect_compiler_flags(_msvc_cxx _msvc_all _non_msvc_cxx _defs ${ARGN})

  if(MSVC)
    if(_msvc_all)
      add_compile_options(${_msvc_all})
    endif()
    if(_msvc_cxx)
      add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:${_msvc_cxx}>")
    endif()
    if(_defs)
      add_compile_definitions(${_defs})
    endif()
  else()
    if(_non_msvc_cxx)
      add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:${_non_msvc_cxx}>")
    endif()
  endif()
endfunction()

# Apply unified compiler options and definitions privately to a specific target
# (suitable for reusable libraries and standalone tools such as easy_libmeta and libview).
function(easy_apply_target_compiler_options target)
  _easy_collect_compiler_flags(_msvc_cxx _msvc_all _non_msvc_cxx _defs ${ARGN})

  if(MSVC)
    if(_msvc_all)
      target_compile_options(${target} PRIVATE ${_msvc_all})
    endif()
    if(_msvc_cxx)
      target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${_msvc_cxx}>")
    endif()
    if(_defs)
      target_compile_definitions(${target} PRIVATE ${_defs})
    endif()
  else()
    if(_non_msvc_cxx)
      target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${_non_msvc_cxx}>")
    endif()
  endif()
endfunction()

# Suppress warnings and MSVC CRT deprecation noise on third-party C targets
# (e.g. yyjson, zlib inflate subset).
function(easy_suppress_third_party_c_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W0 /utf-8)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  else()
    target_compile_options(${target} PRIVATE -w)
  endif()
endfunction()
