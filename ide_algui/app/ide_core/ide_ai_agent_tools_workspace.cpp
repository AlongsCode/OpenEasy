#include "ide_core/ide_ai_agent_internal.hpp"

#include "easy_lang/ui_dsl.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "eobjparse/universal_layout.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

namespace {

std::string strip_dollar_prefix(std::string_view s) {
    std::string out = trim_copy(s);
    if (!out.empty() && out.front() == '$') out.erase(0, 1);
    return out;
}

std::string module_leaf_name(std::string_view p) {
    std::string s = strip_dollar_prefix(p);
    for (char& c : s) if (c == '\\') c = '/';
    const size_t sl = s.rfind('/');
    return (sl == std::string::npos) ? s : s.substr(sl + 1);
}

std::vector<AiLocalModuleInfo> collect_local_modules_for_ai(const IdeProjectDoc& doc, const AiHostHooks& hooks) {
    if (hooks.list_local_modules) {
        return hooks.list_local_modules();
    }
    std::vector<AiLocalModuleInfo> out;
    const auto dirs = collect_module_search_dirs({});
    const auto entries = scan_local_ec_modules(dirs, doc.module_passwords, /*index_symbols=*/false);
    std::unordered_set<std::string> ref_stems;
    std::unordered_set<std::string> ref_leaves;
    for (const auto& mr : doc.raw.moduleRecords.modules) {
        if (!mr.name.empty()) ref_stems.insert(lower_ascii(normalize_module_stem_for_match(mr.name)));
        const std::string lf = lower_ascii(module_leaf_name(mr.path));
        if (!lf.empty()) {
            ref_leaves.insert(lf);
            ref_stems.insert(lower_ascii(normalize_module_stem_for_match(lf)));
        }
    }
    out.reserve(entries.size());
    for (const auto& e : entries) {
        AiLocalModuleInfo item;
        item.name = e.display_name;
        item.file_name = e.file_name;
        item.path = e.path;
        item.version = e.version;
        item.encrypted = e.encrypted;
        item.is_legacy = e.is_legacy;
        const std::string lf = lower_ascii(e.file_name);
        const std::string st = lower_ascii(normalize_module_stem_for_match(e.display_name.empty() ? e.file_name : e.display_name));
        item.referenced = (ref_leaves.count(lf) != 0u) || (!st.empty() && ref_stems.count(st) != 0u);
        out.push_back(std::move(item));
    }
    return out;
}

bool resolve_local_module_path_for_ai(const IdeProjectDoc& doc, const AiHostHooks& hooks,
                                      std::string_view spec, std::string& out_path, std::string& out_name) {
    const std::string cleaned = strip_dollar_prefix(spec);
    if (cleaned.empty()) return false;
    std::error_code ec;
    const fs::path direct = utf8_to_fs_path(cleaned);
    if (fs::is_regular_file(direct, ec) && !ec) {
        out_path = fs_path_to_utf8(fs::weakly_canonical(direct, ec));
        if (ec || out_path.empty()) out_path = fs_path_to_utf8(direct);
        out_name = fs_path_to_utf8(direct.stem());
        return true;
    }
    const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
    if (!pdir.empty()) {
        const fs::path rel_cand = pdir / direct;
        if (fs::is_regular_file(rel_cand, ec) && !ec) {
            out_path = fs_path_to_utf8(fs::weakly_canonical(rel_cand, ec));
            if (ec || out_path.empty()) out_path = fs_path_to_utf8(rel_cand);
            out_name = fs_path_to_utf8(rel_cand.stem());
            return true;
        }
    }
    const auto locals = collect_local_modules_for_ai(doc, hooks);
    const std::string want_low = lower_ascii(cleaned);
    const std::string want_leaf = lower_ascii(module_leaf_name(cleaned));
    const std::string want_stem = lower_ascii(normalize_module_stem_for_match(cleaned));

    const AiLocalModuleInfo* best = nullptr;
    int best_rank = -1;
    std::vector<uint32_t> best_ver;
    for (const auto& m : locals) {
        int rank = -1;
        const std::string p_low = lower_ascii(m.path);
        const std::string f_low = lower_ascii(m.file_name);
        const std::string n_low = lower_ascii(m.name);
        const std::string s_low = lower_ascii(normalize_module_stem_for_match(m.name.empty() ? m.file_name : m.name));
        const std::string sf_low = lower_ascii(normalize_module_stem_for_match(m.file_name));
        if (p_low == want_low || f_low == want_leaf || f_low == want_low) {
            rank = 4;
        } else if (!n_low.empty() && n_low == want_low) {
            rank = 3;
        } else if (!want_stem.empty() && (s_low == want_stem || sf_low == want_stem)) {
            rank = 2;
        } else if (contains_ci(m.name, cleaned) || contains_ci(m.file_name, cleaned)) {
            rank = 1;
        }
        if (rank < 0) continue;
        const auto ver = extract_module_version_tuple(m.file_name.empty() ? m.path : m.file_name);
        if (!best || rank > best_rank || (rank == best_rank && ver > best_ver)) {
            best = &m;
            best_rank = rank;
            best_ver = ver;
        }
    }
    if (!best) return false;
    out_path = best->path;
    out_name = !best->name.empty() ? best->name : best->file_name;
    return true;
}

std::string synthesize_live_eproj_json(const IdeProjectDoc& doc) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_str(m.get(), root, "standard", "easy");
    add_str(m.get(), root, "name",
            doc.raw.userInfo.programName.empty() ? std::string("未命名工程") : doc.raw.userInfo.programName);
    add_str(m.get(), root, "target", compile_target_name(doc.raw.systemInfo.target));
    if (!doc.raw.userInfo.author.empty()) add_str(m.get(), root, "author", doc.raw.userInfo.author);
    if (!doc.raw.userInfo.programDescription.empty()) add_str(m.get(), root, "description", doc.raw.userInfo.programDescription);

    yyjson_mut_val* ver = yyjson_mut_obj_add_obj(m.get(), root, "version");
    yyjson_mut_obj_add_uint(m.get(), ver, "major", doc.raw.userInfo.major);
    yyjson_mut_obj_add_uint(m.get(), ver, "minor", doc.raw.userInfo.minor);
    yyjson_mut_obj_add_uint(m.get(), ver, "build", doc.raw.userInfo.build);
    yyjson_mut_obj_add_uint(m.get(), ver, "revision", doc.raw.userInfo.revision);

    yyjson_mut_val* libs = yyjson_mut_obj_add_arr(m.get(), root, "libraries");
    std::unordered_set<std::string> seen_libs;
    for (const auto& lib : doc.raw.program.libraries) {
        std::string stem = lib.file;
        if (const size_t dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
        const std::string low = lower_ascii(stem);
        if (!low.empty() && seen_libs.insert(low).second) {
            yyjson_mut_arr_add_strcpy(m.get(), libs, stem.c_str());
        }
    }

    yyjson_mut_val* mods = yyjson_mut_obj_add_arr(m.get(), root, "modules");
    for (const auto& mr : doc.raw.moduleRecords.modules) {
        yyjson_mut_val* mo = yyjson_mut_arr_add_obj(m.get(), mods);
        add_str(m.get(), mo, "name", mr.name);
        add_str(m.get(), mo, "path", mr.path);
        yyjson_mut_obj_add_bool(m.get(), mo, "reExport", (mr.flags & 1u) != 0u);
    }

    char* raw_str = yyjson_mut_write(m.get(), YYJSON_WRITE_PRETTY, nullptr);
    if (!raw_str) return "{}";
    std::string out(raw_str);
    std::free(raw_str);
    return out;
}

bool format_universal_form_to_ui_dsl(const eobjparse::Project& proj, size_t form_idx,
                                     std::string& out_dsl, std::string& out_err) {
    if (form_idx >= proj.resource.forms.size()) return false;
    const auto& form = proj.resource.forms[form_idx];
    const auto* lc = eobjparse::universal::layout(proj.resource, form);
    const auto* sc = eobjparse::universal::style(proj.resource, form);

    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);

    int64_t ver = 1;
    yyjson_mut_val* win_val = nullptr;
    if (lc && !lc->decodedValue.text.empty()) {
        constexpr yyjson_read_flag kJsonc = YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
        DocPtr ld(yyjson_read_opts(const_cast<char*>(lc->decodedValue.text.data()),
                                   lc->decodedValue.text.size(), kJsonc, nullptr, nullptr),
                  &yyjson_doc_free);
        if (ld && yyjson_is_obj(yyjson_doc_get_root(ld.get()))) {
            yyjson_val* lr = yyjson_doc_get_root(ld.get());
            if (yyjson_val* lv = yyjson_obj_get(lr, "version"); yyjson_is_int(lv)) ver = yyjson_get_sint(lv);
            if (yyjson_val* lw = yyjson_obj_get(lr, "window"); yyjson_is_obj(lw)) {
                win_val = yyjson_val_mut_copy(mdoc.get(), lw);
            }
        }
    }
    if (!win_val) {
        win_val = yyjson_mut_obj(mdoc.get());
        add_str(mdoc.get(), win_val, "title", form.name);
        yyjson_mut_obj_add_int(mdoc.get(), win_val, "width", form.units.empty() ? 400 : form.units.front().width);
        yyjson_mut_obj_add_int(mdoc.get(), win_val, "height", form.units.empty() ? 280 : form.units.front().height);
        yyjson_mut_obj_add_arr(mdoc.get(), win_val, "children");
    }
    yyjson_mut_obj_add_int(mdoc.get(), root, "version", ver);
    yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "algui");
    yyjson_mut_obj_add_str(mdoc.get(), root, "kind",
                           eobjparse::universal::is_page(form) ? "algui_page" : "algui_window");
    add_str(mdoc.get(), root, "name", form.name);
    if (sc && !sc->decodedValue.text.empty()) {
        add_str(mdoc.get(), root, "styleCss", sc->decodedValue.text);
    }
    yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_val);

    const std::string combined = dump_mut_doc(mdoc.get());
    easy_lang::UiConvertOptions uopts;
    uopts.pretty = true;
    uopts.default_backend = "algui";
    const auto conv = easy_lang::json_to_eui(combined, uopts);
    if (!conv.ok) {
        out_err = conv.error;
        return false;
    }
    out_dsl = conv.output;
    return true;
}

} // namespace

namespace ai_detail {

size_t find_referenced_module_index_for_ai(const eobjparse::Project& raw, std::string_view spec) {
    const std::string cleaned = strip_dollar_prefix(spec);
    if (cleaned.empty()) return std::string::npos;
    const std::string want_low = lower_ascii(cleaned);
    const std::string want_leaf = lower_ascii(module_leaf_name(cleaned));
    const std::string want_stem = lower_ascii(normalize_module_stem_for_match(cleaned));
    const auto& mods = raw.moduleRecords.modules;
    for (size_t i = 0; i < mods.size(); ++i) {
        const std::string p_low = lower_ascii(strip_dollar_prefix(mods[i].path));
        const std::string n_low = lower_ascii(mods[i].name);
        const std::string l_low = lower_ascii(module_leaf_name(mods[i].path));
        if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf)) {
            return i;
        }
    }
    if (!want_stem.empty()) {
        for (size_t i = 0; i < mods.size(); ++i) {
            const std::string ns = lower_ascii(normalize_module_stem_for_match(mods[i].name));
            const std::string ps = lower_ascii(normalize_module_stem_for_match(module_leaf_name(mods[i].path)));
            if ((!ns.empty() && ns == want_stem) || (!ps.empty() && ps == want_stem)) {
                return i;
            }
        }
    }
    return std::string::npos;
}

bool add_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                       const std::string& spec, const std::string& password,
                       std::string& out_name, std::string& out_path,
                       bool& out_already_ref, std::string& out_err) {
    out_already_ref = false;
    if (const size_t existing = find_referenced_module_index_for_ai(doc.raw, spec); existing != std::string::npos) {
        out_already_ref = true;
        out_name = doc.raw.moduleRecords.modules[existing].name;
        out_path = doc.raw.moduleRecords.modules[existing].path;
        return true;
    }
    if (hooks.add_module) {
        if (!hooks.add_module(spec, password, out_name, out_path, out_err)) {
            return false;
        }
        return true;
    }
    std::string resolved_path, resolved_name;
    if (!resolve_local_module_path_for_ai(doc, hooks, spec, resolved_path, resolved_name)) {
        out_err = "未在本地模块目录找到匹配的 .ec 模块：" + spec + "（请先调用 manage_module(action=\"list_local\") 查看可用模块）。";
        return false;
    }
    if (const size_t existing = find_referenced_module_index_for_ai(doc.raw, resolved_path); existing != std::string::npos) {
        out_already_ref = true;
        out_name = doc.raw.moduleRecords.modules[existing].name;
        out_path = doc.raw.moduleRecords.modules[existing].path;
        return true;
    }
    const std::string pw = !password.empty() ? password : lookup_module_password(doc, resolved_path, resolved_name);
    if (!add_module_reference(doc.raw, resolved_path, pw, out_err)) {
        return false;
    }
    if (!pw.empty()) remember_module_password(doc, resolved_path, pw);
    doc.dirty = true;
    if (!doc.raw.moduleRecords.modules.empty()) {
        out_name = doc.raw.moduleRecords.modules.back().name;
        out_path = doc.raw.moduleRecords.modules.back().path;
    } else {
        out_name = resolved_name;
        out_path = resolved_path;
    }
    if (hooks.on_project_mutated) hooks.on_project_mutated();
    return true;
}

bool remove_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                          const std::string& spec, std::string& out_name, std::string& out_err) {
    if (hooks.remove_module) {
        return hooks.remove_module(spec, out_name, out_err);
    }
    const size_t idx = find_referenced_module_index_for_ai(doc.raw, spec);
    if (idx == std::string::npos) {
        out_err = "当前工程未引用匹配的易模块：" + spec;
        return false;
    }
    out_name = !doc.raw.moduleRecords.modules[idx].name.empty()
        ? doc.raw.moduleRecords.modules[idx].name
        : doc.raw.moduleRecords.modules[idx].path;
    const std::string removed_path = doc.raw.moduleRecords.modules[idx].path;
    if (!remove_module_reference(doc.raw, idx, out_err)) {
        return false;
    }
    remember_module_password(doc, removed_path, "");
    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();
    return true;
}

AiToolExecutionResult tool_ensure_support_library(IdeProjectDoc& doc,
                                                  const SdkMetadataIndex& sdk,
                                                  const AiWorkspaceKnowledge& kb,
                                                  const AiHostHooks& hooks,
                                                  yyjson_val* args) {
    std::string stem = trim_copy(get_arg_str(args, "library"));
    if (stem.empty()) stem = trim_copy(get_arg_str(args, "stem"));
    std::string action = lower_ascii(trim_copy(get_arg_str(args, "action")));
    if (action.empty()) action = stem.empty() ? "list" : "enable";

    auto attach_lib_skill = [&](yyjson_mut_doc* m, yyjson_mut_val* root, std::string_view lib_stem) {
        if (const AiSkillEntry* sk = find_skill_for_library(kb, lib_stem)) {
            yyjson_mut_obj_add_bool(m, root, "hasSkill", true);
            add_str(m, root, "skillName", sk->name);
            if (!sk->description.empty()) add_str(m, root, "skillDescription", sk->description);
            add_str(m, root, "hint",
                    "该支持库自带避坑技能，请调用 read_skill(\"" + sk->name + "\") 查看生命周期、模板与常见陷阱。");
        }
    };

    if (action == "list") {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);

        yyjson_mut_val* enabled = yyjson_mut_obj_add_arr(m.get(), root, "enabled");
        for (size_t i = 0; i < doc.raw.program.libraries.size(); ++i) {
            const auto& l = doc.raw.program.libraries[i];
            yyjson_mut_val* lo = yyjson_mut_arr_add_obj(m.get(), enabled);
            yyjson_mut_obj_add_uint(m.get(), lo, "slot", i);
            add_str(m.get(), lo, "file", l.file);
            add_str(m.get(), lo, "name", l.name);
            if (const AiSkillEntry* sk = find_skill_for_library(kb, l.file)) {
                add_str(m.get(), lo, "skillName", sk->name);
            }
        }
        yyjson_mut_val* avail = yyjson_mut_obj_add_arr(m.get(), root, "available");
        if (hooks.list_available_libraries) {
            for (const auto& s : hooks.list_available_libraries()) {
                yyjson_mut_arr_add_strncpy(m.get(), avail, s.data(), s.size());
            }
        }
        yyjson_mut_val* with_skills = yyjson_mut_obj_add_arr(m.get(), root, "librariesWithSkills");
        for (const auto& s : kb.skills) {
            if (!s.library_stem.empty()) {
                yyjson_mut_arr_add_strncpy(m.get(), with_skills, s.library_stem.data(), s.library_stem.size());
            }
        }
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "enable") {
        if (stem.empty()) return {false, false, make_error_json("请提供要启用的支持库短名（library）。")};
        const std::string norm = normalize_core_aware_lib_stem(stem);
        for (size_t i = 0; i < doc.raw.program.libraries.size(); ++i) {
            if (normalize_core_aware_lib_stem(doc.raw.program.libraries[i].file) == norm ||
                sdk.matches_library(static_cast<uint16_t>(i), norm)) {
                MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
                yyjson_mut_val* root = yyjson_mut_obj(m.get());
                yyjson_mut_doc_set_root(m.get(), root);
                yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
                yyjson_mut_obj_add_bool(m.get(), root, "alreadyEnabled", true);
                add_str(m.get(), root, "library", norm);
                attach_lib_skill(m.get(), root, norm);
                return {true, false, dump_mut_doc(m.get())};
            }
        }
        if (!hooks.enable_library) {
            return {false, false, make_error_json("当前宿主未挂载动态启用支持库回调，无法自动启用“" + norm + "”。")};
        }
        std::string err;
        if (!hooks.enable_library(norm, err)) {
            return {false, false, make_error_json(err.empty() ? ("启用支持库失败：" + norm) : err)};
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "enabled", true);
        add_str(m.get(), root, "library", norm);
        attach_lib_skill(m.get(), root, norm);
        return {true, true, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("不支持的 action：" + action + "（仅支持 list / enable）。")};
}

AiToolExecutionResult tool_check_project(IdeProjectDoc& doc,
                                         const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    const bool run_ext = get_arg_bool(args, "run_external").value_or(true);

    struct CheckIssue {
        bool        is_error = true;
        std::string file;
        int32_t     line = 0;
        std::string code;
        std::string sub;
        std::string message;
    };
    std::vector<CheckIssue> issues;
    std::optional<IdeProjectDoc> doc_copy;

    // 阶段 1：仅在宿主 UI 线程内完成快速内存校验与只读快照拷贝，不阻塞 UI 线程与停止按钮。
    run_in_host(hooks, [&] {
        eobjparse::Project scratch = doc.raw;
        const auto visible = compute_program_tree_assembly_visibility(scratch);

        auto push_issue = [&](bool is_error, std::string_view file, int32_t line,
                              std::string_view code, std::string_view sub, std::string_view msg) {
            issues.push_back({is_error, std::string(file), line, std::string(code),
                              std::string(sub), std::string(msg)});
        };

        if (const std::string fterr = eobjparse::universal::form_target_error(scratch.resource, scratch.systemInfo.target);
            !fterr.empty()) {
            push_issue(true, "project", 0, "UI001", "", fterr);
        }

        for (size_t fi = 0; fi < scratch.resource.forms.size(); ++fi) {
            const auto& f = scratch.resource.forms[fi];
            if (!eobjparse::universal::is_form(f)) continue;
            const auto* lc = eobjparse::universal::layout(scratch.resource, f);
            if (!lc) {
                push_issue(true, f.name, 0, "UI002", "", "全平台页面/窗口缺少布局资源。");
                continue;
            }
            std::string verr;
            if (!validate_universal_layout_json(lc->decodedValue.text, scratch, f.name, verr)) {
                push_issue(true, f.name, 0, "UI003", "", verr);
            }
        }

        for (size_t ai = 0; ai < scratch.program.assemblies.size(); ++ai) {
            if (ai < visible.size() && !visible[ai]) continue;
            const std::string asm_name = scratch.program.assemblies[ai].name;
            const std::string src = ec::core::format_assembly_source(scratch, ai, &sdk);
            CodeCommitResult cr;
            (void)commit_assembly_source(scratch, ai, src, sdk, cr);
            for (const auto& d : cr.diagnostics) {
                push_issue(d.kind == 0, asm_name, d.line, d.code, d.sub_name, d.message);
            }
        }

        if (run_ext && hooks.run_external_check) {
            doc_copy = doc;
        }
    });

    // 阶段 2：在 run_in_host 外部（工作线程）调用外部 easycl check，避免冻结 UI 线程。
    std::string ext_summary;
    if (run_ext && hooks.run_external_check && doc_copy.has_value()) {
        std::vector<BuildDiagnostic> ext_diags;
        hooks.run_external_check(*doc_copy, ext_diags, ext_summary);
        for (const auto& d : ext_diags) {
            if (d.kind == 0) {
                issues.push_back({true, d.file, d.line, d.code, {}, d.message});
            } else if (d.kind == 1) {
                issues.push_back({false, d.file, d.line, d.code, {}, d.message});
            }
        }
    }

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_val* err_arr = yyjson_mut_obj_add_arr(m.get(), root, "errors");
    yyjson_mut_val* warn_arr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    size_t error_count = 0;
    size_t warning_count = 0;
    for (const auto& it : issues) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), it.is_error ? err_arr : warn_arr);
        add_str(m.get(), o, "file", it.file);
        yyjson_mut_obj_add_int(m.get(), o, "line", it.line);
        add_str(m.get(), o, "code", it.code);
        if (!it.sub.empty()) add_str(m.get(), o, "subprogram", it.sub);
        add_str(m.get(), o, "message", it.message);
        if (it.is_error) ++error_count;
        else ++warning_count;
    }

    yyjson_mut_obj_add_bool(m.get(), root, "ok", error_count == 0);
    yyjson_mut_obj_add_uint(m.get(), root, "errorCount", error_count);
    yyjson_mut_obj_add_uint(m.get(), root, "warningCount", warning_count);
    if (!ext_summary.empty()) add_str(m.get(), root, "externalSummary", ext_summary);
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_manage_module(IdeProjectDoc& doc,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    const std::string action = lower_ascii(get_arg_str(args, "action", "list_referenced"));
    const std::string mod_spec = trim_copy(get_arg_str(args, "module"));
    const std::string query = trim_copy(get_arg_str(args, "query"));
    const std::string password = get_arg_str(args, "password");

    if (action == "list_local") {
        const auto locals = collect_local_modules_for_ai(doc, hooks);
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "modules");
        size_t count = 0;
        for (const auto& item : locals) {
            if (!query.empty() && !contains_ci(item.name, query) && !contains_ci(item.file_name, query)) {
                continue;
            }
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
            add_str(m.get(), o, "name", item.name);
            add_str(m.get(), o, "fileName", item.file_name);
            add_str(m.get(), o, "path", item.path);
            if (!item.version.empty()) add_str(m.get(), o, "version", item.version);
            yyjson_mut_obj_add_bool(m.get(), o, "encrypted", item.encrypted);
            yyjson_mut_obj_add_bool(m.get(), o, "referenced", item.referenced);
            yyjson_mut_obj_add_bool(m.get(), o, "isLegacy", item.is_legacy);
            ++count;
        }
        yyjson_mut_obj_add_uint(m.get(), root, "count", count);
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "list_referenced") {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "modules");
        const auto& mods = doc.raw.moduleRecords.modules;
        for (size_t i = 0; i < mods.size(); ++i) {
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
            yyjson_mut_obj_add_uint(m.get(), o, "index", i);
            add_str(m.get(), o, "name", mods[i].name);
            add_str(m.get(), o, "path", mods[i].path);
            yyjson_mut_obj_add_bool(m.get(), o, "reexport", (mods[i].flags & 1u) != 0u);
            const std::string resolved = resolve_module_reference_path(mods[i].path, doc.path_utf8, {});
            if (!resolved.empty()) add_str(m.get(), o, "resolvedPath", resolved);
            yyjson_mut_obj_add_bool(m.get(), o, "existsOnDisk", !resolved.empty());
        }
        yyjson_mut_obj_add_uint(m.get(), root, "count", mods.size());
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "add") {
        if (mod_spec.empty()) return {false, false, make_error_json("action=add 时必须提供 module（模块名、文件名或 .ec 路径）。")};
        std::string out_name, out_path, err;
        bool already_ref = false;
        if (!add_module_for_ai(doc, hooks, mod_spec, password, out_name, out_path, already_ref, err)) {
            return {false, false, make_error_json(err.empty() ? "添加易模块引用失败。" : err)};
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "alreadyReferenced", already_ref);
        add_str(m.get(), root, "name", out_name);
        add_str(m.get(), root, "path", out_path);
        return {true, !already_ref, dump_mut_doc(m.get())};
    }

    if (action == "remove") {
        if (mod_spec.empty()) return {false, false, make_error_json("action=remove 时必须提供 module（模块名或路径）。")};
        std::string out_name, err;
        if (!remove_module_for_ai(doc, hooks, mod_spec, out_name, err)) {
            return {false, false, make_error_json(err.empty() ? "移除易模块引用失败。" : err)};
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "removed", out_name);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (action == "reload") {
        if (mod_spec.empty()) {
            return {false, false, make_error_json("action=reload 时必须提供 module（模块名或路径）。")};
        }
        std::string out_name, err;
        bool changed = false;
        if (hooks.reload_module) {
            if (!hooks.reload_module(mod_spec, password, out_name, changed, err)) {
                return {false, false, make_error_json(err.empty() ? "重载易模块失败。" : err)};
            }
        } else {
            const size_t idx = find_referenced_module_index_for_ai(doc.raw, mod_spec);
            if (idx == std::string::npos) {
                return {false, false, make_error_json("当前工程未引用匹配的易模块：" + mod_spec)};
            }
            ModuleRefreshResult rres;
            if (!refresh_module_reference(doc, idx, password, rres, err, {})) {
                return {false, false, make_error_json(err.empty() ? "重载易模块失败。" : err)};
            }
            out_name = !rres.summary.name.empty() ? rres.summary.name : doc.raw.moduleRecords.modules[idx].name;
            changed = rres.changed;
            if (hooks.on_project_mutated) hooks.on_project_mutated();
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "name", out_name);
        yyjson_mut_obj_add_bool(m.get(), root, "changed", changed);
        return {true, changed, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("不支持的 action：" + action + "（仅支持 list_local / list_referenced / add / remove / reload）。")};
}

AiToolExecutionResult tool_list_project_files(const IdeProjectDoc& doc) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_val* files = yyjson_mut_obj_add_arr(m.get(), root, "files");

    std::unordered_set<std::string> seen;
    auto push_file = [&](const std::string& path, const char* kind, const std::string& label = {}) {
        if (!seen.insert(path).second) return;
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), files);
        add_str(m.get(), o, "path", path);
        add_str(m.get(), o, "kind", kind);
        if (!label.empty()) add_str(m.get(), o, "name", label);
    };

    // 1) 始终列出工程清单 *.eproj（已保存工程取真实文件名，未保存工程提供逻辑清单名）
    const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
    std::string manifest_name;
    if (!doc.path_utf8.empty()) {
        const fs::path pp = utf8_to_fs_path(doc.path_utf8);
        if (lower_ascii(fs_path_to_utf8(pp.extension())) == ".eproj") {
            manifest_name = fs_path_to_utf8(pp.filename());
        }
    }
    if (manifest_name.empty() && !pdir.empty()) {
        std::error_code ec0;
        const fs::path resolved_manifest = resolve_ez_manifest_path(pdir);
        if (!resolved_manifest.empty() && fs::is_regular_file(resolved_manifest, ec0)) {
            manifest_name = fs_path_to_utf8(resolved_manifest.filename());
        }
    }
    if (manifest_name.empty()) {
        const std::string base = is_safe_leaf_utf8(doc.raw.userInfo.programName)
            ? doc.raw.userInfo.programName : std::string("project");
        manifest_name = base + ".eproj";
    }
    push_file(manifest_name, "project_manifest", doc.raw.userInfo.programName);

    for (const auto& f : doc.raw.resource.forms) {
        push_file("src/" + f.name + ".ui.ez",
                  eobjparse::universal::is_form(f) ? "algui_ui" : "win32_ui", f.name);
        push_file("src/" + f.name + ".win.ez", "window_assembly", f.name);
    }
    const auto vis = compute_program_tree_assembly_visibility(doc.raw);
    for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
        if (i < vis.size() && vis[i] == 0u) continue;
        const auto& a = doc.raw.program.assemblies[i];
        if (a.IsWindow() || a.owner != 0u) {
            std::string stem = a.name;
            for (const auto& f : doc.raw.resource.forms) {
                if (f.id == a.owner) { stem = f.name; break; }
            }
            push_file("src/" + stem + ".win.ez", "window_assembly", a.name);
        } else if (a.IsClass()) {
            push_file("src/" + a.name + ".cls.ez", "class_module", a.name);
        } else {
            push_file("src/" + a.name + ".ez", "assembly", a.name);
        }
    }
    push_file("src/globals.global.ez", "globals");
    push_file("src/types.type.ez", "datatypes");
    push_file("src/extern.extern.ez", "dll");
    push_file("src/consts.const.ez", "constants");

    // 若工程已保存到磁盘，补充列出根目录及 assets/ 下的可见文本文件
    std::error_code ec;
    if (!pdir.empty() && fs::is_directory(pdir, ec) && !ec) {
        size_t extra = 0;
        for (fs::directory_iterator it(pdir, ec), end; !ec && it != end && extra < 24; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string fname = fs_path_to_utf8(it->path().filename());
            const std::string low = lower_ascii(fname);
            if (low.ends_with(".eproj") || is_safe_ai_text_asset_rel_path(fname)) {
                push_file(fname, low.ends_with(".eproj") ? "project_manifest" : "disk_text");
                ++extra;
            }
        }
        const fs::path assets_dir = pdir / "assets";
        if (fs::is_directory(assets_dir, ec) && !ec) {
            size_t asset_cnt = 0;
            for (fs::recursive_directory_iterator it(assets_dir, ec), end; !ec && it != end && asset_cnt < 32; it.increment(ec)) {
                if (!it->is_regular_file(ec)) continue;
                const fs::path relp = fs::relative(it->path(), pdir, ec);
                if (ec) continue;
                const std::string rel_u8 = normalize_rel_project_path(fs_path_to_utf8(relp));
                if (is_safe_ai_text_asset_rel_path(rel_u8)) {
                    push_file(rel_u8, "asset_text");
                    ++asset_cnt;
                }
            }
        }
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_read_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks, yyjson_val* args) {
    const std::string rel = normalize_rel_project_path(get_arg_str(args, "path"));
    if (rel.empty() || !easy_lang::is_safe_project_rel_path(rel)) {
        return {false, false, make_error_json("无效或越界的工程相对路径。")};
    }
    const size_t slash = rel.rfind('/');
    const std::string leaf = (slash == std::string::npos) ? rel : rel.substr(slash + 1);
    const std::string low = lower_ascii(leaf);

    std::string content;
    if (low.ends_with(".global.ez")) {
        content = ec::core::format_globals_source(doc.raw, &sdk);
    } else if (low.ends_with(".type.ez")) {
        content = ec::core::format_datatypes_source(doc.raw, &sdk);
    } else if (low.ends_with(".extern.ez")) {
        content = ec::core::format_dll_commands_source(doc.raw, &sdk);
    } else if (low.ends_with(".const.ez")) {
        content = ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant);
    } else if (low.ends_with(".ui.ez")) {
        const std::string stem = leaf.substr(0, leaf.size() - 6);
        size_t fi = std::string::npos;
        for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
            if (doc.raw.resource.forms[i].name == stem) { fi = i; break; }
        }
        if (fi == std::string::npos) return {false, false, make_error_json("未找到窗体：" + stem)};
        std::string derr;
        if (eobjparse::universal::is_form(doc.raw.resource.forms[fi])) {
            if (!format_universal_form_to_ui_dsl(doc.raw, fi, content, derr)) {
                return {false, false, make_error_json("导出全平台 .ui.ez 失败：" + derr)};
            }
        } else {
            std::vector<Win32UnitPropList> live_props;
            const bool has_live = hooks.read_win32_properties && hooks.read_win32_properties(fi, live_props);
            if (!format_win32_form_to_ui_dsl(doc.raw.resource.forms[fi], sdk, content, derr,
                                             has_live ? &live_props : nullptr)) {
                return {false, false, make_error_json("导出 Win32 .ui.ez 失败：" + derr)};
            }
        }
    } else if (low.ends_with(".win.ez") || low.ends_with(".cls.ez") || low.ends_with(".ez")) {
        const size_t ext_len = (low.ends_with(".win.ez") || low.ends_with(".cls.ez")) ? 7u : 3u;
        const std::string stem = leaf.substr(0, leaf.size() - ext_len);
        size_t ai = std::string::npos;
        const auto vis = compute_program_tree_assembly_visibility(doc.raw);
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
            if (i < vis.size() && vis[i] == 0u) continue;
            if (doc.raw.program.assemblies[i].name == stem) { ai = i; break; }
        }
        if (ai == std::string::npos) {
            const size_t fi = find_form_matching_asm_name(doc.raw, stem);
            if (fi != std::string::npos) {
                ai = assembly_index_for_form(doc.raw, doc.raw.resource.forms[fi]);
                if (ai == std::string::npos) {
                    const auto& fn = doc.raw.resource.forms[fi].name;
                    const std::string canonical =
                        (eobjparse::universal::is_page(doc.raw.resource.forms[fi]) ? "页面程序集" : "窗口程序集") +
                        std::string((!fn.empty() && fn[0] == '_') ? "" : "_") + fn;
                    content = ".版本 2\n\n.程序集 " + canonical + "\n";
                }
            }
        }
        if (content.empty()) {
            if (ai == std::string::npos) return {false, false, make_error_json("未找到代码文件：" + rel)};
            content = ec::core::format_assembly_source(doc.raw, ai, &sdk);
        }
    } else if (low.ends_with(".eproj")) {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty() || !read_file_utf8_capped(pdir / utf8_to_fs_path(rel), 256u * 1024u, content)) {
            content = synthesize_live_eproj_json(doc);
        }
    } else {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty() || !read_file_utf8_capped(pdir / utf8_to_fs_path(rel), 256u * 1024u, content)) {
            return {false, false, make_error_json("无法读取工程文件：" + rel)};
        }
    }

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "path", rel);
    add_str(m.get(), root, "content", number_source_lines(content, 1));
    return {true, false, dump_mut_doc(m.get())};
}

} // namespace ai_detail

} // namespace easycore_ide::core
