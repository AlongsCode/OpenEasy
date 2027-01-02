#include "ide_core/ide_ai_agent_internal.hpp"

#include "easy_lang/ui_dsl.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/universal_events.hpp"
#include "eobjparse/universal_layout.hpp"

#include <yyjson.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

namespace ai_detail {

AiToolExecutionResult tool_edit_assembly(IdeProjectDoc& doc,
                                         const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    size_t asm_idx = 0;
    std::string err;
    if (!resolve_assembly_index(doc.raw, args, asm_idx, err)) {
        const std::string want_asm = trim_copy(get_arg_str(args, "assembly"));
        const size_t fi = find_form_matching_asm_name(doc.raw, want_asm);
        if (fi == std::string::npos || !ensure_form_assembly(doc.raw, fi, asm_idx)) {
            return {false, false, make_error_json(err)};
        }
    }

    const std::string mode = lower_ascii(trim_copy(get_arg_str(args, "mode", "replace_all")));
    const std::string src_arg = get_arg_str(args, "source");
    const std::string sub_arg = trim_copy(get_arg_str(args, "subprogram"));

    std::string final_source;
    if (mode == "replace_all") {
        if (trim_copy(src_arg).empty()) {
            return {false, false, make_error_json("mode=replace_all 时必须提供非空 source。")};
        }
        final_source = src_arg;
    } else if (mode == "upsert_subprogram") {
        if (trim_copy(src_arg).empty()) {
            return {false, false, make_error_json("mode=upsert_subprogram 时必须提供非空 source。")};
        }
        const std::string existing = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
        std::string header;
        std::vector<SubprogramBlock> blocks;
        split_assembly_blocks(existing, header, blocks);

        std::string patch_header;
        std::vector<SubprogramBlock> incoming;
        split_assembly_blocks(src_arg, patch_header, incoming);
        if (incoming.empty()) {
            if (sub_arg.empty()) {
                return {false, false, make_error_json("upsert_subprogram 的 source 必须包含 .子程序 声明行（或指定 subprogram）。")};
            }
            SubprogramBlock wrapped;
            wrapped.name = sub_arg;
            wrapped.text = ".子程序 " + sub_arg + "\n" + src_arg;
            if (!wrapped.text.ends_with("\n")) wrapped.text.push_back('\n');
            incoming.push_back(std::move(wrapped));
        }
        for (auto& nb : incoming) {
            auto it = std::find_if(blocks.begin(), blocks.end(),
                                   [&](const SubprogramBlock& b) { return b.name == nb.name; });
            if (it != blocks.end()) {
                it->text = std::move(nb.text);
            } else {
                blocks.push_back(std::move(nb));
            }
        }
        final_source = header;
        for (const auto& b : blocks) {
            final_source += "\n";
            final_source += b.text;
        }
    } else if (mode == "delete_subprogram") {
        if (sub_arg.empty()) {
            return {false, false, make_error_json("mode=delete_subprogram 时必须提供 subprogram 名称。")};
        }
        const std::string existing = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
        std::string header;
        std::vector<SubprogramBlock> blocks;
        split_assembly_blocks(existing, header, blocks);
        const auto prev_n = blocks.size();
        std::erase_if(blocks, [&](const SubprogramBlock& b) { return b.name == sub_arg; });
        if (blocks.size() == prev_n) {
            return {false, false, make_error_json("未找到要删除的子程序“" + sub_arg + "”。")};
        }
        final_source = header;
        for (const auto& b : blocks) {
            final_source += "\n";
            final_source += b.text;
        }
    } else {
        return {false, false, make_error_json("不支持的 mode：" + mode + "（仅支持 replace_all / upsert_subprogram / delete_subprogram）。")};
    }

    const eobjparse::Project backup = doc.raw;
    CodeCommitResult cr;
    const bool ok = commit_assembly_source(doc.raw, asm_idx, final_source, sdk, cr);
    if (!ok) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "error", "程序集编译校验失败，已自动回滚，请根据 diagnostics 修正后重试。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    yyjson_mut_obj_add_uint(m.get(), root, "handlersCompiled", cr.handlers_compiled);
    yyjson_mut_obj_add_uint(m.get(), root, "statementsCompiled", cr.statements_compiled);
    yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_edit_declarations(IdeProjectDoc& doc,
                                             const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks,
                                             yyjson_val* args) {
    const std::string kind = lower_ascii(trim_copy(get_arg_str(args, "kind")));
    const std::string mode = lower_ascii(trim_copy(get_arg_str(args, "mode", "replace_all")));
    const std::string src_arg = get_arg_str(args, "source");

    if (kind != "globals" && kind != "datatypes" && kind != "dll" && kind != "constants") {
        return {false, false, make_error_json("无效声明类型 kind（支持 globals / datatypes / dll / constants）。")};
    }
    if (mode != "replace_all" && mode != "append") {
        return {false, false, make_error_json("无效 mode（支持 replace_all / append）。")};
    }

    std::string final_source = src_arg;
    if (mode == "append") {
        std::string existing;
        if (kind == "globals")        existing = ec::core::format_globals_source(doc.raw, &sdk);
        else if (kind == "datatypes") existing = ec::core::format_datatypes_source(doc.raw, &sdk);
        else if (kind == "dll")       existing = ec::core::format_dll_commands_source(doc.raw, &sdk);
        else                          existing = ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant);
        if (!existing.empty() && existing.back() != '\n') existing.push_back('\n');
        final_source = existing + strip_version_header(src_arg);
    }

    const eobjparse::Project backup = doc.raw;
    CodeCommitResult cr;
    bool ok = false;
    if (kind == "globals") {
        ok = commit_globals_source(doc.raw, final_source, sdk, cr);
    } else if (kind == "datatypes") {
        ok = commit_datatypes_source(doc.raw, final_source, sdk, cr);
    } else if (kind == "dll") {
        ok = commit_dll_commands_source(doc.raw, final_source, sdk, cr);
    } else {
        ok = commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, final_source, cr, &sdk);
    }

    if (!ok) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "error", "声明表编译校验失败，已自动回滚。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "kind", kind);
    yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_bind_event(IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiHostHooks& hooks,
                                      yyjson_val* args) {
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const std::string component = trim_copy(get_arg_str(args, "component"));
    const std::string event_req = trim_copy(get_arg_str(args, "event"));
    if (event_req.empty()) {
        return {false, false, make_error_json("请提供要绑定的事件名称（event，例如“被单击”或“创建完毕”）。")};
    }

    const eobjparse::Project backup = doc.raw;
    const auto uinfo = eobjparse::universal::describe(doc.raw.resource.forms[form_idx]);
    const bool is_uni = uinfo.id != 0;
    if (is_uni) {
        (void)sync_universal_form(doc.raw, form_idx, sdk);
    }

    size_t asm_idx = std::string::npos;
    if (!ensure_form_assembly(doc.raw, form_idx, asm_idx) || asm_idx >= doc.raw.program.assemblies.size()) {
        doc.raw = backup;
        return {false, false, make_error_json("无法为目标窗体定位或创建配套窗口程序集。")};
    }

    const auto& form = doc.raw.resource.forms[form_idx];
    const std::string asm_source = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
    const bool target_is_form = component.empty() || component == form.name;

    std::string unit_name = target_is_form ? form.name : component;
    UnitEventOption chosen;
    bool found_event = false;

    if (is_uni && target_is_form) {
        for (const auto& fe : eobjparse::universal::form_events(uinfo.page)) {
            if (fe.name == event_req || fe.key == event_req) {
                chosen.name = std::string(fe.name);
                chosen.return_type = fe.veto ? edk::abi::Raw(edk::abi::SystemDataType::Bool) : 0u;
                found_event = true;
                break;
            }
        }
        if (!found_event) {
            std::string avail;
            for (const auto& fe : eobjparse::universal::form_events(uinfo.page)) {
                if (!avail.empty()) avail += "、";
                avail += fe.name;
            }
            doc.raw = backup;
            return {false, false, make_error_json("该全平台" + std::string(uinfo.page ? "页面" : "窗口") +
                                                  "不支持事件“" + event_req + "”（可选：" + avail + "）。")};
        }
    } else if (is_uni) {
        const auto ctrls = universal_controls(doc.raw, &sdk);
        uint32_t data_type = 0;
        bool ctrl_found = false;
        for (const auto& c : ctrls) {
            if (c.window == form.name && (c.name == component || c.key == component)) {
                unit_name = c.name;
                data_type = c.type;
                ctrl_found = true;
                break;
            }
        }
        if (!ctrl_found) {
            // 回退检查 form.units
            for (size_t ui = 1; ui < form.units.size(); ++ui) {
                if (form.units[ui].name == component) {
                    unit_name = form.units[ui].name;
                    data_type = form.units[ui].dataType;
                    ctrl_found = true;
                    break;
                }
            }
        }
        if (!ctrl_found) {
            doc.raw = backup;
            return {false, false, make_error_json("在“" + form.name + "”中未找到名为“" + component + "”的组件。")};
        }
        const auto opts = collect_unit_events(sdk, data_type, unit_name, asm_source);
        const auto* tm = sdk.find_type_by_id(data_type);
        for (const auto& o : opts) {
            if (o.is_separator) continue;
            if (o.name == event_req) {
                chosen = o;
                found_event = true;
                break;
            }
        }
        if (!found_event && tm) {
            // 也支持按 AlGUI 英文事件 key 匹配（例如 "click" -> "被单击"）
            for (size_t ei = 0; ei < tm->events.size(); ++ei) {
                if (!tm->events[ei].key.empty() && tm->events[ei].key == event_req) {
                    for (const auto& o : opts) {
                        if (!o.is_separator && o.name == tm->events[ei].name) {
                            chosen = o;
                            found_event = true;
                            break;
                        }
                    }
                    break;
                }
            }
        }
        if (!found_event) {
            if (tm && !opts.empty()) {
                std::string avail;
                for (const auto& o : opts) {
                    if (o.is_separator) continue;
                    if (!avail.empty()) avail += "、";
                    avail += o.name;
                }
                doc.raw = backup;
                return {false, false, make_error_json("组件“" + unit_name + "”不支持事件“" + event_req +
                                                      "”（可选：" + avail + "）。")};
            }
            // 无完整元数据时的默认回退（无参事件）
            chosen.name = event_req;
            found_event = true;
        }
    } else {
        // Win32 传统窗体
        const eobjparse::sections::FormUnit* unit = nullptr;
        if (target_is_form && !form.units.empty()) {
            unit = &form.units.front();
            unit_name = form.name;
        } else {
            for (const auto& u : form.units) {
                if (u.name == component) {
                    unit = &u;
                    unit_name = u.name;
                    break;
                }
            }
        }
        if (!unit) {
            doc.raw = backup;
            return {false, false, make_error_json("在窗体“" + form.name + "”中未找到组件“" + component + "”。")};
        }
        const auto opts = collect_unit_events(sdk, unit->dataType, unit_name, asm_source);
        for (const auto& o : opts) {
            if (!o.is_separator && o.name == event_req) {
                chosen = o;
                found_event = true;
                break;
            }
        }
        if (!found_event) {
            std::string avail;
            for (const auto& o : opts) {
                if (o.is_separator) continue;
                if (!avail.empty()) avail += "、";
                avail += o.name;
            }
            doc.raw = backup;
            return {false, false, make_error_json("Win32 组件“" + unit_name + "”未匹配事件“" + event_req +
                                                  "”（可选：" + avail + "）。")};
        }
    }

    const std::string handler_name = event_handler_name(unit_name, chosen.name);
    if (source_has_subprogram(asm_source, handler_name)) {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "alreadyExists", true);
        add_str(m.get(), root, "handlerName", handler_name);
        yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
        return {true, false, dump_mut_doc(m.get())};
    }

    const std::string stub = build_event_handler_sub_source(unit_name, chosen, sdk);
    std::string updated_source = asm_source;
    if (!updated_source.empty() && updated_source.back() != '\n') updated_source.push_back('\n');
    updated_source += stub;

    CodeCommitResult cr;
    if (!commit_assembly_source(doc.raw, asm_idx, updated_source, sdk, cr)) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        add_str(m.get(), root, "error", "生成事件子程序后提交编译失败。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_bool(m.get(), root, "created", true);
    add_str(m.get(), root, "handlerName", handler_name);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    add_str(m.get(), root, "generatedStub", trim_copy(stub));
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_write_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                              const AiHostHooks& hooks, yyjson_val* args) {
    const std::string rel = normalize_rel_project_path(get_arg_str(args, "path"));
    const std::string content = get_arg_str(args, "content");
    if (rel.empty() || !easy_lang::is_safe_project_rel_path(rel)) {
        return {false, false, make_error_json("无效或越界的工程相对路径。")};
    }
    const size_t slash = rel.rfind('/');
    const std::string leaf = (slash == std::string::npos) ? rel : rel.substr(slash + 1);
    const std::string low = lower_ascii(leaf);

    const eobjparse::Project backup = doc.raw;
    auto make_commit_fail = [&](const char* msg, const CodeCommitResult& cr) -> AiToolExecutionResult {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "path", rel);
        add_str(m.get(), root, "error", msg);
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    };

    if (low.ends_with(".global.ez") || low.ends_with(".type.ez") ||
        low.ends_with(".extern.ez") || low.ends_with(".const.ez")) {
        CodeCommitResult cr;
        bool ok = false;
        if (low.ends_with(".global.ez"))      ok = commit_globals_source(doc.raw, content, sdk, cr);
        else if (low.ends_with(".type.ez"))   ok = commit_datatypes_source(doc.raw, content, sdk, cr);
        else if (low.ends_with(".extern.ez")) ok = commit_dll_commands_source(doc.raw, content, sdk, cr);
        else                                  ok = commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, content, cr, &sdk);
        if (!ok) return make_commit_fail("声明文件编译校验失败，已自动回滚。", cr);
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
        append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".ui.ez")) {
        const std::string stem = leaf.substr(0, leaf.size() - 6);
        const bool is_uni = doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
        size_t fi = std::string::npos;
        for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
            if (doc.raw.resource.forms[i].name == stem) { fi = i; break; }
        }
        if (is_uni) {
            easy_lang::UiConvertOptions uopts;
            uopts.default_backend = "algui";
            const auto conv = easy_lang::eui_to_json(content, uopts);
            if (!conv.ok) return {false, false, make_error_json("解析全平台 .ui.ez 失败：" + conv.error)};
            DocPtr jd(yyjson_read(conv.output.data(), conv.output.size(), 0), &yyjson_doc_free);
            if (!jd || !yyjson_is_obj(yyjson_doc_get_root(jd.get()))) {
                return {false, false, make_error_json(".ui.ez 转换后的 JSON 无效。")};
            }
            yyjson_val* jr = yyjson_doc_get_root(jd.get());
            yyjson_val* jw = yyjson_obj_get(jr, "window");
            if (!yyjson_is_obj(jw)) return {false, false, make_error_json(".ui.ez 缺少窗口/页面根节点。")};
            const bool is_page = get_arg_str(jr, "kind") == "algui_page";
            if (fi == std::string::npos) {
                std::string cname;
                size_t asm_i = std::string::npos;
                if (!insert_new_form(doc.raw, cname, fi, asm_i, is_page)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建窗体/页面失败。")};
                }
                std::string rerr;
                if (cname != stem && !rename_form(doc.raw, fi, stem, rerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("重命名新建页面失败：" + rerr)};
                }
            }
            MutDocPtr lm(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* lr = yyjson_mut_obj(lm.get());
            yyjson_mut_doc_set_root(lm.get(), lr);
            yyjson_mut_obj_add_int(lm.get(), lr, "version", get_arg_int(jr, "version").value_or(1));
            yyjson_mut_obj_add_val(lm.get(), lr, "window", yyjson_val_mut_copy(lm.get(), jw));
            const std::string layout_json = dump_mut_doc(lm.get());
            const bool has_css = has_arg(jr, "styleCss");
            const std::string style_css = get_arg_str(jr, "styleCss");
            std::string verr;
            if (!validate_universal_layout_json(layout_json, doc.raw, doc.raw.resource.forms[fi].name, verr)) {
                doc.raw = backup;
                return {false, false, make_error_json(verr)};
            }
            std::string cerr;
            if (!apply_universal_ui_internal(doc, fi, sdk, hooks, layout_json,
                                             has_css ? &style_css : nullptr, "AI 写入 .ui.ez", cerr)) {
                doc.raw = backup;
                return {false, false, make_error_json(cerr)};
            }
        } else {
            if (fi == std::string::npos) {
                std::string cname;
                size_t asm_i = std::string::npos;
                if (!insert_new_form(doc.raw, cname, fi, asm_i, false)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建 Win32 窗体失败。")};
                }
                std::string rerr;
                if (cname != stem && !rename_form(doc.raw, fi, stem, rerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("重命名新建 Win32 窗体失败：" + rerr)};
                }
            }
            std::string derr;
            std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
            if (!apply_win32_form_ui_dsl(doc, fi, content, sdk, derr, &dsl_props)) {
                doc.raw = backup;
                return {false, false, make_error_json("应用 Win32 .ui.ez 失败：" + derr)};
            }
            if (!dsl_props.empty() && hooks.apply_win32_properties) {
                std::string perr;
                (void)hooks.apply_win32_properties(fi, dsl_props, perr);
            }
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_obj_add_uint(m.get(), root, "formIndex", fi);
        add_str(m.get(), root, "formName", doc.raw.resource.forms[fi].name);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".win.ez") || low.ends_with(".cls.ez") || low.ends_with(".ez")) {
        const bool is_win = low.ends_with(".win.ez");
        const bool is_cls = low.ends_with(".cls.ez");
        const size_t ext_len = (is_win || is_cls) ? 7u : 3u;
        const std::string stem = leaf.substr(0, leaf.size() - ext_len);
        const std::string decl_name = extract_declared_assembly_name(content);
        const std::string target_name = !decl_name.empty() ? decl_name : stem;

        size_t asm_idx = std::string::npos;
        const auto vis = compute_program_tree_assembly_visibility(doc.raw);
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
            if (i < vis.size() && vis[i] == 0u) continue;
            if (doc.raw.program.assemblies[i].name == target_name ||
                doc.raw.program.assemblies[i].name == stem) {
                asm_idx = i;
                break;
            }
        }
        if (asm_idx == std::string::npos) {
            size_t fi = find_form_matching_asm_name(doc.raw, target_name);
            if (fi == std::string::npos) fi = find_form_matching_asm_name(doc.raw, stem);
            if (fi != std::string::npos) {
                if (!ensure_form_assembly(doc.raw, fi, asm_idx)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("绑定窗口程序集失败。")};
                }
            } else {
                asm_idx = insert_new_assembly(doc.raw, is_cls, target_name);
                if (asm_idx >= doc.raw.program.assemblies.size()) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建程序集/类模块失败。")};
                }
                if (!target_name.empty() && doc.raw.program.assemblies[asm_idx].name != target_name) {
                    std::string rerr;
                    if (!rename_assembly(doc.raw, asm_idx, target_name, rerr)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("重命名程序集失败：" + rerr)};
                    }
                }
            }
        }

        CodeCommitResult cr;
        if (!commit_assembly_source(doc.raw, asm_idx, content, sdk, cr)) {
            return make_commit_fail("程序集编译校验失败，已自动回滚。", cr);
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
        yyjson_mut_obj_add_uint(m.get(), root, "handlersCompiled", cr.handlers_compiled);
        yyjson_mut_obj_add_uint(m.get(), root, "statementsCompiled", cr.statements_compiled);
        yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
        append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".eproj")) {
        constexpr yyjson_read_flag kJsonc = YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
        yyjson_read_err rerr{};
        DocPtr jd(yyjson_read_opts(const_cast<char*>(content.data()), content.size(), kJsonc, nullptr, &rerr),
                  &yyjson_doc_free);
        if (!jd || !yyjson_is_obj(yyjson_doc_get_root(jd.get()))) {
            return {false, false, make_error_json(std::string(".eproj JSONC 语法错误：") +
                                                  (rerr.msg ? rerr.msg : "根节点必须是对象"))};
        }
        yyjson_val* jr = yyjson_doc_get_root(jd.get());
        if (has_arg(jr, "name")) {
            const std::string nm = trim_copy(get_arg_str(jr, "name"));
            if (!nm.empty()) doc.raw.userInfo.programName = nm;
        }
        if (has_arg(jr, "author")) doc.raw.userInfo.author = get_arg_str(jr, "author");
        if (has_arg(jr, "description")) doc.raw.userInfo.programDescription = get_arg_str(jr, "description");
        if (yyjson_val* ver = yyjson_obj_get(jr, "version"); yyjson_is_obj(ver)) {
            if (auto v = get_arg_int(ver, "major")) doc.raw.userInfo.major = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "minor")) doc.raw.userInfo.minor = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "build")) doc.raw.userInfo.build = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "revision")) doc.raw.userInfo.revision = static_cast<uint32_t>(std::max<int64_t>(0, *v));
        }

        std::vector<std::string> enabled_libs;
        if (yyjson_val* libs = yyjson_obj_get(jr, "libraries"); yyjson_is_arr(libs)) {
            size_t idx, max;
            yyjson_val* item;
            yyjson_arr_foreach(libs, idx, max, item) {
                std::string stem;
                if (yyjson_is_str(item)) stem = trim_copy(yyjson_get_str(item));
                else if (yyjson_is_obj(item)) stem = trim_copy(get_arg_str(item, "name"));
                if (stem.empty()) continue;
                const std::string want = lower_ascii(stem);
                bool loaded = false;
                for (const auto& lib : doc.raw.program.libraries) {
                    std::string cur = lib.file;
                    if (const size_t dot = cur.rfind('.'); dot != std::string::npos) cur.resize(dot);
                    if (lower_ascii(cur) == want) { loaded = true; break; }
                }
                if (!loaded && hooks.enable_library) {
                    std::string lerr;
                    if (!hooks.enable_library(stem, lerr)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("启用 .eproj 支持库失败(" + stem + ")：" + lerr)};
                    }
                    enabled_libs.push_back(stem);
                }
            }
        }

        std::vector<std::string> added_mods;
        std::vector<std::string> removed_mods;
        if (yyjson_val* mods = yyjson_obj_get(jr, "modules"); yyjson_is_arr(mods)) {
            std::vector<std::string> desired_specs;
            size_t idx, max;
            yyjson_val* item;
            yyjson_arr_foreach(mods, idx, max, item) {
                std::string spec;
                if (yyjson_is_str(item)) {
                    spec = trim_copy(yyjson_get_str(item));
                } else if (yyjson_is_obj(item)) {
                    spec = trim_copy(get_arg_str(item, "path"));
                    if (spec.empty()) spec = trim_copy(get_arg_str(item, "name"));
                }
                if (!spec.empty()) desired_specs.push_back(spec);
            }
            // 移除未在清单中保留的已有模块
            for (size_t i = doc.raw.moduleRecords.modules.size(); i-- > 0;) {
                const auto& cur = doc.raw.moduleRecords.modules[i];
                bool keep = false;
                for (const auto& spec : desired_specs) {
                    if (find_referenced_module_index_for_ai(doc.raw, spec) == i) {
                        keep = true;
                        break;
                    }
                }
                if (!keep) {
                    const std::string spec_rm = !cur.path.empty() ? cur.path : cur.name;
                    std::string rname, rm_err;
                    if (!remove_module_for_ai(doc, hooks, spec_rm, rname, rm_err)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("同步移除 .eproj 模块失败：" + rm_err)};
                    }
                    removed_mods.push_back(rname);
                }
            }
            // 添加新声明的模块
            for (const auto& spec : desired_specs) {
                if (find_referenced_module_index_for_ai(doc.raw, spec) != std::string::npos) continue;
                std::string aname, apath, aerr;
                bool already = false;
                if (!add_module_for_ai(doc, hooks, spec, {}, aname, apath, already, aerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("同步添加 .eproj 模块失败(" + spec + ")：" + aerr)};
                }
                if (!already) added_mods.push_back(aname);
            }
        }

        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_val* el = yyjson_mut_obj_add_arr(m.get(), root, "enabledLibraries");
        for (const auto& s : enabled_libs) yyjson_mut_arr_add_strcpy(m.get(), el, s.c_str());
        yyjson_mut_val* am = yyjson_mut_obj_add_arr(m.get(), root, "addedModules");
        for (const auto& s : added_mods) yyjson_mut_arr_add_strcpy(m.get(), am, s.c_str());
        yyjson_mut_val* rm = yyjson_mut_obj_add_arr(m.get(), root, "removedModules");
        for (const auto& s : removed_mods) yyjson_mut_arr_add_strcpy(m.get(), rm, s.c_str());
        return {true, true, dump_mut_doc(m.get())};
    }

    if (is_safe_ai_text_asset_rel_path(rel)) {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty()) {
            return {false, false, make_error_json("当前工程尚未保存到磁盘目录，无法写入外部文本资源文件：" + rel + "（请先保存工程或改用 .const.ez 常量表）。")};
        }
        if (content.size() > 2u * 1024u * 1024u) {
            return {false, false, make_error_json("文本文件内容超过 2MB 上限。")};
        }
        const fs::path target = (pdir / utf8_to_fs_path(rel)).lexically_normal();
        std::error_code ec;
        if (target.has_parent_path()) {
            fs::create_directories(target.parent_path(), ec);
            if (ec) return {false, false, make_error_json("创建目标目录失败：" + ec.message())};
        }
        std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
        if (!ofs) return {false, false, make_error_json("无法写入工程文本文件：" + rel)};
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) return {false, false, make_error_json("写入工程文本文件失败：" + rel)};
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_obj_add_uint(m.get(), root, "bytesWritten", content.size());
        return {true, false, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("write_project_file 仅支持写入 .ez / .win.ez / .cls.ez / .ui.ez / .global.ez / .type.ez / .extern.ez / .const.ez / .eproj 及工程内 UTF-8 文本文件（.json/.txt/.md/.css 等）。")};
}

} // namespace ai_detail

} // namespace easycore_ide::core
