#pragma once

#include "scaffold.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fne_scaffold::rust_detail {

inline constexpr int kMaxTableSize = 65535;

struct TextDefaultPatch {
    int index = 0;
    std::string utf8_text;
};

struct GeneratedType {
    std::string mod_name;
    bool has_text_defaults = false;
    std::string component_export_symbol;
};

struct TypesSummary {
    std::vector<GeneratedType> items;
    bool any_text_defaults = false;
    std::vector<std::string> component_export_symbols;
};

struct GeneratedCommand {
    std::string mod_name;
    bool has_text_defaults = false;
    bool is_typed = false;
};

struct CommandsSummary {
    std::vector<GeneratedCommand> items;
    bool any_text_defaults = false;
};

std::ofstream OpenOutput(const std::filesystem::path& path);
void CheckTable(std::string_view name, int count, const void* data);

std::string MakeUniqueModName(std::string_view raw,
                              std::string_view fallback_prefix,
                              std::int32_t index,
                              std::unordered_set<std::string>& used);
std::string MakeRustCrateName(std::string_view binary_stem);
std::string MakeRustIdent(std::string_view raw, std::string_view fallback);
std::string MakeRustParamIdent(const char* raw,
                               abi::lang language,
                               int pos,
                               std::unordered_set<std::string>& used);
bool RemovePrefix(std::string& name, std::string_view prefix);

std::string RustStringLiteral(std::string_view utf8);
std::string DecodedStr(const char* raw, abi::lang language);
std::string RustLit(const char* raw, abi::lang language);
std::string RustCStr(const char* raw, abi::lang language);
std::string RustDouble(double value);
std::string RustIsize(std::intptr_t value);

std::string RustArgFlags(abi::ArgState flags, std::string_view prefix = {});
std::string RustCommandFlags(abi::CommandState flags, std::string_view prefix = {});
std::string RustDataTypeFlags(abi::DataTypeState flags, std::string_view prefix = {});
std::string RustElementFlags(abi::ElementState flags, std::string_view prefix = {});
std::string RustEventFlags(abi::EventState flags, std::string_view prefix = {});
std::string RustEventArgFlags(abi::EventArgState flags, std::string_view prefix = {});
std::string RustPropertyFlags(abi::PropertyState flags, std::string_view prefix = {});
std::string RustLibFlags(abi::LibState flags, std::string_view prefix = {});
std::string RustCommandLevel(abi::level level, std::string_view prefix = {});
std::string RustCommandLevelAttr(abi::level level);
std::string RustConstType(abi::ConstType type, std::string_view prefix = {});
std::string RustPropertyKind(abi::PropertyKind kind, std::string_view prefix = {});
std::string RustDataType(abi::data_type_t type,
                         const abi::lib_info& library,
                         std::string_view prefix = {});

void WriteConstantsRs(const std::filesystem::path& root, const abi::lib_info& library);
TypesSummary WriteTypesDir(const std::filesystem::path& root,
                           const abi::lib_info& library,
                           std::string_view rust_stem,
                           std::unordered_set<std::string>& used_export_symbols);

std::vector<int> ComputeCommandOwners(const abi::lib_info& library);
CommandsSummary WriteCommandsDir(const std::filesystem::path& root,
                                 const abi::lib_info& library,
                                 const Symbols& symbols,
                                 const std::vector<int>& owners,
                                 const std::vector<GeneratedType>& types,
                                 std::string_view stem);

} // namespace fne_scaffold::rust_detail
