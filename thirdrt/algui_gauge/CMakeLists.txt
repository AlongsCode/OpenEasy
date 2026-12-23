cmake_minimum_required(VERSION 3.22)
project(algui_gauge_fne LANGUAGES C CXX)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# 关键点：第三方全平台控件库【绝不】链接或打包 algui.lib！
# 只需要引入 EDK 与 AlGUI 头文件目录：
#   - 静态库 (algui_gauge_static.lib)：直接生成外部符号引用，由 EasyCL 统一解析到进程唯一的 algui_static.lib（零重定义）。
#   - 动态库 (algui_gauge.fne)：通过 <algui/algui_plugin.h> 自动转发至宿主传入的 alg_host_api 函数表（零 DLL 依赖、共享引擎）。
add_library(algui_gauge_static STATIC library.cpp)
target_compile_definitions(algui_gauge_static PRIVATE __E_STATIC_LIB ALGUI_PLUGIN_STATIC)
set_target_properties(algui_gauge_static PROPERTIES OUTPUT_NAME algui_gauge_static)

add_library(algui_gauge_fne SHARED library.cpp)
if(WIN32)
  set_target_properties(algui_gauge_fne PROPERTIES
    PREFIX "" OUTPUT_NAME algui_gauge SUFFIX .fne ARCHIVE_OUTPUT_NAME algui_gauge_import)
else()
  set_target_properties(algui_gauge_fne PROPERTIES OUTPUT_NAME algui_gauge)
endif()

foreach(t algui_gauge_static algui_gauge_fne)
  target_include_directories(${t} PRIVATE ../../edk/include ../../ide_algui/algui/include)
  target_compile_features(${t} PRIVATE cxx_std_23)
  if(MSVC)
    target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(${t} PRIVATE /utf-8 /W4)
  endif()
endforeach()
