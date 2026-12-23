#pragma once

#include <edk/abi.hpp>

#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

namespace fne_scaffold {

namespace abi = edk::abi;

struct CommandSymbol {
    std::string function;
    std::string original;
    std::string english_fallback;
};

struct Symbols {
    std::string notify;
    std::string original_notify;
    std::vector<CommandSymbol> commands;
};

struct CommandOwner {
    std::string cppType;
    std::int32_t typeIndex = -1;
};

Symbols ReadSymbols(const abi::lib_info& library, std::wstring_view source, std::string_view stem);
std::string ReadDependentLibs(const abi::lib_info& library);
bool IsIdentifier(std::string_view name);

std::string DecodeText(std::string_view raw, abi::lang language);
std::string ReadStringList(const char* item, std::int32_t count = -1);
std::string SymbolStem(std::string name);
std::string BinaryStem(const std::filesystem::path& source);
std::string LowerAscii(std::string text);

std::string DisplayText(const char* raw, abi::lang language);
std::string CppString(const char* raw, abi::lang language);
std::string CppString(std::string_view raw, abi::lang language);
std::string ArgFlags(abi::ArgState flags);
std::string CommandFlags(abi::CommandState flags);
std::string TypeFlags(abi::DataTypeState flags);
std::string ElementFlags(abi::ElementState flags);
std::string EventFlags(abi::EventState flags);
std::string EventArgFlags(abi::EventArgState flags);
std::string PropertyFlags(abi::PropertyState flags);
std::string LibFlags(abi::LibState flags);
std::string PropertyKindName(abi::PropertyKind kind);
std::string DataTypeName(abi::data_type_t type);

void WriteLibrary(std::ostream& out, const abi::lib_info& library, const Symbols& symbols,
                  std::string_view dependent_libs, std::string_view registry_stem);
void WriteType(std::ostream& out, const abi::lib_info& library, std::int32_t type_index,
               std::string_view registry_stem);
void WriteConstant(std::ostream& out, const abi::lib_info& library, std::int32_t const_index,
                   std::string_view registry_stem);
std::vector<CommandOwner> WriteClasses(std::ostream& out, const abi::lib_info& library);
inline bool HasComponentInterface(const abi::lib_data_type_info& type) {
    return type.m_pfnGetInterface && abi::HasFlag(type.m_dwState, abi::DataTypeState::WindowUnit);
}
void WriteComponents(std::ostream& out, const abi::lib_info& library, std::string_view stem);
void WriteCommand(std::ostream& out, std::int32_t index, const abi::lib_info& library,
                  const CommandSymbol& symbol, const CommandOwner& owner,
                  std::string_view registry_stem, std::string_view source_stem);
std::string ExportLibraryMetaJson(const std::filesystem::path& source,
                                  const abi::lib_info& library,
                                  const Symbols& symbols,
                                  std::string_view dependencies,
                                  std::string_view file_stem_override = {},
                                  bool pretty = true);

} // namespace fne_scaffold
