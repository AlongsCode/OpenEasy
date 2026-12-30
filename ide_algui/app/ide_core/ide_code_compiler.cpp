#include "ide_code_compiler_internal.hpp"
#include "ide_universal_symbols.hpp"

#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/conditional_flow.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace {

bool repeatable_attribute(const SdkMetadataIndex& sdk, std::string_view name) {
    if (const auto* schema = sdk.find_attr_schema(name))
        return (schema->flags & static_cast<uint16_t>(edk::attrs::SchemaFlags::Repeatable)) != 0;
    // 缺库时仍允许编辑已有的多路由声明。
    return eobjparse::sections::IsEnableCondition(name) ||
           name == "GET" || name == "POST" || name == "PUT" || name == "DELETE" ||
           name == "PATCH" || name == "HEAD" || name == "OPTIONS" || name == "ANY" ||
           name == "路由" || name == "中间件" || name == "route" || name == "middleware" ||
           name == "eRPC方法" || name == "eRPC中间件" || name == "eRPC事件" ||
           name == "erpc_method" || name == "erpc_middleware" || name == "erpc_event" ||
           name == "RPC方法" || name == "RPC中间件" || name == "RPC事件" ||
           name == "RpcMethod" || name == "RpcMiddleware" || name == "RpcEvent";
}

bool validate_condition(std::string_view name, std::string_view value,
                        eobjparse::sections::AttrTargetKind kind, int32_t line, CodeCommitResult& out) {
    using namespace eobjparse::sections;
    if (!IsEnableCondition(name)) return true;
    if (kind == AttrTargetKind::Param || kind == AttrTargetKind::DllParam ||
        kind == AttrTargetKind::Member || kind == AttrTargetKind::Unknown) {
        out.diagnostics.push_back({line, "E1018", "请在所属子程序、动态库命令或数据类型上设置启用条件", {}});
        return false;
    }
    if (auto result = CompileConditions{}.Evaluate(value); !result) {
        out.diagnostics.push_back({line, "E1018", "启用条件无效，" + result.error(), {}});
        return false;
    }
    return true;
}

bool same_attr_identity(const SdkMetadataIndex& sdk, std::string_view a, std::string_view b) {
    if (a == b) return true;
    if (const auto* s = sdk.find_attr_schema(a)) {
        return edk::attrs::matches_attr_name(s->name, s->alias, b);
    }
    return false;
}

bool validate_attr_for_commit(const SdkMetadataIndex& sdk,
                              std::string_view name,
                              std::string_view value,
                              eobjparse::sections::AttrTargetKind kind,
                              int32_t line,
                              const std::string& sub_ctx,
                              CodeCommitResult& out) {
    if (eobjparse::sections::IsEnableCondition(name)) {
        return validate_condition(name, value, kind, line, out);
    }
    const AttrValidationOutcome outcome =
        validate_extended_attribute(sdk, name, value, attr_target_kind_to_mask(kind));
    if (!outcome.ok) {
        out.diagnostics.push_back({line, outcome.code, outcome.message, sub_ctx, 0});
        return false;
    }
    if (outcome.warning) {
        out.diagnostics.push_back({line, outcome.code, outcome.message, sub_ctx, 1});
    }
    return true;
}

uint32_t resolve_type_name_impl(const eobjparse::Project& proj,
                                const SdkMetadataIndex& sdk,
                                std::string_view type_name_utf8,
                                std::string* out_unsupported_reason,
                                const detail::ProjectSymbolIndex* sym_index) {
    if (out_unsupported_reason) out_unsupported_reason->clear();
    const std::string_view t = trim_ascii_sv(type_name_utf8);
    if (t.empty()) return 0u;
    const auto target_os = project_target_os(proj);

    if (t == "通用型") return 0x80000000u;
    if (t == "字节型") return 0x80000101u;
    if (t == "短整数型") return 0x80000201u;
    if (t == "整数型") return 0x80000301u;
    if (t == "长整数型") return 0x80000401u;
    if (t == "小数型") return 0x80000501u;
    if (t == "双精度小数型") return 0x80000601u;
    if (t == "正整数型" || t == "无符号整数型") return 0x80000701u;
    if (t == "长正整数型" || t == "无符号长整数型") return 0x80000801u;
    if (t == "短正整数型" || t == "无符号短整数型") return 0x80000901u;
    if (t == "平台整数型" || t == "整数指针型") return 0x80000A01u;
    if (t == "平台正整数型" || t == "无符号平台整数型" || t == "指针型") return 0x80000B01u;
    if (t == "逻辑型") return 0x80000002u;
    if (t == "日期时间型") return 0x80000003u;
    if (t == "文本型") return 0x80000004u;
    if (t == "字节集") return 0x80000005u;
    if (t == "子程序指针") return 0x80000006u;
    if (t == "JSON" || t == "Json" || t == "json") {
        if (const auto* jt = sdk.find_type_by_id(edk::abi::kJsonDataType)) {
            if (!sdk.type_available(*jt, target_os)) {
                if (out_unsupported_reason) {
                    *out_unsupported_reason = detail::format_unsupported_type_os_reason(*jt, target_os);
                }
                return 0u;
            }
        }
        return edk::abi::kJsonDataType;
    }

    // 用户自定义数据类型/类模块优先于隐藏的易模块声明桩，避免同名覆盖
    if (sym_index) {
        const std::string t_key(t);
        if (const auto it = sym_index->datatype_by_name.find(t_key);
            it != sym_index->datatype_by_name.end() && !(it->second->flags & 0x02u)) {
            return it->second->id;
        }
        if (const auto it = sym_index->class_by_name.find(t_key);
            it != sym_index->class_by_name.end() &&
            !(it->second->classFlags & 2u) &&
            !sym_index->imported_asm_mod_index.contains(it->second->id)) {
            return it->second->id;
        }
        if (const auto it = sym_index->datatype_by_name.find(t_key);
            it != sym_index->datatype_by_name.end()) {
            return it->second->id;
        }
        if (const auto it = sym_index->class_by_name.find(t_key);
            it != sym_index->class_by_name.end()) {
            return it->second->id;
        }
    } else {
        for (const auto& dt : proj.program.dataTypes) {
            if (!(dt.flags & 0x02u) && dt.name == t) return dt.id;
        }
        for (const auto& a : proj.program.assemblies) {
            if (a.IsClass() && !(a.classFlags & 2u) && !is_imported_module_assembly(proj, a) && a.name == t) return a.id;
        }
        for (const auto& dt : proj.program.dataTypes) {
            if (dt.name == t) return dt.id;
        }
        for (const auto& a : proj.program.assemblies) {
            if (a.IsClass() && a.name == t) return a.id;
        }
    }
    if (const auto* st = sdk.find_type_by_name(t)) {
        if (sdk.type_available(*st, target_os)) {
            return st->type_id;
        }
        const std::string low = to_lower_ascii(t);
        for (const auto& cand : sdk.types()) {
            if (cand.hidden || cand.ui_unavailable) continue;
            if (cand.name != t && (cand.english.empty() || to_lower_ascii(cand.english) != low)) continue;
            if (sdk.type_available(cand, target_os)) {
                return cand.type_id;
            }
        }
        if (out_unsupported_reason) {
            *out_unsupported_reason = detail::format_unsupported_type_os_reason(*st, target_os);
        }
        return 0u;
    }
    if (out_unsupported_reason) {
        for (const auto& item : sdk.types()) {
            if (!item.ui_unavailable || item.hidden || item.name != t) continue;
            *out_unsupported_reason = "组件「" + item.name + "」与当前工程的窗口体系不兼容";
            return 0u;
        }
    }
    if (t.starts_with("类型_")) {
        char* endp = nullptr;
        const unsigned long v = std::strtoul(std::string(t.substr(std::string_view("类型_").size())).c_str(),
                                             &endp, 16);
        if (endp && *endp == '\0') return static_cast<uint32_t>(v);
    }
    return 0u;
}

} // namespace

namespace detail {

void parse_array_bounds(std::string_view text, eobjparse::sections::Variable& v) {
    v.arrayBounds.clear();
    v.dimensions = 0u;
    const std::string unquoted = unquote_easy_literal(text);
    const std::string_view inner = trim_ascii_sv(unquoted);
    if (inner.empty()) return;

    std::string norm;
    norm.reserve(inner.size());
    for (size_t i = 0; i < inner.size(); ) {
        if (inner.substr(i).starts_with("，")) {
            norm.push_back(',');
            i += 3;
        } else {
            norm.push_back(inner[i]);
            ++i;
        }
    }

    size_t pos = 0;
    while (pos <= norm.size()) {
        const size_t sep = norm.find(',', pos);
        const std::string_view part = trim_ascii_sv(
            sep == std::string::npos ? std::string_view(norm).substr(pos)
                                     : std::string_view(norm).substr(pos, sep - pos));
        if (!part.empty()) {
            char* endp = nullptr;
            const unsigned long val = std::strtoul(std::string(part).c_str(), &endp, 10);
            if (endp && *endp == '\0') {
                v.arrayBounds.push_back(static_cast<uint32_t>(val));
            }
        }
        if (sep == std::string::npos) break;
        pos = sep + 1;
    }
    v.dimensions = static_cast<uint8_t>(std::min<size_t>(v.arrayBounds.size(), 200u));
}

// 保存声明时仍需写入原库类型 ID，不能让目标切换把 Win32 类型变成整数。
// 名称补全和表达式解析仍使用当前目标，启用声明的合法性由 EasyCL 检查。
uint32_t declaration_type(const eobjparse::Project& proj,
                          const SdkMetadataIndex& sdk,
                          std::string_view name,
                          std::string* error,
                          const ProjectSymbolIndex* sym_index) {
    const auto id = resolve_type_name_impl(proj, sdk, name, error, sym_index);
    if (id || project_windows_enabled(proj)) return id;
    for (const auto& type : sdk.types()) {
        if (type.hidden || !type.is_window_unit || edk::runtime::is_universal_unit(type.state)) continue;
        if (type.name == name || (!type.english.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(type.english, name)))
            return type.type_id;
    }
    return 0;
}

bool parse_attr_directive_line(std::string_view trimmed,
                               const SdkMetadataIndex& sdk,
                               std::string& out_name,
                               std::string& out_value) {
    if (!starts_with_directive(trimmed, ".属性")) return false;
    std::string_view rest = trim_ascii_sv(trimmed.substr(std::string_view(".属性").size()));
    const size_t comma = rest.find(',');
    std::string_view raw_name = (comma == std::string_view::npos) ? rest : rest.substr(0, comma);
    std::string_view raw_val  = (comma == std::string_view::npos) ? std::string_view{} : rest.substr(comma + 1);
    out_name = eobjparse::sections::NormalizeAttributeName(raw_name);
    if (eobjparse::sections::IsEnableCondition(out_name)) out_name = "启用条件";
    out_value = std::string(trim_ascii_sv(raw_val));
    if (!out_name.empty() && out_value.empty()) {
        if (const auto* schema = sdk.find_attr_schema(out_name)) {
            if (schema->value_kind == static_cast<uint8_t>(edk::attrs::ValueKind::Bool) ||
                schema->value_kind == static_cast<uint8_t>(edk::attrs::ValueKind::None)) {
                out_value = schema->default_value.empty() ? "真" : schema->default_value;
            }
        }
    }
    return true;
}

bool parse_and_queue_pending_attr(
    std::string_view trimmed,
    const SdkMetadataIndex& sdk,
    const PendingAttrSpec& spec,
    std::vector<eobjparse::sections::ExtendedAttribute>& pending_attrs,
    CodeCommitResult& out_result,
    std::vector<int32_t>* pending_attr_lines) {
    std::string aname, aval;
    parse_attr_directive_line(trimmed, sdk, aname, aval);
    if (aname.empty()) {
        out_result.diagnostics.push_back({spec.line_no, std::string(spec.missing_name_code), "'.属性' 缺少属性名称", {}});
        return false;
    }
    if (!spec.has_anchor || spec.target_id == 0u) {
        if (!spec.missing_anchor_code.empty()) {
            out_result.diagnostics.push_back(
                {spec.line_no, std::string(spec.missing_anchor_code), std::string(spec.missing_anchor_message), {}});
        }
        return false;
    }
    if (!validate_attr_for_commit(sdk, aname, aval, spec.target_kind, spec.line_no, spec.sub_ctx, out_result)) {
        return false;
    }
    if (!repeatable_attribute(sdk, aname)) {
        for (const auto& prev_ea : pending_attrs) {
            if (prev_ea.targetId == spec.target_id && prev_ea.ownerId == spec.owner_id &&
                same_attr_identity(sdk, aname, prev_ea.name)) {
                out_result.diagnostics.push_back({
                    spec.line_no,
                    std::string(spec.dup_code),
                    "扩展属性“" + aname + "”在同一" + std::string(spec.dup_scope_label) + "上重复定义",
                    spec.sub_ctx});
                break;
            }
        }
    }
    pending_attrs.push_back({
        .targetId = spec.target_id,
        .ownerId = spec.owner_id,
        .targetKind = spec.target_kind,
        .name = std::move(aname),
        .value = std::move(aval),
    });
    if (pending_attr_lines) {
        pending_attr_lines->push_back(spec.line_no);
    }
    return true;
}

} // namespace detail

// ID 分配与数据类型解析

uint32_t allocate_project_id(eobjparse::Project& proj, uint32_t kind_high_byte) {
    return detail::StagedIdAllocator::next_from(proj.program.allocatedId, kind_high_byte);
}

uint32_t resolve_type_name(const eobjparse::Project& proj,
                           const SdkMetadataIndex& sdk,
                           std::string_view type_name_utf8,
                           std::string* out_unsupported_reason) {
    return resolve_type_name_impl(proj, sdk, type_name_utf8, out_unsupported_reason, nullptr);
}

// 扩展属性校验、待编译语句计数与编译分支预览

edk::attrs::TargetMask attr_target_kind_to_mask(eobjparse::sections::AttrTargetKind kind) noexcept {
    using K = eobjparse::sections::AttrTargetKind;
    using M = edk::attrs::TargetMask;
    switch (kind) {
        case K::Assembly:    return M::Assembly;
        case K::Class:       return M::Class;
        case K::Handler:     return M::Handler;
        case K::Param:       return M::Param;
        case K::Local:       return M::Local;
        case K::AssemblyVar: return M::AssemblyVar;
        case K::Global:      return M::Global;
        case K::DataType:    return M::DataType;
        case K::Member:      return M::Member;
        case K::DllCommand:  return M::DllCommand;
        case K::DllParam:    return M::DllParam;
        default:             return M::None;
    }
}

AttrValidationOutcome validate_extended_attribute(const SdkMetadataIndex& sdk,
                                                  std::string_view attr_name,
                                                  std::string_view attr_value,
                                                  edk::attrs::TargetMask target_mask) {
    AttrValidationOutcome out;
    const std::string norm = eobjparse::sections::NormalizeAttributeName(attr_name);
    if (norm.empty()) {
        out.ok = false;
        out.code = "E1011";
        out.message = "'.属性' 缺少属性名称";
        return out;
    }

    if (eobjparse::sections::IsEnableCondition(norm)) {
        if (target_mask == edk::attrs::TargetMask::Param ||
            target_mask == edk::attrs::TargetMask::DllParam ||
            target_mask == edk::attrs::TargetMask::Member) {
            out.ok = false;
            out.code = "E1018";
            out.message = "请在所属子程序、动态库命令或数据类型上设置启用条件";
            return out;
        }
        if (auto res = eobjparse::sections::CompileConditions{}.Evaluate(attr_value); !res) {
            out.ok = false;
            out.code = "E1018";
            out.message = "启用条件无效，" + res.error();
            return out;
        }
        return out;
    }

    const SdkAttrSchemaMeta* schema = sdk.find_attr_schema(norm);
    edk::attrs::AttrSchemaView view{};
    bool has_schema = false;
    if (schema) {
        view.name = schema->name;
        view.alias = schema->alias;
        view.default_value = schema->default_value;
        view.enum_options = schema->enum_options;
        view.target_mask = schema->target_mask;
        view.value_kind = schema->value_kind;
        view.flags = schema->flags;
        has_schema = true;
    } else if (const auto* builtin = edk::attrs::find_builtin_attr_schema(norm)) {
        view = edk::attrs::AttrSchemaView::from_item(*builtin);
        has_schema = true;
    }

    if (!has_schema) {
        out.ok = true;
        out.warning = true;
        out.code = "W1019";
        out.message = "未知扩展属性“@" + norm + "”（未在内置或已加载支持库属性表中登记，请检查拼写）";
        return out;
    }

    if (target_mask != edk::attrs::TargetMask::None) {
        const auto tr = edk::attrs::validate_attr_target(view, target_mask);
        if (!tr.ok) {
            out.ok = false;
            out.code = "E1019";
            out.message = tr.message;
            return out;
        }
    }

    const auto vr = edk::attrs::validate_attr_value(view, attr_value);
    if (!vr.ok) {
        out.ok = false;
        out.code = "E1020";
        out.message = vr.message;
        return out;
    }
    return out;
}

size_t count_pending_statements(const eobjparse::sections::Handler& handler) {
    using namespace eobjparse::program;
    const auto& bytes = handler.code.statements;
    const std::span<const uint8_t> stream(bytes.data(), bytes.size());
    size_t count = 0;
    for (const size_t at : handler.code.offsets) {
        if (at >= stream.size() || stream.size() - at < kCallFirstTextDataOffset ||
            !IsStatementTag(stream[at])) continue;
        if ((stream[at + kCallFlagsOffset] & 0x60u) == 0x40u &&
            eobjparse::ReadU32At(stream, at + kCallFirstTextLenOffset) > 1u) ++count;
    }
    return count;
}

std::optional<bool> preview_compile_branch(std::string_view line,
    const eobjparse::sections::CompileConditions& conditions) {
    using K = easy_lang::StatementTokenKind;
    const auto lex = easy_lang::lex_statement_tokens(line);
    const auto& tokens = lex.tokens;
    if (!lex.ok || tokens.size() < 5u ||
        (tokens[0].text != "如果" && tokens[0].text != "如果真") ||
        tokens[1].kind != K::LParen || tokens[tokens.size() - 2u].kind != K::RParen)
        return std::nullopt;
    std::string expr;
    bool compile_time = false;
    const auto end = tokens.size() - 2u;
    for (size_t i = 2u; i < end; ++i) {
        const auto& token = tokens[i];
        switch (token.kind) {
        case K::LParen: expr += '('; break;
        case K::RParen: expr += ')'; break;
        case K::BoolTrue: expr += "真"; break;
        case K::BoolFalse: expr += "假"; break;
        case K::And: expr += " 且 "; break;
        case K::Or: expr += " 或 "; break;
        case K::AssignOrEq:
        case K::EqualEqual: expr += '='; break;
        case K::Neq: expr += "≠"; break;
        case K::Ident: {
            if (i + 2u >= end || tokens[i + 1u].kind != K::LParen) return std::nullopt;
            if (token.text == "条件宏是否存在" && i + 3u < end &&
                tokens[i + 2u].kind == K::Text && tokens[i + 3u].kind == K::RParen) {
                expr += conditions.IsDefined(trim_ascii_sv(tokens[i + 2u].text)) ? "真" : "假";
                i += 3u;
            } else if (token.text == "是否为调试版" && tokens[i + 2u].kind == K::RParen) {
                expr += conditions.IsDefined("_DEBUG") ? "真" : "假";
                i += 2u;
            } else return std::nullopt;
            compile_time = true;
            break;
        }
        default: return std::nullopt;
        }
    }
    if (compile_time) {
        if (auto result = conditions.Evaluate(expr)) return *result;
    }
    return std::nullopt;
}

// commit_assembly_source（双遍：先声明与保 ID，再编译语句与重建 5 表）

bool commit_assembly_source(eobjparse::Project& proj,
                            size_t asm_index,
                            std::string_view source_utf8,
                            const SdkMetadataIndex& sdk,
                            CodeCommitResult& out_result,
                            StatementPolicy policy) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    if (asm_index >= proj.program.assemblies.size()) {
        out_result.ok = false;
        out_result.diagnostics.push_back({1, "IDE001", "程序集索引越界", {}});
        return false;
    }

    const eobjparse::text::Charset charset = proj.Charset();
    const eobjparse::sections::Assembly orig_asm = proj.program.assemblies[asm_index];
    eobjparse::sections::Assembly next_asm = orig_asm;
    next_asm.variableList.clear();
    next_asm.members.clear();
    next_asm.memberIdsRaw.clear();
    next_asm.variablesRaw.clear();

    // 保留现有 ID 映射，确保事件绑定、外部调用与 mainMethod 不断裂
    std::unordered_map<std::string, uint32_t> existing_asm_vars;
    for (const auto& v : orig_asm.variableList) {
        if (!v.name.empty()) existing_asm_vars.try_emplace(v.name, v.id);
    }
    struct ExistingHandlerMeta {
        uint32_t id = 0;
        uint32_t flags = 0;
        std::unordered_map<std::string, uint32_t> arg_ids;
        std::unordered_map<std::string, uint32_t> local_ids;
    };
    std::unordered_map<uint32_t, ExistingHandlerMeta> existing_handlers;
    std::unordered_map<std::string, std::vector<uint32_t>> existing_sub_ids;
    std::vector<uint32_t> orig_asm_handler_order;
    for (const auto& h : proj.program.handlers) {
        if (h.assembly != orig_asm.id) continue;
        ExistingHandlerMeta hm;
        hm.id = h.id;
        hm.flags = h.flags;
        for (const auto& p : h.argumentVariables) hm.arg_ids.try_emplace(p.name, p.id);
        for (const auto& l : h.localVariables) hm.local_ids.try_emplace(l.name, l.id);
        existing_sub_ids[h.name].push_back(h.id);
        orig_asm_handler_order.push_back(h.id);
        existing_handlers.emplace(h.id, std::move(hm));
    }

    // 副本用于试算 ID 分配，失败时不修改 proj
    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    struct PendingSub {
        eobjparse::sections::Handler handler;
        int32_t declaration_line = 0;
        std::string package_name;
        std::vector<std::pair<int32_t, std::string_view>> body_lines;
        std::unordered_set<std::string> seen_param_names;
        std::unordered_set<std::string> seen_local_names;
        bool body_started = false;
    };

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    // 一次构建全工程 O(1) 符号哈希索引，避免 Pass 1 / Pass 2 中的 O(A²·H + S·H·A) 线性扫描
    detail::ProjectSymbolIndex sym_index;
    sym_index.build_project(proj, sdk);

    std::vector<PendingSub> pending_subs;
    std::unordered_set<std::string> seen_asm_var_names;
    std::unordered_map<std::string, size_t> sub_occurrences;
    std::unordered_map<std::string, std::string> other_ordinary_subs;
    std::unordered_map<std::string, std::string> private_window_subs;
    const bool inactive_window = orig_asm.IsWindow() && !sym_index.windows_enabled;
    if (!orig_asm.IsClass() && !inactive_window) {
        for (const auto& h : proj.program.handlers) {
            if (h.assembly == orig_asm.id || h.name.empty()) continue;
            if (const auto* oa = sym_index.find_assembly(h.assembly); oa && !oa->IsClass()) {
                if (sym_index.is_imported_handler(proj, h, oa)) continue;
                if (oa->IsWindow() && !sym_index.windows_enabled) continue;
                // Each designed window owns its private handlers, including
                // convention names such as _按钮1_被单击.
                if (!h.IsPublic() && oa->IsWindow())
                    private_window_subs.try_emplace(h.name, oa->name);
                else other_ordinary_subs.try_emplace(h.name, oa->name);
            }
        }
    }
    bool seen_asm_header = false;
    std::vector<eobjparse::sections::ExtendedAttribute> pending_attrs;
    std::vector<int32_t> pending_attr_lines;
    uint32_t last_attr_target = next_asm.id;
    uint32_t last_attr_owner = 0u;
    auto last_attr_kind = next_asm.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                             : eobjparse::sections::AttrTargetKind::Assembly;
    bool has_attr_anchor = true;

    const bool lenient_missing_external_types =
        (policy == StatementPolicy::PreservePending) &&
        (!proj.moduleRecords.modules.empty() ||
         std::any_of(proj.program.libraries.begin(), proj.program.libraries.end(),
                     [&](const auto& lib) {
                         const size_t slot = static_cast<size_t>(&lib - proj.program.libraries.data());
                         return !sdk.has_live_lib_info(static_cast<uint16_t>(slot));
                     }));

    // Pass 1：解析程序集头、程序集变量、全部子程序声明（含参数与局部变量）
    for (size_t idx = 0; idx < lines.size(); ++idx) {
        const int32_t line_no = static_cast<int32_t>(idx + 1);
        const std::string_view raw = lines[idx];
        const std::string_view trimmed = trim_ascii_sv(raw);

        if (starts_with_directive(trimmed, ".版本") || starts_with_directive(trimmed, ".支持库")) {
            continue;
        }

        if (starts_with_directive(trimmed, ".属性") &&
            (pending_subs.empty() || !pending_subs.back().body_started)) {
            const std::string sub_ctx =
                (!pending_subs.empty() && last_attr_kind != eobjparse::sections::AttrTargetKind::Assembly &&
                 last_attr_kind != eobjparse::sections::AttrTargetKind::Class &&
                 last_attr_kind != eobjparse::sections::AttrTargetKind::AssemblyVar)
                    ? pending_subs.back().handler.name
                    : std::string{};
            const detail::PendingAttrSpec spec{
                .target_id = last_attr_target,
                .owner_id = last_attr_owner,
                .target_kind = last_attr_kind,
                .has_anchor = has_attr_anchor,
                .line_no = line_no,
                .sub_ctx = sub_ctx,
                .missing_name_code = "E1011",
                .missing_anchor_code = {},
                .missing_anchor_message = {},
                .dup_code = "E1017",
                .dup_scope_label = "声明",
            };
            if (detail::parse_and_queue_pending_attr(
                    trimmed, sdk, spec, pending_attrs, out_result, &pending_attr_lines)) {
                const auto& ea = pending_attrs.back();
                if (last_attr_kind == eobjparse::sections::AttrTargetKind::Handler &&
                    !pending_subs.empty() && pending_subs.back().handler.id == last_attr_target &&
                    ea.name == "易包") {
                    std::string pv = unquote_easy_literal(ea.value);
                    if (!pv.empty()) {
                        pending_subs.back().package_name = std::move(pv);
                    }
                }
            }
            continue;
        }

        if (starts_with_directive(trimmed, ".程序集变量")) {
            const auto fields = split_decl_fields(trimmed.substr(std::string_view(".程序集变量").size()), 5, true);
            // The grid editor materializes an empty trailing row as an
            // unnamed declaration. Names are the declaration identity, so a
            // nameless row is only a placeholder and must not block the file.
            if (fields.empty() || fields[0].empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = fields[0];
            if (!seen_asm_var_names.insert(v.name).second) {
                out_result.diagnostics.push_back({
                    line_no, "E1016",
                    std::string(next_asm.IsClass() ? "类成员变量“" : "程序集变量“") + v.name + "”重复声明", {}});
                v.id = id_alloc.next(edk::ids::kKindAssemblyVariable);
            } else if (auto it = existing_asm_vars.find(v.name); it != existing_asm_vars.end()) {
                v.id = it->second;
            } else {
                v.id = id_alloc.next(edk::ids::kKindAssemblyVariable);
            }
            std::string type_err;
            v.type = (fields.size() > 1 && !fields[1].empty())
                         ? detail::declaration_type(proj, sdk, fields[1], &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1002" : "E1002",
                                                  !type_err.empty() ? type_err : ("未知程序集变量类型: " + fields[1]),
                                                  {}, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (fields.size() > 2 && fields[2].find("公开") != std::string::npos) v.flags |= 0x0100u;
            if (fields.size() > 3) detail::parse_array_bounds(fields[3], v);
            if (fields.size() > 4 && !fields[4].empty()) {
                v.remark = fields[4];
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = next_asm.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
            has_attr_anchor = true;
            next_asm.variableList.push_back(std::move(v));
            continue;
        }

        if (starts_with_directive(trimmed, ".程序集") || starts_with_directive(trimmed, ".类")) {
            const size_t kw_len = starts_with_directive(trimmed, ".程序集")
                ? std::string_view(".程序集").size()
                : std::string_view(".类").size();
            const auto fields = split_decl_fields(trimmed.substr(kw_len), 4);
            if (!seen_asm_header && !fields.empty() && !fields[0].empty()) {
                next_asm.name = fields[0];
                if (next_asm.IsClass()) {
                    next_asm.baseClass = 0u;
                    if (fields.size() > 1 && !fields[1].empty()) {
                        if (const auto cit = sym_index.class_by_name.find(fields[1]);
                            cit != sym_index.class_by_name.end()) {
                            next_asm.baseClass = cit->second->id;
                        }
                    }
                    if (fields.size() > 2 && fields[2].find("公开") != std::string::npos)
                        next_asm.classFlags |= 1u;
                    else
                        next_asm.classFlags &= ~1u;
                }
                if (fields.size() > 3) next_asm.remark = fields[3];
                seen_asm_header = true;
            }
            last_attr_target = next_asm.id;
            last_attr_owner = 0u;
            last_attr_kind = next_asm.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                                : eobjparse::sections::AttrTargetKind::Assembly;
            has_attr_anchor = true;
            continue;
        }

        if (starts_with_directive(trimmed, ".子程序")) {
            const auto fields = split_decl_fields(trimmed.substr(std::string_view(".子程序").size()), 4);
            if (fields.empty() || fields[0].empty()) {
                out_result.diagnostics.push_back({line_no, "E1003", "子程序声明缺少名称", {}});
                continue;
            }
            PendingSub sub;
            sub.handler.assembly = next_asm.id;
            sub.handler.name = fields[0];
            sub.declaration_line = line_no;
            const auto occurrence = sub_occurrences[sub.handler.name]++;
            if (!next_asm.IsClass()) {
                const bool local = next_asm.IsWindow() &&
                    (fields.size() <= 2 || fields[2].find("公开") == std::string::npos);
                const auto& conflicts = other_ordinary_subs.contains(sub.handler.name) || local
                    ? other_ordinary_subs : private_window_subs;
                if (auto oit = conflicts.find(sub.handler.name); oit != conflicts.end()) {
                    const std::string self_qual = !next_asm.name.empty() ? next_asm.name : "当前程序集";
                    out_result.diagnostics.push_back({
                        line_no, "W1013",
                        "子程序“" + sub.handler.name + "”与程序集“" + oit->second +
                            "”中的同名子程序重名，调用时请使用“" + self_qual + "::" + sub.handler.name +
                            "”或“" + oit->second + "::" + sub.handler.name + "”区分",
                        sub.handler.name, 1});
                }
            }
            const auto& prev_ids = existing_sub_ids[sub.handler.name];
            if (occurrence < prev_ids.size()) {
                sub.handler.id = prev_ids[occurrence];
                sub.handler.flags = existing_handlers.at(sub.handler.id).flags & ~0x08u;
            } else {
                sub.handler.id = id_alloc.next(edk::ids::kKindSubprogram);
                sub.handler.flags = 0u;
            }
            if (fields.size() > 1 && !fields[1].empty()) {
                std::string type_err;
                sub.handler.resultType = detail::declaration_type(proj, sdk, fields[1], &type_err, &sym_index);
                if (sub.handler.resultType == 0u) {
                    const bool warn_only = lenient_missing_external_types;
                    out_result.diagnostics.push_back({line_no, warn_only ? "W1004" : "E1004",
                                                      !type_err.empty() ? type_err : ("未知子程序返回类型: " + fields[1]),
                                                      sub.handler.name, warn_only ? 1 : 0});
                }
            }
            if (fields.size() > 2 && fields[2].find("公开") != std::string::npos) {
                sub.handler.flags |= 0x08u;
            }
            // .子程序 固定为 4 列（名称, 返回值, 公开, 备注），易包完全由 .属性 易包 控制
            if (fields.size() >= 4) {
                sub.handler.remark = fields[3];
            }
            last_attr_target = sub.handler.id;
            last_attr_owner = 0u;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Handler;
            has_attr_anchor = true;
            pending_subs.push_back(std::move(sub));
            continue;
        }

        if (starts_with_directive(trimmed, ".参数")) {
            if (pending_subs.empty()) {
                out_result.diagnostics.push_back({line_no, "E1005", "'.参数' 必须位于 '.子程序' 声明之下", {}});
                continue;
            }
            auto& sub = pending_subs.back();
            const auto fields = split_decl_fields(trimmed.substr(std::string_view(".参数").size()), 4);
            if (fields.empty() || fields[0].empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = fields[0];
            const bool dup_param = !sub.seen_param_names.insert(v.name).second;
            if (dup_param) {
                out_result.diagnostics.push_back({
                    line_no, "E1014",
                    "参数“" + v.name + "”在子程序“" + sub.handler.name + "”中重复声明",
                    sub.handler.name});
            }
            uint32_t reused = 0u;
            if (!dup_param) {
                if (auto hit = existing_handlers.find(sub.handler.id); hit != existing_handlers.end()) {
                    if (auto pit = hit->second.arg_ids.find(v.name); pit != hit->second.arg_ids.end())
                        reused = pit->second;
                }
            }
            v.id = reused ? reused : id_alloc.next(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            std::string type_err;
            v.type = (fields.size() > 1 && !fields[1].empty())
                         ? detail::declaration_type(proj, sdk, fields[1], &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1007" : "E1007",
                                                  !type_err.empty() ? type_err : ("未知参数类型: " + fields[1]),
                                                  sub.handler.name, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (fields.size() > 2) {
                if (fields[2].find("参考") != std::string::npos) v.flags |= 0x02u;
                if (fields[2].find("可空") != std::string::npos) v.flags |= 0x04u;
                if (fields[2].find("数组") != std::string::npos) v.flags |= 0x08u;
            }
            if (fields.size() > 3 && !fields[3].empty()) {
                v.remark = fields[3];
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = sub.handler.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
            has_attr_anchor = true;
            sub.handler.argumentVariables.push_back(std::move(v));
            continue;
        }

        if (starts_with_directive(trimmed, ".局部变量")) {
            if (pending_subs.empty()) {
                out_result.diagnostics.push_back({line_no, "E1008", "'.局部变量' 必须位于 '.子程序' 声明之下", {}});
                continue;
            }
            auto& sub = pending_subs.back();
            const auto fields = split_decl_fields(trimmed.substr(std::string_view(".局部变量").size()), 5, true);
            if (fields.empty() || fields[0].empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = fields[0];
            bool dup_local = false;
            if (sub.seen_param_names.count(v.name)) {
                dup_local = true;
                out_result.diagnostics.push_back({
                    line_no, "E1015",
                    "局部变量“" + v.name + "”与子程序“" + sub.handler.name + "”的同名参数冲突",
                    sub.handler.name});
            } else if (!sub.seen_local_names.insert(v.name).second) {
                dup_local = true;
                out_result.diagnostics.push_back({
                    line_no, "E1015",
                    "局部变量“" + v.name + "”在子程序“" + sub.handler.name + "”中重复声明",
                    sub.handler.name});
            }
            uint32_t reused = 0u;
            if (!dup_local) {
                if (auto hit = existing_handlers.find(sub.handler.id); hit != existing_handlers.end()) {
                    if (auto lit = hit->second.local_ids.find(v.name); lit != hit->second.local_ids.end())
                        reused = lit->second;
                }
            }
            v.id = reused ? reused : id_alloc.next(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            std::string type_err;
            v.type = (fields.size() > 1 && !fields[1].empty())
                         ? detail::declaration_type(proj, sdk, fields[1], &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1010" : "E1010",
                                                  !type_err.empty() ? type_err : ("未知局部变量类型: " + fields[1]),
                                                  sub.handler.name, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (fields.size() > 2 && fields[2].find("静态") != std::string::npos) v.flags |= 0x01u;
            if (fields.size() > 3) detail::parse_array_bounds(fields[3], v);
            if (fields.size() > 4 && !fields[4].empty()) {
                v.remark = fields[4];
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = sub.handler.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
            has_attr_anchor = true;
            sub.handler.localVariables.push_back(std::move(v));
            continue;
        }

        // 其余行归属当前子程序语句体（忽略紧跟声明后的前导空行）
        if (!pending_subs.empty()) {
            auto& sub = pending_subs.back();
            if (!sub.body_started && trimmed.empty()) {
                continue;
            }
            sub.body_started = true;
            sub.body_lines.push_back({line_no, raw});
        }
    }

    // 整理本程序集已声明子程序列表供 Pass 2 前向引用查找，并汇总全工程子程序 @异步 / @可错误 / 参考参数特征
    std::vector<eobjparse::sections::Handler> compiled_handlers;
    // 位置兜底复用：若用户重命名了子程序（或撤销重命名）且子程序总数未变，复用同位置尚未被占用的旧 Handler::id，
    // 防止跨程序集已编译调用点沦为悬空 ID（反编译出「子程序_NNN」）。
    if (pending_subs.size() == orig_asm_handler_order.size()) {
        std::unordered_set<uint32_t> used_ids;
        used_ids.reserve(pending_subs.size());
        for (const auto& sub : pending_subs) {
            if (existing_handlers.contains(sub.handler.id)) {
                used_ids.insert(sub.handler.id);
            }
        }
        for (size_t i = 0; i < pending_subs.size(); ++i) {
            auto& sub = pending_subs[i];
            if (existing_handlers.contains(sub.handler.id)) continue;
            const uint32_t cand_id = orig_asm_handler_order[i];
            if (used_ids.contains(cand_id)) continue;
            const uint32_t old_tmp_id = sub.handler.id;
            sub.handler.id = cand_id;
            const bool is_pub = (sub.handler.flags & 0x08u) != 0u;
            sub.handler.flags = (existing_handlers.at(cand_id).flags & ~0x08u) | (is_pub ? 0x08u : 0u);
            for (auto& ea : pending_attrs) {
                if (ea.targetId == old_tmp_id) ea.targetId = cand_id;
                if (ea.ownerId == old_tmp_id) ea.ownerId = cand_id;
            }
            used_ids.insert(cand_id);
        }
    }

    compiled_handlers.reserve(pending_subs.size());
    for (const auto& sub : pending_subs) {
        // 必须先读完紧随声明的属性。各变体是否同时启用由实际构建目标决定。
        if (sub_occurrences[sub.handler.name] > 1 && !detail::has_condition(pending_attrs, sub.handler.id)) {
            out_result.diagnostics.push_back({sub.declaration_line, "E1012",
                "子程序“" + sub.handler.name + "”重复声明，同名实现应分别指定启用条件", sub.handler.name});
        }
        compiled_handlers.push_back(sub.handler);
    }

    std::unordered_map<uint32_t, std::vector<size_t>> pending_top_attr_indices;
    std::unordered_map<uint32_t, size_t> pending_boundary_attr_index;
    pending_top_attr_indices.reserve(pending_attrs.size() + 4u);
    for (size_t ai = 0; ai < pending_attrs.size(); ++ai) {
        const auto& ea = pending_attrs[ai];
        if (ea.ownerId == 0u) {
            pending_top_attr_indices[ea.targetId].push_back(ai);
            if (edk::attrs::matches_attr_name("边界编码", "boundary_encoding", ea.name)) {
                pending_boundary_attr_index.try_emplace(ea.targetId, ai);
            }
        }
    }

    std::unordered_map<uint32_t, detail::HandlerFlowTraits> handler_traits;
    handler_traits.reserve(proj.program.handlers.size() + compiled_handlers.size() + 4u);
    auto collect_byref = [](const eobjparse::sections::Handler& hh) noexcept -> bool {
        for (const auto& p : hh.argumentVariables) {
            if (p.flags & 0x02u) return true;
        }
        return false;
    };
    for (const auto& oh : proj.program.handlers) {
        if (oh.assembly == orig_asm.id) continue;
        detail::HandlerFlowTraits tr;
        tr.name = oh.name;
        tr.has_byref_param = collect_byref(oh);
        if (const auto ait = sym_index.top_attrs_by_target.find(oh.id);
            ait != sym_index.top_attrs_by_target.end()) {
            for (const auto* ea : ait->second) {
                if (edk::attrs::matches_attr_name("异步", "async", ea->name))
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea->value, true);
                else if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name))
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea->value, true);
            }
        }
        handler_traits.emplace(oh.id, std::move(tr));
    }
    for (const auto& ch : compiled_handlers) {
        detail::HandlerFlowTraits tr;
        tr.name = ch.name;
        tr.has_byref_param = collect_byref(ch);
        if (const auto ait = pending_top_attr_indices.find(ch.id);
            ait != pending_top_attr_indices.end()) {
            for (const size_t ai : ait->second) {
                const auto& ea = pending_attrs[ai];
                if (edk::attrs::matches_attr_name("异步", "async", ea.name))
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea.value, true);
                else if (edk::attrs::matches_attr_name("可错误", "fallible", ea.name))
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea.value, true);
            }
        }
        handler_traits.emplace(ch.id, std::move(tr));
    }

    // 收集窗口事件绑定子程序 ID（窗口事件禁止标注 @异步 或 @可错误）
    std::unordered_set<uint32_t> window_event_handlers;
    if (next_asm.owner != 0u) {
        if (const auto fit = sym_index.all_forms_by_id.find(next_asm.owner);
            fit != sym_index.all_forms_by_id.end()) {
            for (const auto& u : fit->second->units) {
                for (const auto& ev : u.events) {
                    if (ev.handlerId != 0u) window_event_handlers.insert(ev.handlerId);
                }
            }
        }
    }

    // 子程序声明级 @异步 / @可错误 静态约束检查
    for (const auto& ch : compiled_handlers) {
        const auto it = handler_traits.find(ch.id);
        if (it == handler_traits.end()) continue;
        const auto& tr = it->second;
        if (next_asm.IsClass() && (ch.name == "_初始化" || ch.name == "_销毁") &&
            (tr.is_async || tr.is_fallible)) {
            out_result.diagnostics.push_back({
                1, "E2011",
                "类生命周期钩子“" + ch.name + "”禁止标注 '@异步' 或 '@可错误'", ch.name});
        }
        if (window_event_handlers.count(ch.id) && (tr.is_async || tr.is_fallible)) {
            out_result.diagnostics.push_back({
                1, "E2010",
                "窗口事件子程序“" + ch.name + "”禁止标注 '@异步' 或 '@可错误'（请在内部使用 '.尝试/.出错' 处理）",
                ch.name});
        }
        if (tr.is_async && tr.has_byref_param) {
            out_result.diagnostics.push_back({
                1, "E2012",
                "'@异步, 真' 子程序“" + ch.name + "”禁止包含 '参考' 参数（协程挂起后调用方栈帧可能失效）",
                ch.name});
        }
    }

    sym_index.bind_current_assembly(proj, next_asm, compiled_handlers, &pending_attrs);
    eobjparse::universal::Scope scope;
    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp)
        scope = {universal_controls(proj, &sdk), eobjparse::universal::windows(proj.resource), next_asm.id};
    detail::LayoutReferences layout{scope.locals, pending_attrs};
    const auto disabled = [&](uint32_t id) noexcept {
        return sym_index.has_compile_target && sym_index.pending_cond_disabled_targets.contains(id);
    };
    const bool preserve_assembly = policy == StatementPolicy::PreservePending || inactive_window || disabled(next_asm.id);
    // Pass 2：逐子程序编译语句流并重建 5 张索引与引用表
    for (size_t s = 0; s < pending_subs.size(); ++s) {
        auto& sub = pending_subs[s];
        auto& h = compiled_handlers[s];
        const bool preserve = preserve_assembly || disabled(h.id);
        const bool cur_fallible =
            handler_traits.count(h.id) && handler_traits.at(h.id).is_fallible;

        // 去掉末尾纯空白行（保留至少一条语句以符合易语言格式）
        while (!sub.body_lines.empty() && trim_ascii_sv(sub.body_lines.back().second).empty()) {
            sub.body_lines.pop_back();
        }

        std::vector<uint8_t> stream;
        stream.reserve(256);
        std::vector<easy_lang::ControlFrame> stack;
        bool had_stmt_err = false;
        bool used_universal_layout = false;

        if (sub.body_lines.empty()) {
            detail::push_call_header(stream, 0x6Au, 0u, eobjparse::program::CallLibrary::kPendingText,
                                     1u, {}, {}, charset);
            stream.push_back(0x36u);
            stream.push_back(0x01u);
            ++out_result.statements_compiled;
        } else {
            const auto compiled_before = out_result.statements_compiled;
            const auto locals_before = h.localVariables.size();
            const auto cursor_before = id_alloc.cursor;
            eobjparse::sections::ConditionalFlow conditions;
            std::vector<CodeCompileDiagnostic> handler_warnings;
            const bool emit_handler_warnings = !inactive_window && !disabled(next_asm.id) && !disabled(h.id);
            for (const auto& [ln_no, ln_text] : sub.body_lines) {
                easy_lang::PendingRowInfo pending{stream.size(), 0x6Au, 0u};
                const auto line = trim_ascii_sv(ln_text);
                const auto marker = conditions.consume(line, proj.compileConditions, stack.size());
                if (!marker || *marker) {
                    if (!marker && !preserve) {
                        out_result.diagnostics.push_back({ln_no, "E1018", marker.error(), h.name});
                        had_stmt_err = true;
                    }
                    detail::write_pending_row(stream, pending, line, charset);
                    continue;
                }
                // 不解析未选中的调用。普通流程头仍按原格式记录结构，切换目标后由 EasyCL 恢复。
                if (!conditions.active() && !line.empty() && line.front() != '.') {
                    const auto start = ln_text.find_first_not_of(" \t");
                    detail::write_pending_row(stream, pending,
                                              start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                              charset);
                    continue;
                }
                const auto expanded = scope.expand(ln_text);
                layout.used = !expanded.empty();
                detail::IdeStatementCompileEnv env(proj, sdk, next_asm, h, compiled_handlers,
                                                   &handler_traits, &layout, nullptr, &h, &id_alloc.cursor, &sym_index);
                easy_lang::StatementCompileOptions compile_opts;
                compile_opts.target_charset = charset;
                compile_opts.check_arity_overflow = false;
                compile_opts.check_missing_required_args = false;
                compile_opts.validate_json_value_types = true;
                compile_opts.enforce_modern_keywords = true;
                compile_opts.enforce_flow_rules = true;
                compile_opts.handler_is_fallible = cur_fallible;
                compile_opts.allow_empty_control_args = false;
                compile_opts.line_no = ln_no;

                const auto st_res = easy_lang::compile_statement_line(
                    env, expanded.empty() ? ln_text : expanded, &stack, stream, compile_opts);
                if (!st_res.ok) {
                    if (preserve || !conditions.active()) {
                        // 缩进由块结构重建。尾部空格可能在尚未闭合的字符串内。
                        const auto start = ln_text.find_first_not_of(" \t");
                        detail::write_pending_row(stream, st_res.pending_row,
                                                  start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                                  charset);
                    } else {
                        out_result.diagnostics.push_back({ln_no, "E2001", st_res.error_message, h.name});
                        had_stmt_err = true;
                    }
                } else {
                    // Preserve qualifiers and target-dependent calls until EasyCL
                    // merges modules, selects conditions and lowers AlGUI references.
                    if (layout.used) {
                        used_universal_layout = true;
                        const auto start = ln_text.find_first_not_of(" \t");
                        detail::write_pending_row(stream, st_res.pending_row,
                                                  start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                                  charset);
                    } else if (emit_handler_warnings && conditions.active()) {
                        for (const auto& w : st_res.warnings) {
                            const bool dup = std::any_of(handler_warnings.begin(), handler_warnings.end(),
                                [&](const CodeCompileDiagnostic& d) {
                                    return d.line == ln_no && d.code == w.code && d.message == w.message;
                                });
                            if (!dup) {
                                handler_warnings.push_back({ln_no, w.code, w.message, h.name, 1});
                            }
                        }
                    }
                    ++out_result.statements_compiled;
                }
            }
            if (!conditions.empty() && !preserve) {
                out_result.diagnostics.push_back({sub.body_lines.back().first, "E1018", "缺少 .条件判断结束", h.name});
                had_stmt_err = true;
            }
            if (!stack.empty() && preserve) {
                // 未闭合的块不能建立正确的跳转表。仅将这个子程序的正文按原行保存，
                // 不补写用户没有输入的结束行，也不保留编译途中合成的局部变量。
                stream.clear();
                h.localVariables.resize(locals_before);
                id_alloc.cursor = cursor_before;
                out_result.statements_compiled = compiled_before;
                handler_warnings.clear();
                for (const auto& line : sub.body_lines)
                    detail::write_pending_row(stream, {stream.size(), 0x6Au, 0u}, line.second, charset);
                stack.clear();
            }
            for (auto& w : handler_warnings) {
                out_result.diagnostics.push_back(std::move(w));
            }
            for (const auto& unclosed : stack) {
                out_result.diagnostics.push_back({
                    unclosed.open_line, "E2002", "流程控制块未闭合（缺少对应的结束语句）", h.name});
                had_stmt_err = true;
            }
        }

        h.code.statements.assign(stream.data(), stream.size());
        if (!preserve) {
            if (const auto bit = pending_boundary_attr_index.find(h.id);
                bit != pending_boundary_attr_index.end()) {
                const size_t ai = bit->second;
                const auto& ea = pending_attrs[ai];
                const auto trait_it = handler_traits.find(h.id);
                const detail::HandlerFlowTraits* h_traits = (trait_it != handler_traits.end()) ? &trait_it->second : nullptr;
                const int32_t attr_ln = (ai < pending_attr_lines.size() && pending_attr_lines[ai] > 0)
                    ? pending_attr_lines[ai]
                    : (sub.declaration_line > 0 ? sub.declaration_line : 1);
                detail::validate_handler_boundary_encoding_gate(
                    proj, sdk, next_asm, compiled_handlers, h, h_traits,
                    ea.value, attr_ln, charset, had_stmt_err, used_universal_layout, out_result);
            }
        }
        if (!detail::has_error_diagnostics(out_result)) {
            if (!eobjparse::program::ReindexHandlerBlocks(h.code)) {
                out_result.diagnostics.push_back({1, "E2003", "子程序二进制流 5 表重建失败", h.name});
            }
        }
        detail::sync_handler_tables(h, charset);
        next_asm.members.push_back(h.id);
    }

    if (detail::has_error_diagnostics(out_result)) {
        out_result.ok = false;
        return false;
    }

    // 原子提交回 eobjparse::Project
    id_alloc.commit_to(proj);
    next_asm.variableCount = static_cast<uint32_t>(next_asm.variableList.size());
    next_asm.variablesRaw = eobjparse::sections::EncodeVariables(next_asm.variableList, charset, false);
    proj.program.assemblies[asm_index] = std::move(next_asm);

    // 同步维护易包信息段（0x0D PackageInfo1）：保留其他程序集子程序的易包名，更新本程序集子程序的易包名
    std::vector<eobjparse::sections::Handler> next_handlers;
    std::vector<std::string> next_packages;
    next_handlers.reserve(proj.program.handlers.size() + compiled_handlers.size());
    next_packages.reserve(proj.program.handlers.size() + compiled_handlers.size());
    const bool had_pkg_table = proj.packageInfo.present;
    for (size_t i = 0; i < proj.program.handlers.size(); ++i) {
        if (proj.program.handlers[i].assembly == orig_asm.id) continue;
        next_handlers.push_back(std::move(proj.program.handlers[i]));
        if (had_pkg_table && i < proj.packageInfo.packageNames.size()) {
            next_packages.push_back(std::move(proj.packageInfo.packageNames[i]));
        } else {
            next_packages.emplace_back();
        }
    }
    for (size_t s = 0; s < compiled_handlers.size(); ++s) {
        next_handlers.push_back(std::move(compiled_handlers[s]));
        next_packages.push_back(s < pending_subs.size() ? std::move(pending_subs[s].package_name) : std::string{});
    }
    proj.program.handlers = std::move(next_handlers);
    bool any_pkg = false;
    for (const auto& pn : next_packages) {
        if (!pn.empty()) { any_pkg = true; break; }
    }
    if (any_pkg || (had_pkg_table && !proj.packageInfo.extraTrailing.empty())) {
        proj.packageInfo.present = true;
        proj.packageInfo.packageNames = std::move(next_packages);
    } else {
        proj.packageInfo.present = false;
        proj.packageInfo.packageNames.clear();
    }

    // 同步维护 0x12 扩展属性段：单遍 O(E) 清理本程序集及其旧子程序的属性后写入新属性
    std::erase_if(proj.extendedAttributes.entries, [&](const eobjparse::sections::ExtendedAttribute& e) {
        if (e.ownerId == orig_asm.id || (e.ownerId == 0u && e.targetId == orig_asm.id)) return true;
        if (e.ownerId != 0u && existing_handlers.contains(e.ownerId)) return true;
        if (e.ownerId == 0u && existing_handlers.contains(e.targetId)) return true;
        return false;
    });
    if (proj.extendedAttributes.entries.empty()) {
        proj.extendedAttributes.present = false;
    }
    for (auto& ea : pending_attrs) {
        proj.extendedAttributes.Add(std::move(ea));
    }

    // 若原 mainMethod 属于本程序集且已被替换/重命名，尝试重新绑定 _启动子程序（全平台程序清零交由编译器按约定解析）
    if (proj.program.mainMethod != 0u && !proj.program.FindHandler(proj.program.mainMethod)) {
        proj.program.mainMethod = 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == "_启动子程序") {
                const auto* owner = proj.program.FindAssembly(h.assembly);
                if (is_imported_module_handler(proj, h, owner)) continue;
                proj.program.mainMethod = h.id;
                break;
            }
        }
    }

    out_result.ok = true;
    out_result.handlers_compiled = pending_subs.size();
    return true;
}

// 结构化插入操作

uint32_t insert_new_subprogram(eobjparse::Project& proj,
                               size_t asm_index,
                               const std::string& base_name_utf8) {
    if (asm_index >= proj.program.assemblies.size()) return 0u;
    auto& a = proj.program.assemblies[asm_index];
    const std::string prefix = base_name_utf8.empty() ? "子程序" : base_name_utf8;

    std::unordered_set<std::string> used;
    for (const auto& h : proj.program.handlers) used.insert(h.name);
    int seq = 1;
    std::string name;
    do {
        name = prefix + std::to_string(seq++);
    } while (used.count(name) != 0);

    eobjparse::sections::Handler h;
    h.id = allocate_project_id(proj, edk::ids::kKindSubprogram);
    h.assembly = a.id;
    h.name = name;
    static constexpr uint8_t kEmpty[] = {
        0x6A, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x01
    };
    h.code.statements.assign(kEmpty, sizeof(kEmpty));
    (void)eobjparse::program::ReindexHandlerBlocks(h.code);
    detail::sync_handler_tables(h, proj.Charset());

    a.members.push_back(h.id);
    a.memberIdsRaw.clear();
    const uint32_t hid = h.id;
    proj.program.handlers.push_back(std::move(h));
    return hid;
}

size_t insert_new_assembly(eobjparse::Project& proj,
                           bool is_class,
                           const std::string& base_name_utf8) {
    const std::string prefix = !base_name_utf8.empty() ? base_name_utf8
                                                       : (is_class ? "类模块" : "程序集");
    std::unordered_set<std::string> used;
    for (const auto& a : proj.program.assemblies) used.insert(a.name);
    int seq = 1;
    std::string name;
    do {
        name = prefix + std::to_string(seq++);
    } while (used.count(name) != 0);

    eobjparse::sections::Assembly a;
    a.id = allocate_project_id(proj, is_class ? 0x49000000u : edk::ids::kKindAssembly);
    a.name = name;
    const size_t new_idx = proj.program.assemblies.size();
    proj.program.assemblies.push_back(std::move(a));

    if (is_class) {
        (void)insert_new_subprogram(proj, new_idx, "_初始化");
        // 去掉 _初始化 后的序号，按易语言习惯命名为 _初始化 / _销毁
        auto& h_init = proj.program.handlers.back();
        h_init.name = "_初始化";
        (void)insert_new_subprogram(proj, new_idx, "_销毁");
        auto& h_free = proj.program.handlers.back();
        h_free.name = "_销毁";
    } else {
        (void)insert_new_subprogram(proj, new_idx, "子程序");
    }
    return new_idx;
}

} // namespace easycore_ide::core
