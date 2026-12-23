#pragma once

#include <edk.hpp>
#include "ecalc_core.hpp"

namespace abi = edk::abi;

namespace support_types {

// 类型 0「复数运算」
using ComplexCalc = edk_lib::ecalc::Complex;

// 类型 9「大数」
using UnlNum = edk_lib::ecalc::UnlNum;

} // namespace support_types
