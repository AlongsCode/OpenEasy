#pragma once

#include "llvm/records.hpp"
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easyc::codegen::llvm_ir::detail {

struct AutoRpcSpec {
    enum class Kind { Method, Middleware, Event };
    u32 handlerId = 0;
    Kind kind = Kind::Method;
    std::vector<string> keys;      // Method: full method names; Middleware: prefix strings
    std::vector<int> eventKinds;   // Event: 0=上线, 1=断开, 2=消息
    bool isAsync = false;
    bool isFallible = false;
};

std::optional<u32> findExmlrpcLibraryIndex(const program::ProgramModel &model,
                                           std::span<const abi::lib_info *const> libs);
string joinRpcMethodName(std::string_view servicePrefix, std::string_view method);
int parseRpcEventKind(std::string_view raw);
bool matchesErpcServiceAttr(std::string_view name);
bool matchesErpcMethodAttr(std::string_view name);
bool matchesErpcMiddlewareAttr(std::string_view name);
bool matchesErpcEventAttr(std::string_view name);

std::vector<AutoRpcSpec> collectAutoRpc(const program::ProgramModel &model,
                                        const projection::Input &input,
                                        std::optional<u32> exmlrpcLibIdx,
                                        RecordEmitter &records,
                                        std::vector<string> &warnings);

void emitAutoRpcSection(std::ostringstream &out,
                        const std::vector<AutoRpcSpec> &specs,
                        u32 exmlrpcLibIdx,
                        const program::ProgramModel &model,
                        std::span<const abi::lib_info *const> libs,
                        const std::vector<const char *const *> &symbols,
                        RecordEmitter &records,
                        std::set<string> &commands,
                        std::set<std::pair<u32, u32>> &usedCommands,
                        std::set<u32> &usedLibraries);

} // namespace easyc::codegen::llvm_ir::detail
