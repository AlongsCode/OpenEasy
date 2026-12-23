#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace eobjparse::crypto {

using Md5Digest = std::array<std::uint8_t, 16>;

[[nodiscard]] Md5Digest Md5(std::span<const std::uint8_t> data);

} // namespace eobjparse::crypto
