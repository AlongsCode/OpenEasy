#pragma once
#include <edk/abi.hpp>
#include "easyc/codegen/compile.hpp"
#include <filesystem>

namespace easyc::codegen {
// Each address identifies a live, validated Win32 edk::abi::lib_info for the duration of a compile.
struct Libraries {
    std::vector<const edk::abi::lib_info *> info;
    std::vector<std::filesystem::path> files;
    std::vector<std::string> descriptors;
};
} // namespace easyc::codegen
