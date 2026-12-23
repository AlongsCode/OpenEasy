#pragma once

#include "ide_code_compiler.hpp"
#include "eobjparse/project.hpp"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

struct LibraryUsageHit {
    std::string kind;        // "函数" | "组件" | "数据类型" | "常量"
    std::string symbol_name;
    std::string location;
};

[[nodiscard]] std::vector<LibraryUsageHit> find_library_usages(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    uint32_t lib_slot,
    size_t max_hits = 64);

[[nodiscard]] std::set<uint32_t> compute_used_library_slots(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk);

[[nodiscard]] std::string format_uncheck_blocked_message(
    std::string_view lib_name,
    const std::vector<LibraryUsageHit>& hits);

} // namespace easycore_ide::core
