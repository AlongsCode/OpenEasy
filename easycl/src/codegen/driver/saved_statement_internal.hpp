#pragma once

#include "saved_statement.hpp"
#include "easy_lang/statement_compiler.hpp"
#include "easyc/util/library_text.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace easyc::codegen::saved_statement_detail {

namespace abi = edk::abi;

struct Names {
    const program::ProgramModel &program;
    const program::Handler &handler;
    const eobjparse::sections::ProgramResource &resources;
    const std::vector<const abi::lib_info *> &libraries;
    text::Charset sourceCharset;
    const std::map<u32, std::string> &importedHandlers;
    const std::set<u32> *importedPublicHandlers = nullptr;
    const ImportedDeclarationVisibility *importedDecls = nullptr;
    project::TargetAvailability target;
    std::string lastName;
    const std::vector<eobjparse::universal::Control> &controls;
    bool referencedControl = false;
    std::string unresolvedReference;
};

template <class T>
inline void append(edk::bytes &out, T value) {
    out.append(&value, sizeof(value));
}

inline bool same(std::string_view name, std::string_view candidate) {
    const auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int(c); };
    return std::ranges::equal(name, candidate, {}, fold, fold);
}

template <class Record>
inline bool sdkName(std::string_view name, const Record &record, const abi::lib_info &library) {
    const auto matches = [&](const char *bytes) {
        return bytes && same(name, text::DecodeLibraryText(bytes, library.m_nLanguage));
    };
    return matches(record.m_szName) || matches(record.m_szEgName);
}

inline u32 sdkType(u32 type, size_t lib) {
    return type && !(type >> 16) ? u32((lib + 1) << 16) | type : type;
}

template <class T>
inline void addCandidate(const T *&candidate, const T &found, std::string_view name) {
    if (candidate)
        throw std::runtime_error("名称“" + std::string(name) + "”存在多个同名定义，请使用 程序集名::名称 或 模块名::名称 明确指定");
    candidate = &found;
}

const abi::lib_data_type_info *sdkRecord(Names &ctx, u32 type);
u32 resolveFontType(Names &ctx, u32 defaultType = abi::kFontDataType);
edk::bytes defaultValue(const abi::arg_info &arg, abi::lang language, text::Charset sourceCharset);
void fillVariableArrayInfo(const program::Variable &v, bool isParam,
                           bool &isArray, u8 &arrayDims) noexcept;
easy_lang::ResolvedCall sdkCall(Names &ctx, size_t l, int i);
easy_lang::ResolvedCall handlerCall(const program::Handler &h);
easy_lang::ResolvedCall dllCall(const program::DllCommand &d);
bool matchesLibraryQualifier(const Names &ctx, size_t l, std::string_view qualifier);
bool matchesModuleQualifier(const Names &ctx, u32 declId, std::string_view primaryName,
                            const std::map<u32, std::vector<std::string>> *perIdAliases,
                            std::string_view qualifier);
std::optional<easy_lang::ResolvedCall> findClassMethod(Names &ctx, u32 startOwner,
                                                       std::string_view name, bool allowProtected);
u32 constantValueType(eobjparse::sections::ConstantValue::Kind kind) noexcept;
u32 libConstValueType(abi::ConstType kind) noexcept;

template <class List>
inline std::optional<easy_lang::ResolvedReference> variable(const List &list, std::string_view name, bool isParam) {
    const typename List::value_type *candidate = nullptr;
    for (const auto &v : list)
        if (same(name, v.name))
            addCandidate(candidate, v, name);
    if (!candidate)
        return std::nullopt;
    easy_lang::ResolvedReference out;
    out.id = candidate->id;
    out.type = candidate->type ? candidate->type : abi::sdt_int;
    fillVariableArrayInfo(*candidate, isParam, out.is_array, out.array_dims);
    return out;
}

class EasyclStatementCompileEnv final : public easy_lang::StatementCompileEnv {
public:
    explicit EasyclStatementCompileEnv(Names &names) noexcept : ctx(names) {}

    std::optional<easy_lang::ResolvedCall> find_call(std::string_view name_utf8,
                                                     std::string &out_error) override;
    std::optional<easy_lang::ResolvedCall> resolve_syntax_call(uint16_t syntax_key,
                                                               std::string &out_error) override;
    std::optional<easy_lang::ResolvedCall> resolve_json_ctor(bool is_array,
                                                             std::string &out_error) override;
    std::optional<easy_lang::ResolvedReference> find_reference(std::string_view name_utf8,
                                                               bool is_assignment_lhs,
                                                               bool speculative,
                                                               std::string &out_error) override;
    std::optional<easy_lang::ResolvedMember> find_member(uint32_t owner_type,
                                                         std::string_view member_utf8,
                                                         bool is_assignment_lhs,
                                                         bool speculative,
                                                         std::string &out_error) override;
    std::optional<easy_lang::ResolvedCall> find_member_call(uint32_t owner_type,
                                                            std::string_view method_utf8,
                                                            std::string &out_error) override;
    std::optional<easy_lang::ResolvedCall> find_owner_call(uint32_t owner_type,
                                                           std::string_view method_utf8,
                                                           std::string &out_error) override;
    std::optional<easy_lang::ResolvedConstant> resolve_constant(std::string_view name_utf8,
                                                                std::string &out_error) override;
    std::optional<uint32_t> resolve_subprogram_address(std::string_view name_utf8,
                                                       std::string &out_error) override;
    [[nodiscard]] uint32_t current_handler_return_type() const override {
        return ctx.handler.resultType;
    }

private:
    Names &ctx;
};

} // namespace easyc::codegen::saved_statement_detail
