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

struct AutoRouteBinding {
    string method;
    string path;
};

struct AutoRouteSpec {
    u32 handlerId = 0;
    std::vector<AutoRouteBinding> bindings;
    string tags;
    bool isAsync = false;
    bool isMiddleware = false;
    bool isFallible = false;
};

string stripRouteAttrQuotes(std::string_view raw);
string joinRoutePaths(std::string_view prefix, std::string_view path);
string normalizeRouteMethod(std::string_view raw);
string normalizeRoutePattern(std::string_view path);
std::vector<string> splitRouteTagGroups(std::string_view tags);

std::optional<u32> findEnetLibraryIndex(const program::ProgramModel &model,
                                        std::span<const abi::lib_info *const> libs);

std::vector<AutoRouteSpec> collectAutoRoutes(const program::ProgramModel &model,
                                             const projection::Input &input,
                                             std::optional<u32> enetLibIdx,
                                             RecordEmitter &records,
                                             std::vector<string> &warnings);

void emitAutoRoutesSection(std::ostringstream &out,
                           const std::vector<AutoRouteSpec> &routes,
                           u32 enetLibIdx,
                           const program::ProgramModel &model,
                           const projection::Input &input,
                           std::span<const abi::lib_info *const> libs,
                           const std::vector<const char *const *> &symbols,
                           RecordEmitter &records,
                           std::set<string> &commands,
                           std::set<std::pair<u32, u32>> &usedCommands,
                           std::set<u32> &usedLibraries);

} // namespace easyc::codegen::llvm_ir::detail
