#include "ai/ai_panel_bridge_internal.hpp"
#include "ide_app.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "ide_universal_designer.hpp"

#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace easycore_ide::ai {

namespace {

namespace fs = std::filesystem;

uint64_t current_process_id() noexcept {
#ifdef _WIN32
    return static_cast<uint64_t>(_getpid());
#else
    return static_cast<uint64_t>(getpid());
#endif
}

std::string ascii_lower(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string module_path_leaf(std::string s) {
    if (!s.empty() && s.front() == '$') s.erase(0, 1);
    for (char& ch : s) {
        if (ch == '\\') ch = '/';
    }
    const size_t sl = s.rfind('/');
    return (sl == std::string::npos) ? s : s.substr(sl + 1);
}

void refresh_open_code_tabs_from_project(IdeApp& app) {
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& tab = app.doc_list[i];
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        std::string src;
        if (tab.asm_index >= 0 &&
            static_cast<size_t>(tab.asm_index) < app.project_doc.raw.program.assemblies.size()) {
            src = ec::core::format_assembly_source(
                app.project_doc.raw, static_cast<size_t>(tab.asm_index), &app.sdk_meta);
        } else if (tab.key == "code:globals") {
            src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:datatypes") {
            src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:dll") {
            src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:constants") {
            src = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
        } else {
            continue;
        }
        int32_t row_count = 0;
        algui_code_editor_load_source(tab.editor, src.c_str(), &row_count);
        tab.dirty = false;
        tab.unsaved = app.project_doc.dirty;
        clear_code_editor_error_marks(tab.editor);
    }
}

} // namespace

namespace detail {

std::string resolve_project_dir_from_app(const IdeApp& app) {
    if (app.project_doc.path_utf8.empty()) return {};
    const fs::path pp = core::utf8_to_fs_path(app.project_doc.path_utf8);
    return pp.has_parent_path() ? core::fs_path_to_utf8(pp.parent_path()) : std::string{};
}

void run_external_easycl_check_hook(const core::IdeProjectDoc& doc,
                                    const std::string& easycl_path,
                                    const std::string& toolchain_root,
                                    std::vector<core::BuildDiagnostic>& out_diags,
                                    std::string& out_summary) {
    if (easycl_path.empty()) {
        out_summary = "未检测到 easycl，已仅执行内置语义检查。";
        return;
    }
    std::error_code ec;
    const fs::path tmp_dir = fs::temp_directory_path(ec) / "easylens_ai_check";
    if (ec) {
        out_summary = "无法访问临时目录，跳过外部 easycl check。";
        return;
    }
    fs::create_directories(tmp_dir, ec);
    static std::atomic<uint64_t> s_check_seq{0};
    const uint64_t pid = current_process_id();
    const uint64_t seq = ++s_check_seq;
    const fs::path snap_path =
        tmp_dir / ("ai_check_" + std::to_string(pid) + "_" + std::to_string(seq) + ".e");
    const std::string snap_utf8 = core::fs_path_to_utf8(snap_path);

    struct TempFileGuard {
        fs::path path;
        ~TempFileGuard() {
            if (!path.empty()) {
                std::error_code rm_ec;
                fs::remove(path, rm_ec);
            }
        }
    } snap_guard{snap_path};

    const auto bytes = eobjparse::WriteProjectBytes(doc.raw);
    {
        std::ofstream ofs(snap_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            out_summary = "无法写出临时工程快照，跳过外部 easycl check。";
            return;
        }
        ofs.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        if (!ofs) {
            out_summary = "写出临时工程快照失败，跳过外部 easycl check。";
            return;
        }
    }

    std::vector<std::string> args = {"check", snap_utf8};
    if (!doc.path_utf8.empty()) {
        args.push_back("--source-origin");
        args.push_back(doc.path_utf8);
    }
    if (!toolchain_root.empty()) {
        args.push_back("--toolchain");
        args.push_back(toolchain_root);
    }
    const bool check_dead_loop = core::load_ide_general_settings().check_dead_loop;
    args.push_back(check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");

    int32_t exit_code = -1;
    std::vector<std::string> raw_lines;
    const bool launched = ec::platform::run_process_capture(
        easycl_path, args, "",
        [&](const std::string& line) {
            core::BuildDiagnostic diag;
            std::string clean;
            if (core::parse_easycl_diagnostic_line(line, doc, diag, clean)) {
                out_diags.push_back(std::move(diag));
            }
            const std::string trimmed = trim_copy(line);
            if (!trimmed.empty() && raw_lines.size() < 24) {
                raw_lines.push_back(trimmed);
            }
        },
        exit_code);

    if (!launched) {
        out_summary = "启动 easycl check 失败。";
    } else if (exit_code == 0) {
        out_summary = "easycl check 通过（退出码 0）。";
    } else {
        out_summary = "easycl check 返回退出码 " + std::to_string(exit_code) + "。";
        bool has_err = false;
        for (const auto& d : out_diags) {
            if (d.kind == 0) {
                has_err = true;
                break;
            }
        }
        if (!has_err) {
            std::string joined;
            for (const auto& rl : raw_lines) {
                if (!joined.empty()) joined += "\n";
                joined += rl;
            }
            core::BuildDiagnostic fb;
            fb.kind = 0;
            fb.code = "EASYCL";
            fb.file = "easycl";
            fb.message = joined.empty() ? out_summary : joined;
            out_diags.push_back(std::move(fb));
        }
    }
}

bool commit_universal_ui_hook(IdeApp& app,
                              size_t form_idx,
                              const std::string& layout_json,
                              const std::string* style_css,
                              const char* desc,
                              std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读或调试锁定状态，拒绝写入全平台界面。";
        return false;
    }
    auto& forms = app.project_doc.raw.resource.forms;
    if (form_idx >= forms.size()) {
        out_err = "目标全平台页面索引越界。";
        return false;
    }
    auto& form = forms[form_idx];
    const bool is_active_uni = using_universal(app) &&
                               app.active_form_index >= 0 &&
                               static_cast<size_t>(app.active_form_index) == form_idx &&
                               app.universal.surface != 0;
    const auto* cur_layout = eobjparse::universal::layout(app.project_doc.raw.resource, form);
    const bool constants_dirty = std::any_of(app.doc_list.begin(), app.doc_list.end(),
        [](const DocTabInfo& t) { return t.key == "code:constants" && t.dirty; });
    if (is_active_uni && !constants_dirty && cur_layout &&
        cur_layout->decodedValue.text == app.universal.json) {
        if (universal::commit(app, layout_json, desc ? desc : "AI 更新界面", style_css)) {
            universal::refresh_source(app);
            return true;
        }
    }

    // 回退写入资源常量并同步节点与画布（覆盖非当前页、代码页激活态或外部改动后的刷新）
    auto* lc = eobjparse::universal::layout(app.project_doc.raw.resource, form);
    if (!lc) {
        out_err = "未找到全平台布局资源常量。";
        return false;
    }
    lc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    lc->decodedValue.text = layout_json;
    lc->complete = true;
    if (style_css != nullptr) {
        if (auto* sc = eobjparse::universal::style(app.project_doc.raw.resource, form)) {
            sc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            sc->decodedValue.text = *style_css;
            sc->complete = true;
        }
    }
    if (!core::sync_universal_form(app.project_doc.raw, form_idx, app.sdk_meta)) {
        out_err = "同步全平台组件树失败（请检查 layout_json 语法与组件名）。";
        return false;
    }
    app.project_doc.dirty = true;
    universal::refresh_constants(app);
    if (is_active_uni) {
        universal::sync(app);
        universal::refresh_source(app);
    }
    return true;
}

bool capture_designer_preview_hook(IdeApp& app,
                                   AiSubsystem& st,
                                   size_t form_idx,
                                   std::string& out_png_path,
                                   int& out_w,
                                   int& out_h,
                                   std::string& out_err) {
    if (!app.window) {
        out_err = "IDE 主窗口尚未初始化。";
        return false;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size()) {
        out_err = "窗口/页面索引越界。";
        return false;
    }
    if (using_universal(app) && app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) == form_idx) {
        universal::sync(app);
    }
    if (alg_widget root = alg_window_root(app.window)) {
        algui_layout_apply(root);
        const alg_rect rb = alg_widget_get_bounds(root);
        out_w = static_cast<int>(std::lround(rb.w));
        out_h = static_cast<int>(std::lround(rb.h));
    }
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "easylens_ai_preview";
    if (ec) {
        out_err = "无法定位临时目录。";
        return false;
    }
    fs::create_directories(dir, ec);
    const uint32_t seq = ++st.preview_seq;
    const fs::path png = dir / ("preview_" + std::to_string(form_idx) + "_" + std::to_string(seq) + ".png");
    out_png_path = core::fs_path_to_utf8(png);
    if (!alg_window_render_to_png(app.window, out_png_path.c_str(), 0, 0)) {
        out_err = "渲染设计器预览图失败。";
        return false;
    }
    return true;
}

void on_project_mutated_hook(IdeApp& app, IdeAiHost& host) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        return;
    }
    populate_program_tree(app);
    refresh_open_code_tabs_from_project(app);
    if (using_universal(app)) {
        universal::refresh_constants(app);
        universal::sync(app);
        universal::refresh_source(app);
        refresh_prop_target_combo(app, 0);
    } else if (!app.project_doc.raw.resource.forms.empty() &&
               app.fne_host.core_loaded() && !app.safe_view_only &&
               app.active_form_index >= 0 &&
               static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size()) {
        const auto& form = app.project_doc.raw.resource.forms[static_cast<size_t>(app.active_form_index)];
        if (!form.units.empty()) {
            app.form_w = std::max<int32_t>(120, form.units.front().width);
            app.form_h = std::max<int32_t>(100, form.units.front().height);
        }
        app.form_title = form.name;
        std::string ferr;
        app.fne_host.set_grid_options(app.show_grid, 8, 8);
        (void)app.fne_host.load_form_from_project(alg_native_handle{}, form, ferr);
        sync_native_form(app);
        refresh_designer_frame(app);
        refresh_prop_target_combo(app, 0);
        sync_win32_dsl_panel(app, true);
    }
    refresh_locate_toolbar(app);
    sync_all_doc_tabs_dirty_ui(app);
    sync_status_and_title(app);
    refresh_panel_header(host);
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) {
            alg_widget_invalidate(root);
        }
    }
}

std::vector<std::string> list_available_libraries_hook(const IdeApp& app) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    for (const auto& s : app.fne_host.scanned_libraries()) {
        const std::string stem = lib_stem_lower(s.file_name);
        if (!stem.empty() && seen.insert(stem).second) {
            out.push_back(stem);
        }
    }
    return out;
}

bool enable_library_hook(IdeApp& app, const std::string& stem, std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读或调试锁定状态，拒绝修改支持库配置。";
        return false;
    }
    std::vector<std::string> stems;
    std::unordered_set<std::string> seen;
    for (const auto& lib : app.project_doc.raw.program.libraries) {
        const std::string s = lib_stem_lower(lib.file);
        if (!s.empty() && seen.insert(s).second) stems.push_back(s);
    }
    const std::string want = lib_stem_lower(stem);
    if (!want.empty() && seen.insert(want).second) stems.push_back(want);
    return apply_support_library_selection(
        app, stems, /*persist_settings=*/false, /*sync_project=*/true,
        &out_err, /*persist_cache=*/true);
}

std::vector<core::AiLocalModuleInfo> list_local_modules_hook(const IdeApp& app) {
    std::vector<core::AiLocalModuleInfo> out;
    const auto dirs = core::collect_module_search_dirs(app.general_settings.module_dirs);
    const auto entries = core::scan_local_ec_modules(
        dirs, app.general_settings.saved_module_passwords, /*index_symbols=*/false);
    std::unordered_set<std::string> ref_leaves;
    std::unordered_set<std::string> ref_stems;
    for (const auto& mr : app.project_doc.raw.moduleRecords.modules) {
        if (!mr.name.empty()) ref_stems.insert(ascii_lower(core::normalize_module_stem_for_match(mr.name)));
        const std::string lf = ascii_lower(module_path_leaf(mr.path));
        if (!lf.empty()) {
            ref_leaves.insert(lf);
            ref_stems.insert(ascii_lower(core::normalize_module_stem_for_match(lf)));
        }
    }
    out.reserve(entries.size());
    for (const auto& e : entries) {
        core::AiLocalModuleInfo item;
        item.name = e.display_name;
        item.file_name = e.file_name;
        item.path = e.path;
        item.version = e.version;
        item.encrypted = e.encrypted;
        item.is_legacy = e.is_legacy;
        const std::string lf = ascii_lower(e.file_name);
        const std::string st_key = ascii_lower(core::normalize_module_stem_for_match(
            e.display_name.empty() ? e.file_name : e.display_name));
        item.referenced = (ref_leaves.count(lf) != 0u) || (!st_key.empty() && ref_stems.count(st_key) != 0u);
        out.push_back(std::move(item));
    }
    return out;
}

bool add_module_hook(IdeApp& app,
                     const std::string& name_or_path,
                     const std::string& password,
                     std::string& out_name,
                     std::string& out_path,
                     std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读或调试锁定状态，拒绝修改易模块引用。";
        return false;
    }
    std::string spec = trim_copy(name_or_path);
    if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
    if (spec.empty()) {
        out_err = "模块名或路径不能为空。";
        return false;
    }

    std::string ec_path;
    std::error_code ec;
    const fs::path direct = core::utf8_to_fs_path(spec);
    if (fs::is_regular_file(direct, ec) && !ec) {
        ec_path = core::fs_path_to_utf8(fs::weakly_canonical(direct, ec));
        if (ec || ec_path.empty()) ec_path = core::fs_path_to_utf8(direct);
    } else {
        const auto dirs = core::collect_module_search_dirs(app.general_settings.module_dirs);
        const auto entries = core::scan_local_ec_modules(
            dirs, app.general_settings.saved_module_passwords, /*index_symbols=*/false);
        const std::string want_low = ascii_lower(spec);
        const std::string want_leaf = ascii_lower(module_path_leaf(spec));
        const std::string want_stem = ascii_lower(core::normalize_module_stem_for_match(spec));
        const core::ModuleCatalogEntry* best = nullptr;
        int best_rank = -1;
        std::vector<uint32_t> best_ver;
        for (const auto& e : entries) {
            int rank = -1;
            const std::string p_low = ascii_lower(e.path);
            const std::string f_low = ascii_lower(e.file_name);
            const std::string n_low = ascii_lower(e.display_name);
            const std::string sn_low = ascii_lower(core::normalize_module_stem_for_match(e.display_name));
            const std::string sf_low = ascii_lower(core::normalize_module_stem_for_match(e.file_name));
            if (p_low == want_low || f_low == want_leaf || f_low == want_low) rank = 4;
            else if (!n_low.empty() && n_low == want_low) rank = 3;
            else if (!want_stem.empty() && (sn_low == want_stem || sf_low == want_stem)) rank = 2;
            else if (n_low.find(want_low) != std::string::npos || f_low.find(want_low) != std::string::npos) rank = 1;
            if (rank < 0) continue;
            const auto ver = core::extract_module_version_tuple(e.file_name.empty() ? e.path : e.file_name);
            if (!best || rank > best_rank || (rank == best_rank && ver > best_ver)) {
                best = &e;
                best_rank = rank;
                best_ver = ver;
            }
        }
        if (best) ec_path = best->path;
    }
    if (ec_path.empty()) {
        out_err = "未在本地模块目录找到匹配的 .ec 模块：" + name_or_path + "（可先调 manage_module(action=\"list_local\") 查看）。";
        return false;
    }
    std::string pw = password;
    if (pw.empty()) pw = core::lookup_module_password(app.project_doc, ec_path, name_or_path);
    if (pw.empty()) pw = core::lookup_saved_module_password(app.general_settings.saved_module_passwords, ec_path, name_or_path);
    if (!core::add_module_reference(app.project_doc.raw, ec_path, pw, out_err)) {
        return false;
    }
    if (!pw.empty()) core::remember_module_password(app.project_doc, ec_path, pw);
    app.project_doc.dirty = true;
    if (!app.project_doc.raw.moduleRecords.modules.empty()) {
        out_name = app.project_doc.raw.moduleRecords.modules.back().name;
        out_path = app.project_doc.raw.moduleRecords.modules.back().path;
    } else {
        out_name = name_or_path;
        out_path = ec_path;
    }
    populate_program_tree(app);
    refresh_all_code_editor_syntax_words(app);
    sync_status_and_title(app, ("AI 已引用易模块: " + out_name).c_str());
    if (!app.project_doc.raw.moduleRecords.modules.empty()) {
        core::EcModuleSummary mod_sum;
        std::string mod_err;
        if (core::inspect_ec_module_file(ec_path, pw, mod_sum, mod_err) && mod_sum.is_legacy_unencrypted()) {
            offer_legacy_ec_migration(app, {app.project_doc.raw.moduleRecords.modules.size() - 1u}, app.window);
        }
    }
    return true;
}

bool remove_module_hook(IdeApp& app,
                        const std::string& name_or_path,
                        std::string& out_name,
                        std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读或调试锁定状态，拒绝移除易模块引用。";
        return false;
    }
    std::string spec = name_or_path;
    if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
    const std::string want_low = ascii_lower(spec);
    const std::string want_leaf = ascii_lower(module_path_leaf(spec));
    const std::string want_stem = ascii_lower(core::normalize_module_stem_for_match(spec));
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    size_t found = std::string::npos;
    for (size_t i = 0; i < mods.size(); ++i) {
        const std::string p_low = ascii_lower(mods[i].path);
        const std::string n_low = ascii_lower(mods[i].name);
        const std::string l_low = ascii_lower(module_path_leaf(mods[i].path));
        if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf)) {
            found = i;
            break;
        }
    }
    if (found == std::string::npos && !want_stem.empty()) {
        for (size_t i = 0; i < mods.size(); ++i) {
            const std::string ns = ascii_lower(core::normalize_module_stem_for_match(mods[i].name));
            const std::string ps = ascii_lower(core::normalize_module_stem_for_match(module_path_leaf(mods[i].path)));
            if ((!ns.empty() && ns == want_stem) || (!ps.empty() && ps == want_stem)) {
                found = i;
                break;
            }
        }
    }
    if (found == std::string::npos) {
        out_err = "当前工程未引用匹配的易模块：" + name_or_path;
        return false;
    }
    out_name = !mods[found].name.empty() ? mods[found].name : mods[found].path;
    const std::string removed_path = mods[found].path;
    if (!core::remove_module_reference(app.project_doc.raw, found, out_err)) {
        return false;
    }
    core::remember_module_password(app.project_doc, removed_path, "");
    app.project_doc.dirty = true;
    populate_program_tree(app);
    refresh_all_code_editor_syntax_words(app);
    sync_status_and_title(app, ("AI 已移除易模块引用: " + out_name).c_str());
    return true;
}

bool reload_module_hook(IdeApp& app,
                        const std::string& name_or_path,
                        const std::string& password,
                        std::string& out_name,
                        bool& out_changed,
                        std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读或调试锁定状态，拒绝重载易模块引用。";
        return false;
    }
    std::string spec = name_or_path;
    if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
    const std::string want_low = ascii_lower(spec);
    const std::string want_leaf = ascii_lower(module_path_leaf(spec));
    const std::string want_stem = ascii_lower(core::normalize_module_stem_for_match(spec));
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    size_t found = std::string::npos;
    for (size_t i = 0; i < mods.size(); ++i) {
        const std::string p_low = ascii_lower(mods[i].path);
        const std::string n_low = ascii_lower(mods[i].name);
        const std::string l_low = ascii_lower(module_path_leaf(mods[i].path));
        const std::string ns = ascii_lower(core::normalize_module_stem_for_match(mods[i].name));
        const std::string ps = ascii_lower(core::normalize_module_stem_for_match(module_path_leaf(mods[i].path)));
        if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf) ||
            (!want_stem.empty() && (ns == want_stem || ps == want_stem))) {
            found = i;
            break;
        }
    }
    if (found == std::string::npos) {
        out_err = "当前工程未引用匹配的易模块：" + name_or_path;
        return false;
    }
    core::ModuleRefreshResult rres;
    if (!core::refresh_module_reference(
            app.project_doc, found, password, rres, out_err, app.general_settings.module_dirs)) {
        return false;
    }
    out_name = !rres.summary.name.empty() ? rres.summary.name : app.project_doc.raw.moduleRecords.modules[found].name;
    out_changed = rres.changed;
    populate_program_tree(app);
    refresh_all_code_editor_syntax_words(app);
    sync_status_and_title(app, ("AI 已重载易模块: " + out_name).c_str());
    return true;
}

bool apply_win32_properties_hook(
    IdeApp& app,
    size_t form_idx,
    const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& unit_props,
    std::string& out_err) {
    if (app.safe_view_only || is_debug_readonly(app)) {
        out_err = "当前工程处于只读状态";
        return false;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size() || !app.fne_host.core_loaded()) {
        out_err = "原生 Win32 设计器宿主未就绪";
        return false;
    }
    std::string ferr;
    app.fne_host.set_grid_options(app.show_grid, 8, 8);
    if (!app.fne_host.load_form_from_project(
            alg_native_handle{}, app.project_doc.raw.resource.forms[form_idx], ferr)) {
        out_err = ferr.empty() ? "载入目标 Win32 窗体失败" : ferr;
        return false;
    }
    size_t applied_cnt = 0;
    const auto& units = app.fne_host.live_units();
    for (const auto& [uname, kv_list] : unit_props) {
        size_t uidx = std::string::npos;
        for (size_t ui = 0; ui < units.size(); ++ui) {
            if (units[ui].name == uname) {
                uidx = ui;
                break;
            }
        }
        if (uidx == std::string::npos && !units.empty() &&
            uname == app.project_doc.raw.resource.forms[form_idx].name) {
            uidx = 0;
        }
        if (uidx == std::string::npos) continue;

        std::vector<FnePropertyItem> props;
        if (!app.fne_host.read_unit_properties(uidx, props)) continue;
        for (const auto& [k, val] : kv_list) {
            auto match_prop = [&](const std::string& want) -> const FnePropertyItem* {
                for (const auto& p : props) {
                    if (p.name == want) return &p;
                }
                return nullptr;
            };
            const FnePropertyItem* target = match_prop(k);
            if (!target && k == "内容") target = match_prop("标题");
            if (!target && k == "标题") target = match_prop("内容");
            if (!target) continue;
            std::string tip;
            bool rec = false;
            if (app.fne_host.set_unit_property(uidx, target->index, val, 0u, &tip, &rec)) {
                ++applied_cnt;
            }
        }
    }
    if (applied_cnt > 0) {
        std::vector<core::FormUnitSnapshot> snaps;
        if (app.fne_host.export_form_snapshot(snaps) && !snaps.empty()) {
            std::string serr;
            (void)core::sync_form_units_to_project(app.project_doc, form_idx, snaps, serr);
        }
    }
    return true;
}

bool read_win32_properties_hook(
    IdeApp& app,
    size_t form_idx,
    std::vector<std::vector<std::pair<std::string, std::string>>>& out_unit_props) {
    if (form_idx >= app.project_doc.raw.resource.forms.size() || !app.fne_host.core_loaded()) {
        return false;
    }
    const auto& form = app.project_doc.raw.resource.forms[form_idx];
    if (app.fne_host.live_units().size() != form.units.size() ||
        static_cast<size_t>(std::max(0, app.active_form_index)) != form_idx) {
        std::string ferr;
        app.fne_host.set_grid_options(app.show_grid, 8, 8);
        if (!app.fne_host.load_form_from_project(alg_native_handle{}, form, ferr)) return false;
    }
    const size_t n = std::min(form.units.size(), app.fne_host.live_units().size());
    out_unit_props.assign(form.units.size(), {});
    for (size_t ui = 0; ui < n; ++ui) {
        std::vector<FnePropertyItem> props;
        if (!app.fne_host.read_unit_properties(ui, props)) continue;
        for (const auto& p : props) {
            if (p.index < 8 || p.is_readonly || p.value_utf8.empty()) continue;
            using PK = edk::abi::PropertyKind;
            bool keep = false;
            switch (p.kind) {
                case PK::Text:
                case PK::EditPickText:
                    keep = true;
                    break;
                case PK::Bool:
                    keep = (p.name == "是否允许多行" || p.name == "选中" || p.name == "默认按钮" ||
                            p.name == "文件必须存在" || p.name == "文件覆盖提示" ||
                            p.name == "最大化按钮" || p.name == "最小化按钮");
                    break;
                case PK::PickInt:
                case PK::PickText:
                    keep = (p.name == "边框" || p.name == "位置" || p.name == "滚动条" ||
                            p.name == "对齐方式" || p.name == "输入方式" || p.name == "类型");
                    break;
                default:
                    break;
            }
            if (keep) out_unit_props[ui].emplace_back(p.name, p.value_utf8);
        }
    }
    return true;
}

} // namespace detail

} // namespace easycore_ide::ai
