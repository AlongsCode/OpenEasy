#pragma once

#include <expected>
#include <span>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::archive {

[[nodiscard]] std::expected<Archive, Diagnostic> ReadArchive(std::span<const u8> file);
[[nodiscard]] std::expected<Archive, Diagnostic> ReadArchive(const bytes& file);

} // namespace eobjparse::archive
