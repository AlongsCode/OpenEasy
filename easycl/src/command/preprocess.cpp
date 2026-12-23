#include "easyc/command/preprocess.hpp"

#include <map>

namespace easyc::command {

const CommandInfo* CompilerKeyword(u16 library, u32 index, std::optional<u16> sdkReserved) {
    if (!sdkReserved)
        return FindBuiltinCommand(library, index);
    const u16 code = *sdkReserved;
    if (!code || (code & 0x8000))  // 4263F2/426AAF: high-bit conventions still use the SDK dispatcher.
        return nullptr;
    switch (static_cast<command::ReservedCode>(code)) {
        case command::ReservedCode::And:
        case command::ReservedCode::Or:
            // 41E98B opens a short-circuit operand list only for core family 0.
            if (library != 0)
                return nullptr;
            break;
        default:
            break;
    }
    return command::FindByReserved(code);
}

void BindCompilerKeywords(std::span<program::Statement> statements,
                          const std::function<std::optional<project::LibraryCommandInfo>(u16, u32)>& lookup) {
    if (!lookup)
        return;
    std::map<std::pair<u16, u32>, std::optional<u16>> codes;
    const auto bind = [&](auto& call) {
        if (call.library >= 0xFFFC)
            return;
        const auto [it, inserted] = codes.try_emplace({call.library, call.command});
        if (inserted) {
            if (const auto info = lookup(call.library, call.command)) {
                if (!(call.library == 0 && info->reserved == 0 &&
                      (info->name.empty() || info->name == "_retired"))) {
                    it->second = info->reserved;
                }
            }
        }
        call.sdkReserved = it->second;
    };
    const auto visit = [&](const auto& self, program::Argument& arg) -> void {
        if (arg.kind == program::Argument::Kind::Call)
            bind(arg);
        for (auto& receiver : arg.receiver)
            self(self, receiver);
        for (auto& operand : arg.args)
            self(self, operand);
        for (auto& accessor : arg.accessors)
            self(self, accessor);
    };
    for (auto& statement : statements) {
        if (statement.hasCall)
            bind(statement);
        visit(visit, statement.receiver);
        for (auto& operand : statement.arguments)
            visit(visit, operand);
    }
}

}  // namespace easyc::command
