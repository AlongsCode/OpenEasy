#pragma once

#include <functional>

#include "easyc/command/builtin.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/project/support_library.hpp"

namespace easyc::command {

// Keep the original SDK command identity for ABI binding and use its reserved word for language semantics.
const CommandInfo* CompilerKeyword(u16 library, u32 index, std::optional<u16> sdkReserved);
inline const CommandInfo* CompilerKeyword(const auto& call) {
    return CompilerKeyword(call.library, call.command, call.sdkReserved);
}
inline bool IsCompilerKeyword(const auto& call, ReservedCode keyword) {
    const auto* info = CompilerKeyword(call);
    return info && info->reserved == ReservedValue(keyword);
}
void BindCompilerKeywords(std::span<program::Statement> statements,
                          const std::function<std::optional<project::LibraryCommandInfo>(u16, u32)>& lookup);

}  // namespace easyc::command
