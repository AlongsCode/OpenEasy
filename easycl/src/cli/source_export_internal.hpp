#pragma once

#include "source_export.hpp"

#include <easy_lang/statement_formatter.hpp>
#include <easy_libmeta/meta_abi_view.hpp>
#include <edk/abi.hpp>
#include <edk/ids.hpp>
#include "easyc/project/events.hpp"
#include "yyjson/yyjson.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easyc::cli::source_export_detail {

using eobjparse::program::Statement;
using eobjparse::sections::Assembly;
using eobjparse::sections::ConstantValue;
using eobjparse::sections::DataType;
using eobjparse::sections::DllCommand;
using eobjparse::sections::Form;
using eobjparse::sections::FormUnit;
using eobjparse::sections::Handler;
using eobjparse::sections::ResourceConstant;
using eobjparse::sections::Variable;

std::string HexId(u32 value);
std::string LowerAsciiCopy(std::string_view input);
bool ContainsIgnoreAsciiCase(std::string_view haystack, std::string_view needleLower);
std::optional<u32> ParseFilterId(std::string_view spec);
std::string TargetKindName(const eobjparse::sections::SystemInfo* sys);
std::string FormatCharsetLabel(text::Charset charset);
std::string AssemblyKindName(const Assembly& a);
std::string FormatArrayDims(const Variable& v);
std::string QuoteEasyText(std::string_view text);
std::string FormatConstant(const ResourceConstant& c, bool preview = false);
std::string ResourceKindName(edk::ids::ResourceKind kind);
bool MatchesAssembly(const Assembly& a, std::string_view filter);
bool MatchesHandler(const Handler& h, std::string_view filter);

// 按需懒加载支持库离线元数据视图（通过 easy_libmeta::MetaAbiView 跨架构只读投影，零进程内 LoadLibrary）。
class LazySdkMetadata {
public:
    explicit LazySdkMetadata(const ExportProjectView& view,
                             bool allowLegacyCoreFallback = false,
                             const std::string& toolchainOverride = {});
    ~LazySdkMetadata();

    LazySdkMetadata(const LazySdkMetadata&) = delete;
    LazySdkMetadata& operator=(const LazySdkMetadata&) = delete;

    const edk::abi::lib_info* InfoForSlot(std::size_t slot);
    const edk::abi::lib_data_type_info* DataTypeInfo(u32 typeId, edk::abi::LibLanguage* outLang = nullptr);
    easy_lang::ResolvedCommandDisplay CommandDisplay(u16 library, u32 command);
    std::string TypeName(u32 typeId);
    std::string LibraryConstantName(u32 encodedId);
    std::string SdkElementName(u32 ownerTypeId, u32 elemId1Based);
    easy_lang::ResolvedMemberDisplay PropertyOrElementDisplay(u32 ownerTypeId, u32 index1Based);
    std::string LibraryQualifier(std::size_t slot) const;
    static bool IsCoreSyntaxCommand(u16 library, u32 command, u16 syntaxKey) noexcept;
    bool IsGlobalCommand(u16 library, u32 command);
    bool HasGlobalCommand(std::string_view nameUtf8);
    bool HasOtherGlobalCommand(u16 slot, u32 cmdId, std::string_view nameUtf8);
    bool HasOtherLibraryConst(u32 encodedId, std::string_view nameUtf8);

private:
    void EnsureGlobalIndexes();

    const ExportProjectView& view_;
    bool allowLegacyCoreFallback_ = false;
    bool globalIndexesBuilt_ = false;
    std::vector<bool> attempted_;
    std::vector<easy_libmeta::MetaAbiView> views_;
    std::vector<const edk::abi::lib_info*> infos_;
    std::unordered_map<std::string, std::vector<std::pair<u16, u32>>> globalCmdsByLow_;
    std::unordered_map<std::string, std::vector<u32>> libConstsByLow_;
    std::filesystem::path toolchainRoot_;
    std::filesystem::path libDir_;
    std::filesystem::path sourceDir_;
};

// 符号索引（变量/成员/子程序/DLL/资源常量/窗体与组件）
struct SymbolTable {
    std::map<u32, std::string> names;         // 声明 ID -> 名称
    std::map<u32, std::string> handlers;      // 子程序 ID -> 名称
    std::map<u32, std::string> dllCommands;   // DLL 命令 ID -> 名称
    std::map<u32, std::string> constants;     // 资源常量 ID -> 名称
    std::map<u32, std::string> unitsByLow24;  // (unit/form id & 0xFFFFFF) -> 名称
    std::map<u32, u32> formUnitTypes;         // unit/form id -> dataType
    std::map<u32, u32> symbolTypes;           // 声明/组件 ID -> dataType
    std::unordered_set<u32> implicitFormRoots;// 匿名根窗口组件 ID (units[0] 且名称为空)
    std::unordered_map<u32, const Handler*> handlerById;
    std::unordered_map<u32, const Assembly*> assemblyById;
    std::unordered_map<u32, const DllCommand*> dllById;
    std::unordered_map<std::string, std::vector<const Handler*>> callableHandlersByLow;
    std::unordered_map<u32, std::unordered_set<std::string>> asmHandlerNamesLow;
    std::unordered_set<std::string> localDllNamesLow;
    std::unordered_set<std::string> importedDllNamesLow;
    std::unordered_set<std::string> projectConstNamesLow;
    const eobjparse::sections::ModuleRecords* modules = nullptr;

    std::optional<std::size_t> FindModuleIndexForId(u32 id) const noexcept;
    std::string ModuleQualifierForIndex(std::size_t idx) const;
    void Populate(const ExportProjectView& view);
    const std::string* FindName(u32 id) const;
    const std::string* FindUnit(u32 id) const;
    u32 FindType(u32 id) const;
    bool IsImplicitFormRoot(u32 id) const;
};

struct RenderedHandler {
    const Handler* handler = nullptr;
    const Assembly* assembly = nullptr;
    std::string signature;
    std::vector<easy_lang::FormattedLine> lines;
    std::string decodeError;
};

class EasyclFormatResolver final : public easy_lang::StatementFormatResolver {
public:
    EasyclFormatResolver(LazySdkMetadata& sdk, const SymbolTable& symbols)
        : sdk_(sdk), symbols_(symbols) {}

    void SetCurrentAssembly(u32 asmId) const noexcept { curAsmId_ = asmId; }

    easy_lang::ResolvedCommandDisplay resolve_command(
        std::uint16_t library_slot,
        std::uint32_t command_id,
        bool has_receiver) const override;
    std::string resolve_symbol(std::uint32_t id) const override;
    std::string resolve_unit_or_form(std::uint32_t id) const override;
    std::string resolve_member(std::uint32_t owner_type, std::uint32_t member_id) const override;
    easy_lang::ResolvedMemberDisplay resolve_property(
        std::uint32_t owner_type, std::uint32_t member_id) const override;
    std::string resolve_constant(std::uint32_t const_id) const override;
    std::string resolve_library_constant(std::uint32_t encoded_id) const override;
    std::string resolve_sdk_type_element(std::uint32_t owner_type, std::uint32_t elem_id) const override;
    std::string resolve_handler(std::uint32_t handler_id) const override;
    std::string resolve_dll_command(std::uint32_t dll_id) const override;
    bool is_json_command(std::uint16_t library_slot, std::uint32_t command_id,
                         std::string* out_kind) const override;
    std::uint32_t resolve_symbol_type(std::uint32_t id) const override;
    bool is_implicit_form_root(std::uint32_t id) const override;

private:
    LazySdkMetadata& sdk_;
    const SymbolTable& symbols_;
    mutable u32 curAsmId_ = 0u;
};

easy_lang::StatementFormatOptions SourceViewFormatOptions();
easy_lang::StatementFormatOptions EzExportFormatOptions();

class SourceRenderer {
public:
    SourceRenderer(const ExportProjectView& view, LazySdkMetadata& sdk, const SymbolTable& symbols)
        : view_(view), sdk_(sdk), resolver_(sdk, symbols) {}

    std::string FormatVariableLine(const char* prefix, const Variable& v, bool includePublicFlag);
    std::string FormatHandlerSignature(const Handler& h);
    std::vector<Statement> DecodeHandlerForSource(const Handler& h, std::string& decodeError) const;
    RenderedHandler RenderHandler(const Handler& h, const Assembly* owner,
                                  const easy_lang::StatementFormatOptions& opts = SourceViewFormatOptions());
    std::vector<std::string> RenderHandlerBodyForEz(const Handler& h) const;

private:
    const ExportProjectView& view_;
    LazySdkMetadata& sdk_;
    EasyclFormatResolver resolver_;
};

// JSON 构造辅助
struct JsonDoc {
    yyjson_mut_doc* doc = nullptr;
    yyjson_mut_val* root = nullptr;

    JsonDoc();
    ~JsonDoc();
    JsonDoc(const JsonDoc&) = delete;
    JsonDoc& operator=(const JsonDoc&) = delete;

    void AddStr(yyjson_mut_val* obj, const char* key, std::string_view value) const;
    void PushStr(yyjson_mut_val* arr, std::string_view value) const;
    void AddU64(yyjson_mut_val* obj, const char* key, std::uint64_t value) const;
    void AddI64(yyjson_mut_val* obj, const char* key, std::int64_t value) const;
    void AddBool(yyjson_mut_val* obj, const char* key, bool value) const;
    std::string Write() const;
};

void PrintFormBlock(std::ostream& out, const Form& f, LazySdkMetadata& sdk,
                    const easyc::project::EventHandlers* events);

yyjson_mut_val* BuildFormJson(const JsonDoc& j, const Form& f, LazySdkMetadata& sdk,
                              const SymbolTable& symbols,
                              const easyc::project::EventHandlers* events);

}  // namespace easyc::cli::source_export_detail
