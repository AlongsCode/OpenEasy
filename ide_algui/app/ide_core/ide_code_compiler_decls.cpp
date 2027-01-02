#include "ide_code_compiler_commit_internal.hpp"

#include "easy_lang/decl_line.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace {

bool repeatable_attribute(const SdkMetadataIndex& sdk, std::string_view name) {
    if (const auto* schema = sdk.find_attr_schema(name)) {
        return edk::attrs::HasSchemaFlag(schema->flags, edk::attrs::SchemaFlags::Repeatable);
    }
    return easy_lang::is_known_repeatable_attr_name(name);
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

} // namespace

namespace detail {

bool parse_attr_directive_line(std::string_view trimmed,
                               const SdkMetadataIndex& sdk,
                               std::string& out_name,
                               std::string& out_value) {
    const auto parsed = easy_lang::parse_attr_directive_line(trimmed);
    if (!parsed) return false;
    out_name = parsed->name;
    out_value = parsed->value;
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

namespace compiler_commit_detail {

void parse_assembly_declarations_pass1(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly& orig_asm,
    std::string_view source_utf8,
    const SdkMetadataIndex& sdk,
    StatementPolicy policy,
    detail::ProjectSymbolIndex& sym_index,
    detail::StagedIdAllocator& id_alloc,
    AssemblyPass1State& st,
    CodeCommitResult& out_result) {
    st.next_asm = orig_asm;
    st.next_asm.variableList.clear();
    st.next_asm.members.clear();
    st.next_asm.memberIdsRaw.clear();
    st.next_asm.variablesRaw.clear();

    // 保留现有 ID 映射，确保事件绑定、外部调用与 mainMethod 不断裂
    std::unordered_map<std::string, uint32_t> existing_asm_vars;
    for (const auto& v : orig_asm.variableList) {
        if (!v.name.empty()) existing_asm_vars.try_emplace(v.name, v.id);
    }
    std::unordered_map<std::string, std::vector<uint32_t>> existing_sub_ids;
    for (const auto& h : proj.program.handlers) {
        if (h.assembly != orig_asm.id) continue;
        ExistingHandlerMeta hm;
        hm.id = h.id;
        hm.flags = h.flags;
        for (const auto& p : h.argumentVariables) hm.arg_ids.try_emplace(p.name, p.id);
        for (const auto& l : h.localVariables) hm.local_ids.try_emplace(l.name, l.id);
        existing_sub_ids[h.name].push_back(h.id);
        st.orig_asm_handler_order.push_back(h.id);
        st.existing_handlers.emplace(h.id, std::move(hm));
    }

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    std::unordered_set<std::string> seen_asm_var_names;
    std::unordered_map<std::string, std::string> other_ordinary_subs;
    std::unordered_map<std::string, std::string> private_window_subs;
    st.inactive_window = orig_asm.IsWindow() && !sym_index.windows_enabled;
    if (!orig_asm.IsClass() && !st.inactive_window) {
        for (const auto& h : proj.program.handlers) {
            if (h.assembly == orig_asm.id || h.name.empty()) continue;
            if (const auto* oa = sym_index.find_assembly(h.assembly); oa && !oa->IsClass()) {
                if (sym_index.is_imported_handler(proj, h, oa)) continue;
                if (oa->IsWindow() && !sym_index.windows_enabled) continue;
                if (!h.IsPublic() && oa->IsWindow())
                    private_window_subs.try_emplace(h.name, oa->name);
                else
                    other_ordinary_subs.try_emplace(h.name, oa->name);
            }
        }
    }

    bool seen_asm_header = false;
    uint32_t last_attr_target = st.next_asm.id;
    uint32_t last_attr_owner = 0u;
    auto last_attr_kind = st.next_asm.IsClass() ? eobjparse::sections::AttrTargetKind::Class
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

    for (size_t idx = 0; idx < lines.size(); ++idx) {
        const int32_t line_no = static_cast<int32_t>(idx + 1);
        const std::string_view raw = lines[idx];
        const std::string_view trimmed = trim_ascii_sv(raw);

        if (easy_lang::starts_with_decl_directive(trimmed, ".版本") ||
            easy_lang::starts_with_decl_directive(trimmed, ".支持库")) {
            continue;
        }

        if (easy_lang::starts_with_decl_directive(trimmed, ".属性") &&
            (st.pending_subs.empty() || !st.pending_subs.back().body_started)) {
            const std::string sub_ctx =
                (!st.pending_subs.empty() && last_attr_kind != eobjparse::sections::AttrTargetKind::Assembly &&
                 last_attr_kind != eobjparse::sections::AttrTargetKind::Class &&
                 last_attr_kind != eobjparse::sections::AttrTargetKind::AssemblyVar)
                    ? st.pending_subs.back().handler.name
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
                    trimmed, sdk, spec, st.pending_attrs, out_result, &st.pending_attr_lines)) {
                const auto& ea = st.pending_attrs.back();
                if (last_attr_kind == eobjparse::sections::AttrTargetKind::Handler &&
                    !st.pending_subs.empty() && st.pending_subs.back().handler.id == last_attr_target &&
                    ea.name == "易包") {
                    std::string pv = easy_lang::unquote_decl_literal(ea.value);
                    if (!pv.empty()) {
                        st.pending_subs.back().package_name = std::move(pv);
                    }
                }
            }
            continue;
        }

        if (const auto var_decl = easy_lang::parse_assembly_var_line(trimmed)) {
            if (var_decl->name.empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = var_decl->name;
            if (!seen_asm_var_names.insert(v.name).second) {
                out_result.diagnostics.push_back({
                    line_no, "E1016",
                    std::string(st.next_asm.IsClass() ? "类成员变量“" : "程序集变量“") + v.name + "”重复声明", {}});
                v.id = id_alloc.next(edk::ids::kKindAssemblyVariable);
            } else if (auto it = existing_asm_vars.find(v.name); it != existing_asm_vars.end()) {
                v.id = it->second;
            } else {
                v.id = id_alloc.next(edk::ids::kKindAssemblyVariable);
            }
            std::string type_err;
            v.type = !var_decl->type_name.empty()
                         ? detail::declaration_type(proj, sdk, var_decl->type_name, &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1002" : "E1002",
                                                  !type_err.empty() ? type_err : ("未知程序集变量类型: " + var_decl->type_name),
                                                  {}, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (var_decl->is_public) v.flags |= 0x0100u;
            if (!var_decl->array_bounds_spec.empty()) {
                detail::parse_array_bounds(var_decl->array_bounds_spec, v);
            }
            if (!var_decl->remark.empty()) {
                v.remark = var_decl->remark;
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = st.next_asm.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
            has_attr_anchor = true;
            st.next_asm.variableList.push_back(std::move(v));
            continue;
        }

        if (const auto asm_hdr = easy_lang::parse_assembly_header_line(trimmed)) {
            if (!seen_asm_header && !asm_hdr->name.empty()) {
                st.next_asm.name = asm_hdr->name;
                if (st.next_asm.IsClass()) {
                    st.next_asm.baseClass = 0u;
                    if (const auto cls_hdr = easy_lang::parse_class_header_line(trimmed, true)) {
                        if (!cls_hdr->base_class.empty()) {
                            if (const auto cit = sym_index.class_by_name.find(cls_hdr->base_class);
                                cit != sym_index.class_by_name.end()) {
                                st.next_asm.baseClass = cit->second->id;
                            }
                        }
                        if (cls_hdr->is_public)
                            st.next_asm.classFlags |= 1u;
                        else
                            st.next_asm.classFlags &= ~1u;
                        st.next_asm.remark = cls_hdr->remark;
                    }
                } else {
                    st.next_asm.remark = asm_hdr->remark;
                }
                seen_asm_header = true;
            }
            last_attr_target = st.next_asm.id;
            last_attr_owner = 0u;
            last_attr_kind = st.next_asm.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                                   : eobjparse::sections::AttrTargetKind::Assembly;
            has_attr_anchor = true;
            continue;
        }

        if (const auto sub_hdr = easy_lang::parse_sub_header_line(trimmed)) {
            if (sub_hdr->name.empty()) {
                out_result.diagnostics.push_back({line_no, "E1003", "子程序声明缺少名称", {}});
                continue;
            }
            PendingSub sub;
            sub.handler.assembly = st.next_asm.id;
            sub.handler.name = sub_hdr->name;
            sub.declaration_line = line_no;
            const auto occurrence = st.sub_occurrences[sub.handler.name]++;
            if (!st.next_asm.IsClass()) {
                const bool local = st.next_asm.IsWindow() && !sub_hdr->is_public;
                const auto& conflicts = other_ordinary_subs.contains(sub.handler.name) || local
                    ? other_ordinary_subs : private_window_subs;
                if (auto oit = conflicts.find(sub.handler.name); oit != conflicts.end()) {
                    const std::string self_qual = !st.next_asm.name.empty() ? st.next_asm.name : "当前程序集";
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
                sub.handler.flags = st.existing_handlers.at(sub.handler.id).flags & ~0x08u;
            } else {
                sub.handler.id = id_alloc.next(edk::ids::kKindSubprogram);
                sub.handler.flags = 0u;
            }
            if (!sub_hdr->return_type.empty()) {
                std::string type_err;
                sub.handler.resultType = detail::declaration_type(proj, sdk, sub_hdr->return_type, &type_err, &sym_index);
                if (sub.handler.resultType == 0u) {
                    const bool warn_only = lenient_missing_external_types;
                    out_result.diagnostics.push_back({line_no, warn_only ? "W1004" : "E1004",
                                                      !type_err.empty() ? type_err : ("未知子程序返回类型: " + sub_hdr->return_type),
                                                      sub.handler.name, warn_only ? 1 : 0});
                }
            }
            if (sub_hdr->is_public) {
                sub.handler.flags |= 0x08u;
            }
            sub.handler.remark = sub_hdr->remark;
            last_attr_target = sub.handler.id;
            last_attr_owner = 0u;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Handler;
            has_attr_anchor = true;
            st.pending_subs.push_back(std::move(sub));
            continue;
        }

        if (const auto param_decl = easy_lang::parse_param_line(trimmed)) {
            if (st.pending_subs.empty()) {
                out_result.diagnostics.push_back({line_no, "E1005", "'.参数' 必须位于 '.子程序' 声明之下", {}});
                continue;
            }
            auto& sub = st.pending_subs.back();
            if (param_decl->name.empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = param_decl->name;
            const bool dup_param = !sub.seen_param_names.insert(v.name).second;
            if (dup_param) {
                out_result.diagnostics.push_back({
                    line_no, "E1014",
                    "参数“" + v.name + "”在子程序“" + sub.handler.name + "”中重复声明",
                    sub.handler.name});
            }
            uint32_t reused = 0u;
            if (!dup_param) {
                if (auto hit = st.existing_handlers.find(sub.handler.id); hit != st.existing_handlers.end()) {
                    if (auto pit = hit->second.arg_ids.find(v.name); pit != hit->second.arg_ids.end())
                        reused = pit->second;
                }
            }
            v.id = reused ? reused : id_alloc.next(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            std::string type_err;
            v.type = !param_decl->type_name.empty()
                         ? detail::declaration_type(proj, sdk, param_decl->type_name, &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1007" : "E1007",
                                                  !type_err.empty() ? type_err : ("未知参数类型: " + param_decl->type_name),
                                                  sub.handler.name, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (param_decl->by_ref) v.flags |= 0x02u;
            if (param_decl->optional) v.flags |= 0x04u;
            if (param_decl->is_array) v.flags |= 0x08u;
            if (!param_decl->remark.empty()) {
                v.remark = param_decl->remark;
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = sub.handler.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
            has_attr_anchor = true;
            sub.handler.argumentVariables.push_back(std::move(v));
            continue;
        }

        if (const auto local_decl = easy_lang::parse_local_var_line(trimmed)) {
            if (st.pending_subs.empty()) {
                out_result.diagnostics.push_back({line_no, "E1008", "'.局部变量' 必须位于 '.子程序' 声明之下", {}});
                continue;
            }
            auto& sub = st.pending_subs.back();
            if (local_decl->name.empty()) {
                last_attr_target = 0u;
                has_attr_anchor = false;
                continue;
            }
            eobjparse::sections::Variable v;
            v.decoded = true;
            v.name = local_decl->name;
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
                if (auto hit = st.existing_handlers.find(sub.handler.id); hit != st.existing_handlers.end()) {
                    if (auto lit = hit->second.local_ids.find(v.name); lit != hit->second.local_ids.end())
                        reused = lit->second;
                }
            }
            v.id = reused ? reused : id_alloc.next(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            std::string type_err;
            v.type = !local_decl->type_name.empty()
                         ? detail::declaration_type(proj, sdk, local_decl->type_name, &type_err, &sym_index)
                         : edk::abi::sdt_int;
            if (v.type == 0u) {
                const bool warn_only = lenient_missing_external_types;
                out_result.diagnostics.push_back({line_no, warn_only ? "W1010" : "E1010",
                                                  !type_err.empty() ? type_err : ("未知局部变量类型: " + local_decl->type_name),
                                                  sub.handler.name, warn_only ? 1 : 0});
                v.type = edk::abi::sdt_int;
            }
            if (local_decl->is_static) v.flags |= 0x01u;
            if (!local_decl->array_bounds_spec.empty()) {
                detail::parse_array_bounds(local_decl->array_bounds_spec, v);
            }
            if (!local_decl->remark.empty()) {
                v.remark = local_decl->remark;
                v.hadRemarkField = true;
            }
            last_attr_target = v.id;
            last_attr_owner = sub.handler.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
            has_attr_anchor = true;
            sub.handler.localVariables.push_back(std::move(v));
            continue;
        }

        if (!st.pending_subs.empty()) {
            auto& sub = st.pending_subs.back();
            if (!sub.body_started && trimmed.empty()) {
                continue;
            }
            sub.body_started = true;
            sub.body_lines.push_back({line_no, raw});
        }
    }

    // 按位置回退复用：若用户重命名了子程序且子程序总数未变，复用同位置尚未被占用的旧 Handler::id，
    // 防止跨程序集已编译调用点变为悬空 ID。
    if (st.pending_subs.size() == st.orig_asm_handler_order.size()) {
        std::unordered_set<uint32_t> used_ids;
        used_ids.reserve(st.pending_subs.size());
        for (const auto& sub : st.pending_subs) {
            if (st.existing_handlers.contains(sub.handler.id)) {
                used_ids.insert(sub.handler.id);
            }
        }
        for (size_t i = 0; i < st.pending_subs.size(); ++i) {
            auto& sub = st.pending_subs[i];
            if (st.existing_handlers.contains(sub.handler.id)) continue;
            const uint32_t cand_id = st.orig_asm_handler_order[i];
            if (used_ids.contains(cand_id)) continue;
            const uint32_t old_tmp_id = sub.handler.id;
            sub.handler.id = cand_id;
            const bool is_pub = (sub.handler.flags & 0x08u) != 0u;
            sub.handler.flags = (st.existing_handlers.at(cand_id).flags & ~0x08u) | (is_pub ? 0x08u : 0u);
            for (auto& ea : st.pending_attrs) {
                if (ea.targetId == old_tmp_id) ea.targetId = cand_id;
                if (ea.ownerId == old_tmp_id) ea.ownerId = cand_id;
            }
            used_ids.insert(cand_id);
        }
    }
}

} // namespace compiler_commit_detail

} // namespace easycore_ide::core
