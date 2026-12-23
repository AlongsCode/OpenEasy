#pragma once

#include <edk.hpp>
#include "regex_core.hpp"

namespace abi = edk::abi;
namespace rx  = edk_lib::regex_lib;

namespace support_types {

// 类型 0「正则表达式」
using regex = edk_lib::regex_lib::RegexBox;

// 类型 1「搜索结果」
using SearchResult = edk_lib::regex_lib::SearchResult;

} // namespace support_types
