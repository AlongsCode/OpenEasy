#include "ide_code_workspace_internal.hpp"
#include "ide_designer_provider.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_window_types.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// ---- 多文档标签页管理 / 跨页智能粘贴 / 导航定位栏 ------------------------------

namespace {

std::string sp_join(const std::vector<std::string>& lines) {
    size_t b = 0, e = lines.size();
    while (b < e && core::trim_ascii_sv(lines[b]).empty()) ++b;
    while (e > b && core::trim_ascii_sv(lines[e - 1]).empty()) --e;
    std::string out;
    for (size_t i = b; i < e; ++i) {
        if (i > b) out += '\n';
        out += lines[i];
    }
    return out;
}

void append_source_block(std::string& cur, std::string_view block_utf8) {
    if (!cur.empty() && cur.back() != '\n') cur += '\n';
    cur += '\n';
    cur.append(block_utf8.data(), block_utf8.size());
    cur += '\n';
}

bool append_block_to_editor_undoable(IdeApp& app, alg_widget target_ed, std::string_view block_utf8) {
    std::string cur = export_code_editor_source_utf8(target_ed);
    append_source_block(cur, block_utf8);
    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(target_ed, cur.c_str(), &err_ln)) {
        return false;
    }
    mark_code_editor_unsaved(app, target_ed);
    return true;
}

} // namespace

alg_widget open_or_focus_code_tab(IdeApp& app, const std::string& key, const std::string& title,
                                   CompIcon icon, const std::string& source_utf8, int32_t asm_index) {
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].key == key) {
            reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return app.doc_list[i].editor;
        }
    }
    algui::Tab tab(app.doc_tabs);
    alg_widget page = tab.add_page(title.c_str(), app.icon(icon), 0u);
    algui::Column(page).gap(0.0f);
    DocTabInfo info{};
    info.kind = DocTabInfo::Kind::Code;
    info.key = key;
    info.title = title;
    info.page = page;
    info.asm_index = asm_index;
    mount_doc_nav_bar(app, page, info);
    auto ce = algui::code_editor(algui::Ui(page), kZeroRect);
    algui::layout_item(ce.handle()).flex_grow(1.0f);
    configure_code_editor(app, ce.handle());
    int32_t err_line = 0;
    if (!algui_code_editor_load_source(ce.handle(), source_utf8.c_str(), &err_line)) {
        log_out(app, ALG_CONSOLE_WARN,
                "代码页解析提示 (" + title + "): 第 " + std::to_string(err_line) + " 行");
    }
    info.editor = ce.handle();
    app.doc_list.push_back(std::move(info));
    if (key == "code:globals") sync_global_word_list(app);
    update_condition_rows(app, ce.handle());
    apply_build_diagnostics_to_editor(app, app.doc_list.back());
    sync_docs_empty_view(app);
    select_doc_tab(app, static_cast<int32_t>(app.doc_list.size() - 1));
    persist_ide_workspace_state(app);
    if (is_assembly_code_tab(app, ce.handle())) {
        (void)revalidate_code_tab(app, app.doc_list.back());
        rebuild_error_list(app);
    }
    return ce.handle();
}

void open_or_focus_form_tab(IdeApp& app, size_t form_idx) {
    if (is_project_windowless(app)) {
        sync_status_and_title(app, app.empty_workspace ? "当前未打开工程，请先新建或打开 .e 工程"
            : win32_design_inactive(app) ? "请切换到 Windows 目标后查看窗口设计"
                                        : "当前工程不包含窗口");
        return;
    }
    const std::string key = "form:" + std::to_string(form_idx);
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].key == key) {
            if (form_idx == 0 && app.has_loaded_project && !app.project_doc.raw.resource.forms.empty()) {
                const auto& f0 = app.project_doc.raw.resource.forms.front();
                const std::string fn0 = f0.name.empty() ? (using_mobile_native(app) ? "主页面" : "_启动窗口") : f0.name;
                app.doc_list[i].title = fn0 + (using_mobile_native(app) ? ":设计" : ":1");
                app.doc_list[i].form_index = 0;
                app.doc_list[i].form_id = f0.id ? f0.id : 0x52010001u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(i), app.doc_list[i].title.c_str());
            }
            reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return;
        }
    }
    const auto& forms = app.project_doc.raw.resource.forms;
    if (!app.has_loaded_project || form_idx >= forms.size()) return;
    const auto& name = forms[form_idx].name;
    const std::string title = (name.empty() ? (using_mobile_native(app) ? "页面" : "窗口") + std::to_string(form_idx) : name)
                              + (using_mobile_native(app) ? ":设计" : ":1");
    const auto id = forms[form_idx].id;
    const uint32_t fid = id ? id : (0x52010001u + static_cast<uint32_t>(form_idx));

    algui::Tab tab(app.doc_tabs);
    alg_widget page = tab.add_page(title.c_str(), app.icon(CompIcon::FormFile), 0u);
    algui::Column(page).gap(0.0f);
    DocTabInfo info{};
    info.kind = DocTabInfo::Kind::Form;
    info.key = key;
    info.title = title;
    info.page = page;
    info.form_index = static_cast<int32_t>(form_idx);
    info.form_id = fid;
    auto form_row = algui::row(algui::Ui(page)).gap(0.0f);
    algui::layout_item(form_row.handle()).flex_grow(1.0f);
    auto form_left = algui::column(algui::Ui(form_row.handle())).gap(0.0f);
    algui::layout_item(form_left.handle()).flex_grow(1.0f);
    mount_doc_nav_bar(app, form_left.handle(), info);
    alg_widget canvas = alg_widget_create_ex(form_left.handle(), "easycore.designer", &kZeroRect);
    alg_widget_set_clip_children(canvas, 1);
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas))) st->app = &app;
    algui::layout_item(canvas).flex_grow(1.0f);
    mount_win32_dsl_panel(app, page, form_row.handle());
    info.canvas = canvas;
    app.doc_list.push_back(std::move(info));
    sync_docs_empty_view(app);
    select_doc_tab(app, static_cast<int32_t>(app.doc_list.size() - 1));
    persist_ide_workspace_state(app);
}

int32_t sync_code_main_tab_from_project(IdeApp& app) {
    int32_t idx = -1;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].editor == app.code_editor || app.doc_list[i].key == "code:main") {
            idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (idx < 0 || !app.has_loaded_project) return idx;
    auto& tab = app.doc_list[static_cast<size_t>(idx)];
    const auto& raw = app.project_doc.raw;
    tab.key = "code:main";
    if (raw.program.assemblies.empty()) {
        tab.title.clear();
        tab.asm_index = -1;
        tab.dirty = false;
        tab.unsaved = false;
        if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, idx, "");
        if (tab.editor) {
            int32_t err_ln = 0;
            algui_code_editor_load_source(tab.editor, "", &err_ln);
        }
        set_doc_tab_hidden(app, idx, true);
    } else {
        const auto& a0 = raw.program.assemblies.front();
        tab.title = a0.name.empty() ? "程序集1" : a0.name;
        tab.asm_index = 0;
        tab.dirty = false;
        if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, idx, tab.title.c_str());
        if (tab.editor) {
            int32_t err_ln = 0;
            const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
            algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
            update_condition_rows(app, tab.editor);
            apply_build_diagnostics_to_editor(app, tab);
        }
    }
    return idx;
}

bool try_smart_paste_in_editor(IdeApp& app, alg_widget ce) {
    if (!ce || is_debug_readonly(app) || app.safe_view_only || !app.window) return false;
    const int32_t need = alg_clipboard_get_text(app.window, nullptr, 0);
    if (need <= 0) return false;
    std::string clip(static_cast<size_t>(need) + 1u, '\0');
    const int32_t got = alg_clipboard_get_text(app.window, clip.data(), static_cast<int32_t>(clip.size()));
    if (got <= 0) return false;
    clip.resize(static_cast<size_t>(got));

    // 快速判断：若剪贴板中不含任何跨页顶层声明关键字，直接交回编辑器本地粘贴
    const bool has_table_kw =
        clip.find(".全局变量") != std::string::npos ||
        clip.find(".数据类型") != std::string::npos ||
        clip.find(".DLL命令") != std::string::npos ||
        clip.find(".常量") != std::string::npos;
    if (!has_table_kw) return false;

    int32_t cur_tab_idx = -1;
    std::string cur_key;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code && app.doc_list[i].editor == ce) {
            cur_tab_idx = static_cast<int32_t>(i);
            cur_key = app.doc_list[i].key;
            break;
        }
    }
    if (cur_tab_idx < 0) return false;

    const auto norm = core::normalize_easy_clipboard_lines(clip, /*strip_doc_headers=*/true);
    enum class Sec { None, Global, DataType, Dll, Constant, Assembly };
    Sec sec = Sec::None;
    std::vector<std::string> g_lines, dt_lines, dll_lines, c_lines, asm_lines;
    int n_g = 0, n_dt = 0, n_dll = 0, n_c = 0;

    for (const auto& ln : norm) {
        const auto t = core::trim_ascii_sv(ln);
        if (core::starts_with_decl_prefix(t, ".全局变量")) {
            sec = Sec::Global; ++n_g; g_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".数据类型")) {
            if (!dt_lines.empty() && !core::trim_ascii_sv(dt_lines.back()).empty()) dt_lines.emplace_back();
            sec = Sec::DataType; ++n_dt; dt_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".成员")) {
            sec = Sec::DataType; dt_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".DLL命令")) {
            if (!dll_lines.empty() && !core::trim_ascii_sv(dll_lines.back()).empty()) dll_lines.emplace_back();
            sec = Sec::Dll; ++n_dll; dll_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".DLL库") ||
                   core::starts_with_decl_prefix(t, ".DLL入口") ||
                   core::starts_with_decl_prefix(t, ".DLL参数")) {
            sec = Sec::Dll; dll_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".常量")) {
            sec = Sec::Constant; ++n_c; c_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".程序集") ||
                   core::starts_with_decl_prefix(t, ".程序集变量") ||
                   core::starts_with_decl_prefix(t, ".子程序") ||
                   core::starts_with_decl_prefix(t, ".参数") ||
                   core::starts_with_decl_prefix(t, ".局部变量")) {
            sec = Sec::Assembly; asm_lines.push_back(ln);
        } else if (core::starts_with_decl_prefix(t, ".属性")) {
            switch (sec) {
                case Sec::Global:   g_lines.push_back(ln); break;
                case Sec::DataType: dt_lines.push_back(ln); break;
                case Sec::Dll:      dll_lines.push_back(ln); break;
                case Sec::Constant: c_lines.push_back(ln); break;
                default:            asm_lines.push_back(ln); break;
            }
        } else if (t.empty()) {
            if (sec == Sec::DataType) dt_lines.push_back(ln);
            else if (sec == Sec::Dll) dll_lines.push_back(ln);
            else if (sec == Sec::Assembly) asm_lines.push_back(ln);
        } else {
            sec = Sec::Assembly;
            asm_lines.push_back(ln);
        }
    }

    const std::string g_src = sp_join(g_lines);
    const std::string dt_src = sp_join(dt_lines);
    const std::string dll_src = sp_join(dll_lines);
    const std::string c_src = sp_join(c_lines);
    const std::string asm_src = sp_join(asm_lines);

    const bool foreign_g   = !g_src.empty()   && cur_key != "code:globals";
    const bool foreign_dt  = !dt_src.empty()  && cur_key != "code:datatypes";
    const bool foreign_dll = !dll_src.empty() && cur_key != "code:dll";
    const bool foreign_c   = !c_src.empty()   && cur_key != "code:constants";
    if (!foreign_g && !foreign_dt && !foreign_dll && !foreign_c) {
        return false; // 全属于当前页签，交由编辑器原生粘贴（已内置原版 DLL 规范化与光标处插入）
    }

    auto merge_into_table = [&](const char* target_key, const std::string& block_utf8) -> bool {
        if (block_utf8.empty()) return false;
        int32_t open_idx = -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].kind == DocTabInfo::Kind::Code &&
                app.doc_list[i].key == target_key && app.doc_list[i].editor) {
                open_idx = static_cast<int32_t>(i);
                break;
            }
        }
        if (open_idx >= 0) {
            alg_widget target_ed = app.doc_list[static_cast<size_t>(open_idx)].editor;
            if (!append_block_to_editor_undoable(app, target_ed, block_utf8)) {
                return false;
            }
            if (app.has_loaded_project) {
                (void)sync_code_tab_to_doc(app, static_cast<size_t>(open_idx), CodeSync::Save);
            }
            return true;
        }
        if (app.has_loaded_project) {
            std::string cur;
            if (std::strcmp(target_key, "code:globals") == 0) {
                cur = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:datatypes") == 0) {
                cur = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:dll") == 0) {
                cur = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
            } else if (std::strcmp(target_key, "code:constants") == 0) {
                cur = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
            }
            append_source_block(cur, block_utf8);
            core::CodeCommitResult cr;
            bool ok = false;
            if (std::strcmp(target_key, "code:globals") == 0) {
                ok = core::commit_globals_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:datatypes") == 0) {
                ok = core::commit_datatypes_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:dll") == 0) {
                ok = core::commit_dll_commands_source(app.project_doc.raw, cur, app.sdk_meta, cr);
            } else if (std::strcmp(target_key, "code:constants") == 0) {
                ok = core::commit_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant, cur, cr, &app.sdk_meta);
            }
            if (ok && cr.ok) {
                app.project_doc.dirty = true;
                return true;
            }
            return false;
        }
        // 演示模式（无工程文件）：后台创建对应声明页并保持当前页签不变
        const int32_t prev_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : cur_tab_idx;
        open_doc_by_key(app, target_key);
        bool ok = false;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == target_key && app.doc_list[i].editor) {
                ok = append_block_to_editor_undoable(app, app.doc_list[i].editor, block_utf8);
                break;
            }
        }
        if (prev_tab >= 0) select_doc_tab(app, prev_tab);
        return ok;
    };

    std::vector<std::string> summary;
    if (foreign_g && merge_into_table("code:globals", g_src)) {
        summary.push_back(std::to_string(std::max(1, n_g)) + " 个全局变量");
    }
    if (foreign_dt && merge_into_table("code:datatypes", dt_src)) {
        summary.push_back(std::to_string(std::max(1, n_dt)) + " 个自定义数据类型");
    }
    if (foreign_dll && merge_into_table("code:dll", dll_src)) {
        summary.push_back(std::to_string(std::max(1, n_dll)) + " 条动态库命令");
    }
    if (foreign_c && merge_into_table("code:constants", c_src)) {
        summary.push_back(std::to_string(std::max(1, n_c)) + " 个常量");
    }

    // 处理同时属于当前页签的剩余代码片段
    const std::string* same_src = nullptr;
    if (cur_key == "code:globals") same_src = &g_src;
    else if (cur_key == "code:datatypes") same_src = &dt_src;
    else if (cur_key == "code:dll") same_src = &dll_src;
    else if (cur_key == "code:constants") same_src = &c_src;
    else same_src = &asm_src;

    if (same_src && !same_src->empty()) {
        std::string local_blk = *same_src;
        // 合并到已有程序集页时，剔除冗余的 .程序集 头行，保留其中的程序集变量与子程序
        if (same_src == &asm_src) {
            std::string cur_ed = export_code_editor_source_utf8(ce);
            if (cur_ed.find(".程序集 ") != std::string::npos || cur_ed.find(".程序集\t") != std::string::npos) {
                std::vector<std::string> filtered;
                for (auto& ln : core::split_lines_crlf(local_blk, /*strip_bom=*/false)) {
                    if (!core::starts_with_decl_prefix(core::trim_ascii_sv(ln), ".程序集")) {
                        filtered.push_back(std::move(ln));
                    }
                }
                local_blk = sp_join(filtered);
            }
        }
        if (!local_blk.empty()) {
            (void)append_block_to_editor_undoable(app, ce, local_blk);
        }
    }

    if (summary.empty()) return false;
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    sync_global_word_list(app);
    std::string msg = "已自动粘贴导入至对应声明表：";
    for (size_t i = 0; i < summary.size(); ++i) {
        if (i > 0) msg += "、";
        msg += summary[i];
    }
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}

void open_doc_by_key(IdeApp& app, const std::string& key, int32_t asm_index) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开工程，请先新建或打开 .e 工程");
        return;
    }
    if (key == "form:0") {
        open_or_focus_form_tab(app, 0);
        return;
    }
    if (key == "code:main") {
        if (app.has_loaded_project && app.project_doc.raw.program.assemblies.empty()) {
            sync_status_and_title(app, "当前工程尚未创建程序集（双击窗口/组件或通过「插入」菜单添加）");
            return;
        }
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == key) {
                if (app.has_loaded_project && app.doc_list[i].asm_index < 0) {
                    (void)sync_code_main_tab_from_project(app);
                }
                reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                return;
            }
        }
        reveal_and_select_doc_tab(app, 1);
        return;
    }
    if (key.starts_with("form:")) {
        const size_t fi = static_cast<size_t>(std::max(0, std::atoi(key.c_str() + 5)));
        open_or_focus_form_tab(app, fi);
        return;
    }
    if (key == "code:globals") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseGlobalsCode);
        open_or_focus_code_tab(app, key, "全局变量表", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:datatypes") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseDataTypesCode);
        open_or_focus_code_tab(app, key, "自定义数据类型", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:dll") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta) : std::string(kShowcaseDllCode);
        open_or_focus_code_tab(app, key, "动态库命令表", CompIcon::CodeFile, src);
        return;
    }
    if (key == "code:constants") {
        const std::string src = app.has_loaded_project
            ? ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant)
            : std::string(kShowcaseConstantsCode);
        open_or_focus_code_tab(app, key, "常量表", CompIcon::ConstTable, src);
        return;
    }
    if (key == "code:resources") {
        std::string src = app.has_loaded_project
            ? ec::core::format_resources_source(app.project_doc.raw)
            : std::string(kShowcaseResourcesCode);
        open_or_focus_code_tab(app, key, "图片与声音资源", CompIcon::PictureBox, src);
        refresh_resource_duplicate_marks(app);
        return;
    }
    if (key.starts_with("code:asm:")) {
        int idx = asm_index >= 0 ? asm_index : std::atoi(key.c_str() + 9);
        const auto& asms = app.project_doc.raw.program.assemblies;
        if (app.has_loaded_project && idx >= 0 && static_cast<size_t>(idx) < asms.size()) {
            const auto& a = asms[static_cast<size_t>(idx)];
            const std::string title = a.name.empty() ? ("程序集" + std::to_string(idx + 1)) : a.name;
            open_or_focus_code_tab(app, key, title, CompIcon::CodeFile,
                                   ec::core::format_assembly_source(app.project_doc.raw, static_cast<size_t>(idx), &app.sdk_meta), idx);
        }
    }
}

alg_item_model make_string_vec_model(std::vector<std::string>* vec) {
    alg_item_model m{};
    m.struct_size = sizeof(m);
    m.user = vec;
    m.row_count = [](void* u) -> int32_t {
        auto* v = static_cast<std::vector<std::string>*>(u);
        return v ? static_cast<int32_t>(v->size()) : 0;
    };
    m.cell_text = [](void* u, int32_t id, int32_t /*col*/, char* buf, int32_t cap) -> int32_t {
        auto* v = static_cast<std::vector<std::string>*>(u);
        if (!v || id < 0 || static_cast<size_t>(id) >= v->size()) return 0;
        const std::string& s = (*v)[static_cast<size_t>(id)];
        const int32_t n = static_cast<int32_t>(s.size());
        if (buf && cap > 0) {
            const int32_t cp = std::min(n, cap - 1);
            if (cp > 0) std::memcpy(buf, s.data(), static_cast<size_t>(cp));
            buf[cp] = '\0';
        }
        return n;
    };
    return m;
}

void refresh_locate_toolbar(IdeApp& app) {
    bind_active_locate_bar(app);
    if (!app.locate_obj_cb || !app.locate_sub_cb) return;
    app.locate_syncing = true;

    if (app.empty_workspace) {
        app.locate_obj_labels = {"(未打开工程)"};
        app.locate_obj_keys = {""};
        app.locate_obj_asm_idx = {-1};
        const alg_item_model obj_model = make_string_vec_model(&app.locate_obj_labels);
        algui_combo_box_set_model(app.locate_obj_cb, &obj_model);
        algui_combo_box_set_selected(app.locate_obj_cb, 0);

        app.locate_sub_is_events = false;
        app.locate_sub_events.clear();
        app.locate_sub_labels = {"(无活动文档)"};
        app.locate_sub_rows = {-1};
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
        algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
        algui_combo_box_set_selected(app.locate_sub_cb, 0);
        app.locate_syncing = false;
        return;
    }

    // 1) 对象 / 模块列表
    app.locate_obj_labels.clear();
    app.locate_obj_keys.clear();
    app.locate_obj_asm_idx.clear();
    auto push_obj = [&](std::string label, std::string key, int32_t asm_i = -1) {
        app.locate_obj_labels.push_back(std::move(label));
        app.locate_obj_keys.push_back(std::move(key));
        app.locate_obj_asm_idx.push_back(asm_i);
    };
    if (app.has_loaded_project && !is_project_windowless(app)) {
        for (size_t fi = 0; fi < app.project_doc.raw.resource.forms.size(); ++fi) {
            const auto& fm = app.project_doc.raw.resource.forms[fi];
            const std::string fn = fm.name.empty() ? ("窗口" + std::to_string(fi + 1)) : fm.name;
            push_obj(fn + " (设计窗)", "form:" + std::to_string(fi));
        }
    } else if (!app.has_loaded_project) {
        push_obj(app.form_title + " (设计窗)", "form:0");
    }
    if (app.has_loaded_project) {
        const auto& asms = app.project_doc.raw.program.assemblies;
        for (size_t i = 0; i < asms.size(); ++i) {
            const auto& a = asms[i];
            const std::string nm = a.name.empty() ? ("程序集" + std::to_string(i + 1)) : a.name;
            push_obj(nm, i == 0 ? "code:main" : ("code:asm:" + std::to_string(i)), static_cast<int32_t>(i));
        }
    } else {
        push_obj("窗口程序集_启动窗口", "code:main", 0);
    }
    push_obj("全局变量表", "code:globals");
    push_obj("自定义数据类型", "code:datatypes");
    push_obj("动态库命令表", "code:dll");
    push_obj("常量表", "code:constants");
    push_obj("图片与声音资源", "code:resources");

    const alg_item_model obj_model = make_string_vec_model(&app.locate_obj_labels);
    algui_combo_box_set_model(app.locate_obj_cb, &obj_model);
    const int32_t tab_idx = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0;
    int32_t sel_obj = 0;
    if (tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size()) {
        const std::string& cur_key = app.doc_list[static_cast<size_t>(tab_idx)].key;
        for (size_t i = 0; i < app.locate_obj_keys.size(); ++i) {
            if (app.locate_obj_keys[i] == cur_key) { sel_obj = static_cast<int32_t>(i); break; }
        }
    }
    algui_combo_box_set_selected(app.locate_obj_cb, sel_obj);

    // 2) 子程序 / 声明快速定位列表（设计窗模式：实时联动当前选中组件的全部事件与已存在高亮）
    app.locate_sub_labels.clear();
    app.locate_sub_rows.clear();
    app.locate_sub_events.clear();
    if (count_visible_doc_tabs(app) == 0) {
        app.locate_sub_is_events = false;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        app.locate_sub_labels.push_back("(无已打开文档)");
        app.locate_sub_rows.push_back(-1);
        const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
        algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
        algui_combo_box_set_selected(app.locate_sub_cb, 0);
        app.locate_syncing = false;
        return;
    }
    const bool is_code_tab = tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size() &&
                             app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Code;
    alg_widget ce = is_code_tab ? app.doc_list[static_cast<size_t>(tab_idx)].editor : 0;
    int32_t default_sub_sel = 0;
    if (ce) {
        app.locate_sub_is_events = false;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        const std::string src = export_code_editor_source_utf8(ce);
        const int32_t total_rows = algui_code_editor_row_count(ce);
        int32_t cursor_row = 0;
        auto find_row = [&](const std::string& name) -> int32_t {
            for (int32_t r = cursor_row; r < total_rows; ++r) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && name == c0) { cursor_row = r + 1; return r; }
            }
            for (int32_t r = 0; r < total_rows; ++r) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && name == c0) return r;
            }
            return -1;
        };
        static const struct { const char* pfx; const char* tag; } kDecls[] = {
            {".子程序 ",   "子程序"},
            {".DLL命令 ",  "动态库"},
            {".数据类型 ", "类型"},
            {".程序集 ",   "程序集"},
            {".类 ",       "类"},
        };
        bool picked_sub = false;
        for (const auto& raw_ln : core::split_lines_crlf(src, /*strip_bom=*/false)) {
            const std::string_view ln = core::trim_ascii_sv(raw_ln);
            for (const auto& d : kDecls) {
                const std::string_view p(d.pfx);
                if (ln.size() > p.size() && ln.substr(0, p.size()) == p) {
                    const std::string_view rest = ln.substr(p.size());
                    const size_t comma = rest.find(',');
                    const std::string_view nm = core::trim_ascii_sv(
                        (comma == std::string_view::npos) ? rest : rest.substr(0, comma));
                    if (!nm.empty()) {
                        std::string name(nm);
                        const int32_t r = find_row(name);
                        if (r >= 0) {
                            if (!picked_sub && std::strcmp(d.tag, "子程序") == 0) {
                                default_sub_sel = static_cast<int32_t>(app.locate_sub_labels.size());
                                picked_sub = true;
                            }
                            app.locate_sub_labels.push_back(name + " (" + d.tag + ")");
                            app.locate_sub_rows.push_back(r);
                        }
                    }
                    break;
                }
            }
        }
        if (app.locate_sub_labels.empty()) {
            app.locate_sub_labels.push_back("(当前页顶部)");
            app.locate_sub_rows.push_back(0);
        } else {
            int32_t active_r = -1, active_c = 0;
            algui_code_editor_active_cell(ce, &active_r, &active_c);
            if (active_r >= 0) {
                int32_t best_sel = -1;
                for (size_t i = 0; i < app.locate_sub_rows.size(); ++i) {
                    if (app.locate_sub_rows[i] <= active_r) best_sel = static_cast<int32_t>(i);
                }
                if (best_sel >= 0) default_sub_sel = best_sel;
            }
        }
    } else {
        app.locate_sub_is_events = true;
        alg_widget_set_style_number(app.locate_sub_cb, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
        std::string unit_name = app.form_title.empty() ? std::string("_启动窗口") : app.form_title;
        uint32_t unit_type = core::window_root_type(&app.sdk_meta);
        const auto& units = designer_units(app);
        if (app.prop_grid_multi_mode) {
            app.locate_sub_labels.push_back("多选状态（请单选组件编辑事件）");
            app.locate_sub_rows.push_back(-1);
        } else {
            if (!units.empty() && (using_universal(app) || app.fne_host.core_loaded())) {
                const size_t uidx = (app.selected_live_unit < units.size()) ? app.selected_live_unit : 0u;
                app.locate_sub_unit_idx = uidx;
                unit_name = units[uidx].name;
                unit_type = units[uidx].data_type;
            } else {
                app.locate_sub_unit_idx = 0;
            }
            app.locate_sub_events = (using_universal(app) || (!units.empty() && app.fne_host.core_loaded()))
                ? active_designer(app).unit_events(app, app.locate_sub_unit_idx)
                : core::collect_unit_events(app.sdk_meta, unit_type, unit_name, active_form_assembly_source_utf8(app));
            size_t handled_count = 0;
            for (const auto& ev : app.locate_sub_events) {
                if (!ev.is_separator && ev.handled) ++handled_count;
            }
            if (handled_count > 0) {
                app.locate_sub_labels.push_back(
                    unit_name + " · 事件 (已存在 " + std::to_string(handled_count) + ")");
            } else {
                app.locate_sub_labels.push_back(unit_name + " · 选择加入事件...");
            }
            app.locate_sub_rows.push_back(-1);
            for (const auto& ev : app.locate_sub_events) {
                if (ev.is_separator) {
                    app.locate_sub_labels.push_back(ev.name);
                } else {
                    const auto hname = core::event_handler_name(unit_name, ev.name);
                    app.locate_sub_labels.push_back((ev.handled ? "√ " : "   ") + hname);
                }
                app.locate_sub_rows.push_back(-1);
            }
        }
        default_sub_sel = 0;
    }
    const alg_item_model sub_model = make_string_vec_model(&app.locate_sub_labels);
    algui_combo_box_set_model(app.locate_sub_cb, &sub_model);
    algui_combo_box_set_selected(app.locate_sub_cb, default_sub_sel);
    app.locate_syncing = false;
}

} // namespace easycore_ide
