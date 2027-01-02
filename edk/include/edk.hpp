// C++20 易语言支持库 SDK 入口，聚合核心公共头与 edk/detail/ 标准子头。
// 支持集中式 consteval 命令表（edk::cmd_table）与分文件链接段收集（EDK_AUTO_LIBRARY），
// 同源构建动态 .fne 与静态 _static.lib / lib*_static.a。
#pragma once

#if !defined(__cplusplus) || (__cplusplus < 202002L && (!defined(_MSVC_LANG) || _MSVC_LANG < 202002L))
#error "edk.hpp requires C++20 (/std:c++20 or -std=c++20)."
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "edk/utils.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "edk/form_layout.hpp"
#include "edk/text.hpp"
#include "edk/archive.hpp"

#include "edk/detail/host_bridge.hpp"
#include "edk/detail/param_types.hpp"
#include "edk/detail/compound_abi.hpp"
#include "edk/detail/marshaller.hpp"
#include "edk/detail/cmd_builders.hpp"
#include "edk/detail/modular_registry.hpp"
