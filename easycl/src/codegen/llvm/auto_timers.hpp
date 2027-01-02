#pragma once

#include "llvm/records.hpp"
#include <cstdint>
#include <optional>
#include <ostream>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

struct AutoTimerSpec {
    u32 handlerId = 0;
    int64_t intervalMs = 0;
    bool isAsync = false;
    bool returnsBool = false;
};

bool isAutoTimerAttrName(std::string_view name);
std::optional<int64_t> parseAutoTimerIntervalMs(std::string_view raw);

std::vector<AutoTimerSpec> collectAutoTimers(const program::ProgramModel &model,
                                             const projection::Input &input,
                                             RecordEmitter &records);

void emitAutoTimersSection(std::ostream &out,
                           const std::vector<AutoTimerSpec> &specs,
                           const program::ProgramModel &model,
                           std::span<const abi::lib_info *const> libs,
                           std::span<const char *const *const> symbols,
                           const RecordEmitter &records,
                           std::set<std::string> &commands,
                           std::set<std::pair<u32, u32>> &usedCommands,
                           std::set<u32> &usedLibraries,
                           bool isUniversalApp);

} // namespace easyc::codegen::llvm_ir::detail
