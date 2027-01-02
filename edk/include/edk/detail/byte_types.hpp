#pragma once

#include <cstdint>
#include <span>
#include <version>

#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
#include "../bytes.hpp"
#define EDK_HAS_RICH_BYTES 1
#else
#include <vector>
#define EDK_HAS_RICH_BYTES 0
namespace edk { using bytes = std::vector<std::uint8_t>; }
#endif

namespace edk { using bytes_view = std::span<const std::uint8_t>; }
