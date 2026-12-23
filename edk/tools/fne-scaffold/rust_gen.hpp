#pragma once

#include "scaffold.hpp"

#include <filesystem>
#include <string_view>

namespace fne_scaffold {

void WriteRustProject(const std::filesystem::path& source,
                      const std::filesystem::path& destination,
                      const std::filesystem::path& rust_sdk,
                      const abi::lib_info& library,
                      const Symbols& symbols,
                      std::string_view dependencies);

} // namespace fne_scaffold
