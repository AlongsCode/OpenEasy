#pragma once

#include <cstdint>
#include <span>

#if __cplusplus >= 202302L || (defined(_MSVC_LANG) && _MSVC_LANG >= 202302L)
#include "../bytes.hpp"
#define EDK_HAS_RICH_BYTES 1
#else
#include <vector>
#define EDK_HAS_RICH_BYTES 0
namespace edk { using bytes = std::vector<std::uint8_t>; }
#endif

namespace edk { using bytes_view = std::span<const std::uint8_t>; }
