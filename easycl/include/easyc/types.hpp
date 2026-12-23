#pragma once

// 固定宽度别名：二进制格式里一律用 u8/u16/u32/u64，不用 int/short/long。

#include <cstdint>

namespace easyc {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

}  // namespace easyc
