#include "dialogs_debug_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_pinyin.hpp"

#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

// 模块及支持库内容查找、易模块元数据辅助、模块公开符号树与文件详情对话框（DLG 633 / 603 / 602）

/// DLG 633：模块和支持库内容查找（Ctrl+Shift+F，真实检索全部已载入支持库命令/类型/常量与工程子程序，支持 UTF-8 拼音首字母）
std::unique_ptr<DialogSession> open_lib_module_search_dialog(IdeApp& app, bool show,
                                                                    bool* out_zero_diag) {
    struct SymItem {
        std::string src;
        std::string kind;
        std::string name;
        std::string english;
        std::string pinyin;
        std::string proto;
        std::string insert_text;
        bool        is_callable = false;
    };
    struct State {
        IdeApp*              app = nullptr;
        std::vector<SymItem> catalog;
        std::vector<int32_t> hits;
        alg_widget           query = 0;
        alg_widget           pinyin = 0;
        alg_widget           list = 0;
        alg_widget           detail = 0;
    };
    auto* st = new State{&app};

    // 构建活动支持库槽位元数据表
    const auto active_libs = app.fne_host.active_libraries();
    std::unordered_map<uint16_t, const FneLibrarySummary*> slot_map;
    for (const auto& kv : active_libs) slot_map[kv.first] = &kv.second;
    auto lib_disp_of = [&](uint16_t slot) -> std::string {
        auto it = slot_map.find(slot);
        if (it != slot_map.end() && it->second) {
            return !it->second->name.empty() ? it->second->name : it->second->file_name;
        }
        return slot == 0u ? "系统核心支持库" : ("支持库槽" + std::to_string(slot));
    };
    auto cat_disp_of = [&](uint16_t slot, int16_t cat) -> std::string {
        auto it = slot_map.find(slot);
        if (it != slot_map.end() && it->second && cat > 0 &&
            static_cast<size_t>(cat) <= it->second->categories.size()) {
            return it->second->categories[static_cast<size_t>(cat - 1)];
        }
        return {};
    };

    if (!app.sdk_meta.commands().empty()) {
        st->catalog.reserve(app.sdk_meta.commands().size() + app.sdk_meta.types().size() +
                            app.sdk_meta.constants().size());
        for (const auto& cmd : app.sdk_meta.commands()) {
            if (cmd.hidden || cmd.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(cmd.library_slot);
            si.kind = "命令";
            si.name = cmd.name;
            si.english = cmd.english;
            si.pinyin = core::pinyin_initials_utf8(cmd.name) + " " + core::pinyin_full_utf8(cmd.name);
            si.proto = format_lib_cmd_tree_detail(cmd, app.sdk_meta, si.src, cat_disp_of(cmd.library_slot, cmd.category));
            si.insert_text = cmd.name + " ()";
            si.is_callable = true;
            st->catalog.push_back(std::move(si));
        }
        for (const auto& t : app.sdk_meta.types()) {
            if (t.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(t.library_slot);
            si.kind = t.is_window_unit ? "窗口组件" : (t.is_enum ? "枚举类型" : "数据类型");
            si.name = t.name;
            si.english = t.english;
            si.pinyin = core::pinyin_initials_utf8(t.name) + " " + core::pinyin_full_utf8(t.name);
            si.proto = "[" + si.src + " -> " + si.kind + "] " + t.name;
            if (!t.english.empty()) si.proto += " (" + t.english + ")";
            si.proto += "  |  属性 " + std::to_string(t.properties.size()) +
                        " · 方法 " + std::to_string(t.method_cmd_ids.size());
            if (!t.explain.empty()) si.proto += "  |  " + t.explain;
            si.insert_text = t.name;
            st->catalog.push_back(std::move(si));
        }
        for (const auto& c : app.sdk_meta.constants()) {
            if (c.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(c.library_slot);
            si.kind = "常量";
            si.name = "#" + c.name;
            si.english = c.english;
            si.pinyin = core::pinyin_initials_utf8(c.name) + " " + core::pinyin_full_utf8(c.name);
            si.proto = "[" + si.src + " -> 常量] #" + c.name;
            if (!c.english.empty()) si.proto += " (" + c.english + ")";
            if (!c.explain.empty()) si.proto += "  |  " + c.explain;
            si.insert_text = "#" + c.name;
            st->catalog.push_back(std::move(si));
        }
    }

    // 追加当前工程中的子程序与常量
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        for (const auto& a : prog.assemblies) {
            const std::string asm_nm = a.name.empty() ? "程序集" : a.name;
            for (uint32_t mid : a.members) {
                const auto* h = prog.FindHandler(mid);
                if (!h || h->name.empty()) continue;
                SymItem si;
                si.src = asm_nm;
                si.kind = "工程子程序";
                si.name = h->name;
                si.pinyin = core::pinyin_initials_utf8(h->name) + " " + core::pinyin_full_utf8(h->name);
                si.proto = "[" + asm_nm + "] .子程序 " + h->name;
                if (!h->remark.empty()) si.proto += "  |  " + h->remark;
                si.insert_text = h->name + " ()";
                si.is_callable = true;
                st->catalog.push_back(std::move(si));
            }
        }
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (c.name.empty()) continue;
            SymItem si;
            si.src = "工程常量表";
            si.kind = "工程常量";
            si.name = "#" + c.name;
            si.pinyin = core::pinyin_initials_utf8(c.name) + " " + core::pinyin_full_utf8(c.name);
            si.proto = "[工程常量] #" + c.name + (c.remark.empty() ? "" : ("  |  " + c.remark));
            si.insert_text = "#" + c.name;
            st->catalog.push_back(std::move(si));
        }
    }

    auto run_search = [](State* s) {
        if (!s || !s->list) return;
        const std::string q = s->query ? alg_widget_get_text(s->query) : "";
        const bool use_py = !s->pinyin || algui_check_box_is_checked(s->pinyin) != 0;
        s->hits.clear();
        algui::ListView lv(s->list);
        lv.clear_rows();
        const size_t cap = q.empty() ? 240u : 500u;
        for (int32_t i = 0; i < static_cast<int32_t>(s->catalog.size()); ++i) {
            const auto& sym = s->catalog[static_cast<size_t>(i)];
            if (!q.empty()) {
                const bool m_txt = CheckedListModel::contains_icase(sym.name, q) ||
                                   CheckedListModel::contains_icase(sym.english, q) ||
                                   CheckedListModel::contains_icase(sym.src, q) ||
                                   CheckedListModel::contains_icase(sym.proto, q);
                const bool m_py = use_py &&
                                  (static_cast<bool>(core::match_symbol_utf8(sym.name, sym.english, q)) ||
                                   CheckedListModel::contains_icase(sym.pinyin, q));
                if (!m_txt && !m_py) continue;
            }
            s->hits.push_back(i);
            const char* c[4] = {sym.src.c_str(), sym.kind.c_str(), sym.name.c_str(), sym.proto.c_str()};
            lv.add_row(c, 4);
            if (s->hits.size() >= cap) break;
        }
        if (!s->hits.empty()) {
            algui_list_view_set_selected(s->list, 0);
            if (s->detail) alg_widget_set_text(s->detail, s->catalog[static_cast<size_t>(s->hits[0])].proto.c_str());
        } else if (s->detail) {
            const std::string msg = "未找到匹配 “" + q + "” 的支持库命令、类型或常量（索引总量 " +
                                    std::to_string(s->catalog.size()) + " 项）。";
            alg_widget_set_text(s->detail, msg.c_str());
        }
    };
    return open_json_dialog(
        app.engine, app.window, "lib_module_search", "在模块及支持库中查找", 740, 476, true,
        [st, run_search](DialogSession& sess) {
            st->query = sess.find("lms_query");
            st->pinyin = sess.find("lms_pinyin");
            st->list = sess.find("lms_list");
            st->detail = sess.find("lms_detail");
            if (st->list) {
                alg_list_column cols[4]{
                    {"来源", 132.0f, 84.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"类别", 72.0f, 54.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"名称", 132.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"原型说明", 0.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (s && s->detail && row >= 0 && row < static_cast<int32_t>(s->hits.size())) {
                            alg_widget_set_text(
                                s->detail, s->catalog[static_cast<size_t>(s->hits[static_cast<size_t>(row)])].proto.c_str());
                        }
                    },
                    st);
                run_search(st);
            }
            if (st->query) {
                algui::EditBox(st->query).on_change(
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const std::string q = s->query ? alg_widget_get_text(s->query) : "";
                        const bool use_py = !s->pinyin || algui_check_box_is_checked(s->pinyin) != 0;
                        s->hits.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        const size_t cap = q.empty() ? 240u : 500u;
                        for (int32_t i = 0; i < static_cast<int32_t>(s->catalog.size()); ++i) {
                            const auto& sym = s->catalog[static_cast<size_t>(i)];
                            if (!q.empty()) {
                                const bool m_txt = CheckedListModel::contains_icase(sym.name, q) ||
                                                   CheckedListModel::contains_icase(sym.english, q) ||
                                                   CheckedListModel::contains_icase(sym.src, q) ||
                                                   CheckedListModel::contains_icase(sym.proto, q);
                                const bool m_py = use_py && CheckedListModel::contains_icase(sym.pinyin, q);
                                if (!m_txt && !m_py) continue;
                            }
                            s->hits.push_back(i);
                            const char* c[4] = {sym.src.c_str(), sym.kind.c_str(), sym.name.c_str(), sym.proto.c_str()};
                            lv.add_row(c, 4);
                            if (s->hits.size() >= cap) break;
                        }
                        if (!s->hits.empty()) {
                            algui_list_view_set_selected(s->list, 0);
                            if (s->detail) {
                                alg_widget_set_text(s->detail, s->catalog[static_cast<size_t>(s->hits[0])].proto.c_str());
                            }
                        } else if (s->detail) {
                            const std::string msg = "未找到匹配 “" + q + "” 的支持库命令、类型或常量（索引总量 " +
                                                    std::to_string(s->catalog.size()) + " 项）。";
                            alg_widget_set_text(s->detail, msg.c_str());
                        }
                    },
                    st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, run_search](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "search") == 0 || std::strcmp(cmd, "ok") == 0) {
                run_search(st);
            } else if (std::strcmp(cmd, "stop") == 0) {
                if (st->query) alg_widget_set_text(st->query, "");
                run_search(st);
            } else if (std::strcmp(cmd, "insert_item") == 0 && st->list && st->app) {
                const int32_t row = algui_list_view_selected(st->list);
                if (row >= 0 && row < static_cast<int32_t>(st->hits.size())) {
                    const auto& sym = st->catalog[static_cast<size_t>(st->hits[static_cast<size_t>(row)])];
                    alg_clipboard_set_text(st->app->window, sym.insert_text.c_str());
                    alg_widget ce = st->app->active_code_editor();
                    if (!ce && st->app->last_code_tab_index >= 0 &&
                        static_cast<size_t>(st->app->last_code_tab_index) < st->app->doc_list.size()) {
                        select_doc_tab(*st->app, st->app->last_code_tab_index);
                        ce = st->app->active_code_editor();
                    }
                    bool inserted = false;
                    if (ce) {
                        int32_t ar = -1, ac = -1;
                        if (algui_code_editor_active_cell(ce, &ar, &ac) && ar >= 0 && ac >= 0) {
                            const char* cur = algui_code_editor_cell_text(ce, ar, ac);
                            std::string next = cur ? std::string(cur) : std::string{};
                            if (!next.empty() && next.back() != ' ' && next.back() != '(') next.push_back(' ');
                            next += sym.insert_text;
                            const int32_t caret = sym.is_callable && next.size() >= 1
                                ? static_cast<int32_t>(next.size() - 1)
                                : static_cast<int32_t>(next.size());
                            if (algui_code_editor_focus_cell(ce, ar, ac, 1)) {
                                algui_code_editor_set_active_text_ex(ce, next.c_str(), caret);
                                inserted = true;
                            }
                        }
                    }
                    log_out(*st->app, ALG_CONSOLE_INFO,
                            inserted ? ("已插入 [" + sym.src + "] " + sym.insert_text + " 到当前代码行（并同步到剪贴板）")
                                     : ("已复制 [" + sym.src + "] " + sym.insert_text + " 到剪贴板（切至代码行可粘贴插入）"));
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

namespace detail {

std::string resolve_ide_module_path(const IdeApp& app, const std::string& recorded_path) {
    const std::string resolved = core::resolve_module_reference_path(
        recorded_path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    return resolved.empty() ? recorded_path : resolved;
}

bool is_module_file_present(const IdeApp& app, const std::string& path_utf8) {
    return !core::resolve_module_reference_path(
        path_utf8, app.project_doc.path_utf8, app.general_settings.module_dirs).empty();
}

std::string format_ec_module_detail(const core::EcModuleSummary& s) {
    std::string out;
    out += "模块名称：" + (s.name.empty() ? std::string("(未命名易模块)") : s.name) + "\n";
    out += "版本号：" + (s.version.empty() ? std::string("未指定") : s.version) + "\n";
    if (!s.author.empty()) {
        out += "作者：" + s.author + "\n";
    }
    if (!s.path.empty()) {
        out += "文件路径：" + s.path + "\n";
    }
    out += "模块状态：";
    if (!s.file_exists) {
        out += "文件缺失（磁盘上未找到该 .ec 文件）\n";
    } else if (s.loaded) {
        out += s.was_encrypted ? "WTLE 加密模块（已解锁）\n" : "标准易模块（已解析）\n";
        out += "公开符号：子程序 " + std::to_string(s.public_subs.size()) +
               " 个   类模块 " + std::to_string(s.public_classes.size()) +
               " 个   数据类型 " + std::to_string(s.public_types.size()) +
               " 个   常量/资源 " + std::to_string(s.public_consts.size()) + " 个\n";
    } else if (s.needs_password || s.wrong_password) {
        out += "WTLE 加密保护（需输入访问密码解锁查看公开符号）\n";
    } else {
        out += "未能解析模块内容\n";
    }
    if (!s.password_hint.empty()) {
        out += "密码提示：" + s.password_hint + "\n";
    }
    if (!s.description.empty()) {
        out += "模块说明：" + s.description + "\n";
    }
    return out;
}

std::string format_ec_password_prompt(const std::string& ec_path,
                                             const core::EcModuleSummary& sum,
                                             int attempt) {
    const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
    const std::string disp = !fname.empty() ? fname : ec_path;
    std::string hint;
    if (sum.wrong_password) {
        hint = "易模块密码不正确，请重新输入（剩余尝试 " + std::to_string(3 - attempt) + " 次）：\n" + disp;
    } else {
        hint = "易模块「" + disp + "」受 WTLE 密码保护，请输入访问密码解锁：";
    }
    if (!sum.password_hint.empty()) {
        hint += "\n作者提示：" + sum.password_hint;
    }
    return hint;
}

} // namespace detail

namespace dialogs_debug_detail {

std::string build_decompiled_module_trust_body(const std::string& ec_path,
                                               const core::EcModuleSummary& sum,
                                               const char* continue_tail_utf8) {
    const std::string disp = sum.name.empty() ? ec_path : sum.name;
    std::string body = "模块：" + disp + "\n路径：" + ec_path + "\n";
    if (!sum.archive_warnings.empty()) {
        body += "\n检测到以下特征：\n";
        for (const auto& w : sum.archive_warnings) {
            body += "  • " + w + "\n";
        }
    }
    body += "\n该模块疑似由反编译还原后重新编译或经第三方工具重打包，可能存在结构异常、逻辑改动或未知风险。\n"
            "点击“是”表示信任该模块并";
    if (continue_tail_utf8) body += continue_tail_utf8;
    return body;
}

} // namespace dialogs_debug_detail

/// DLG 603：模块公开符号树浏览
std::unique_ptr<DialogSession> open_module_tree_info_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner,
    const core::EcModuleSummary* summary) {
    struct State {
        IdeApp* app = nullptr;
        TreeModelData tree_data;
        std::vector<std::string> docs;
        int32_t default_sel = 0;
        alg_widget tree = 0;
        alg_widget doc = 0;
    };
    auto* st = new State();
    st->app = &app;

    auto add_sym = [st](int32_t parent, const std::string& label, CompIcon ic,
                        const std::string& doc_txt) -> int32_t {
        const int32_t id = st->tree_data.add(parent, label.c_str(), ic);
        st->docs.push_back(doc_txt);
        return id;
    };

    core::EcModuleSummary fallback_summary;
    const core::EcModuleSummary* active = summary;
    if (!active) {
        for (const auto& rec : app.project_doc.raw.moduleRecords.modules) {
            std::string err;
            core::EcModuleSummary cand;
            const std::string resolved = detail::resolve_ide_module_path(app, rec.path);
            const std::string pw = lookup_ide_module_password(app, rec.path, rec.name);
            if (core::inspect_ec_module_file(resolved, pw, cand, err) && cand.loaded) {
                fallback_summary = std::move(cand);
                active = &fallback_summary;
                break;
            }
        }
    }

    if (active) {
        std::string root_label = active->name.empty() ? std::string("易模块") : active->name;
        if (!active->version.empty()) root_label += " (v" + active->version + ")";
        const int32_t r_mod = add_sym(-1, root_label, CompIcon::Folder, detail::format_ec_module_detail(*active));
        st->default_sel = r_mod;
        bool picked_leaf = false;

        if (!active->public_subs.empty()) {
            const int32_t r_sub = add_sym(
                r_mod, "公开子程序 (" + std::to_string(active->public_subs.size()) + ")",
                CompIcon::Folder,
                "该易模块共导出 " + std::to_string(active->public_subs.size()) + " 个公开子程序。");
            for (const auto& sym : active->public_subs) {
                const std::string nm = sym.name.empty() ? std::string("(匿名子程序)") : sym.name;
                std::string proto = ".子程序 " + nm;
                if (!sym.signature.empty()) proto += " " + sym.signature;
                proto += ", 公开";
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_sub, nm, CompIcon::CodeFile, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_classes.empty()) {
            const int32_t r_cls = add_sym(
                r_mod, "公开类模块 (" + std::to_string(active->public_classes.size()) + ")",
                CompIcon::Folder,
                "该易模块共导出 " + std::to_string(active->public_classes.size()) + " 个公开类模块。");
            for (const auto& sym : active->public_classes) {
                const std::string nm = sym.name.empty() ? std::string("(匿名类模块)") : sym.name;
                std::string proto = ".类模块 " + nm + ", 公开";
                if (!sym.signature.empty()) proto += "\n" + sym.signature;
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_cls, nm, CompIcon::CodeFile, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_types.empty()) {
            const int32_t r_typ = add_sym(
                r_mod, "公开数据类型 (" + std::to_string(active->public_types.size()) + ")",
                CompIcon::ConstTable,
                "该易模块共导出 " + std::to_string(active->public_types.size()) + " 个公开自定义数据类型。");
            for (const auto& sym : active->public_types) {
                const std::string nm = sym.name.empty() ? std::string("(匿名数据类型)") : sym.name;
                std::string proto = ".数据类型 " + nm + ", 公开";
                if (!sym.signature.empty()) proto += "\n" + sym.signature;
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_typ, nm, CompIcon::ConstTable, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_consts.empty()) {
            const int32_t r_cst = add_sym(
                r_mod, "公开常量与资源 (" + std::to_string(active->public_consts.size()) + ")",
                CompIcon::ConstTable,
                "该易模块共导出 " + std::to_string(active->public_consts.size()) + " 个公开常量或资源。");
            for (const auto& sym : active->public_consts) {
                const std::string nm = sym.name.empty() ? std::string("(匿名常量)") : sym.name;
                std::string proto = ".常量 " + nm;
                if (!sym.signature.empty()) proto += ", " + sym.signature;
                proto += ", 公开";
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_cst, "#" + nm, CompIcon::ConstTable, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!picked_leaf) {
            const std::string empty_lbl = !active->file_exists
                ? std::string("(模块文件缺失)")
                : ((active->needs_password || active->wrong_password)
                       ? std::string("(模块已加密，请先输入密码解锁)")
                       : std::string("(该模块未导出公开符号)"));
            add_sym(r_mod, empty_lbl, CompIcon::ConstTable, detail::format_ec_module_detail(*active));
        }
    } else {
        st->default_sel = add_sym(
            -1, "当前未选择易模块", CompIcon::Folder,
            "当前工程尚未引入可浏览的易模块。\n\n"
            "请在「程序 → 易模块管理」中导入 .ec 易模块，或在「易模块文件信息」中选择 .ec 文件后点击「浏览公开符号树」。");
    }

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "module_tree_info", "易模块公开符号浏览",
        632, 430, true,
        [st](DialogSession& sess) {
            st->tree = sess.find("mt_tree");
            st->doc = sess.find("mt_doc");
            if (st->tree) {
                alg_item_model m{};
                m.struct_size = sizeof(m);
                m.user = &st->tree_data;
                m.row_count = &tm_rows;
                m.cell_text = &tm_text;
                m.child_count = &tm_child_count;
                m.child_at = &tm_child_at;
                algui::Tree t(st->tree);
                t.model(&m);
                t.expand_all();
                for (int32_t i = 0; i < static_cast<int32_t>(st->tree_data.nodes.size()); ++i) {
                    t.node_icon(i, st->app->icon(st->tree_data.nodes[static_cast<size_t>(i)].icon));
                }
                if (st->default_sel >= 0 && st->default_sel < static_cast<int32_t>(st->docs.size())) {
                    algui_tree_set_selected(st->tree, st->default_sel);
                }
                algui_tree_on_select(
                    st->tree,
                    [](alg_widget, int32_t id, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (s && s->doc && id >= 0 && id < static_cast<int32_t>(s->docs.size())) {
                            alg_widget_set_text(s->doc, s->docs[static_cast<size_t>(id)].c_str());
                        }
                    },
                    st);
            }
            if (st->doc && st->default_sel >= 0 && st->default_sel < static_cast<int32_t>(st->docs.size())) {
                alg_widget_set_text(st->doc, st->docs[static_cast<size_t>(st->default_sel)].c_str());
            }
            sess.cleanup = [st] {
                if (st->tree) algui_tree_set_model(st->tree, nullptr);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "copy_proto") == 0 && st->doc) {
                alg_clipboard_set_text(st->app->window, alg_widget_get_text(st->doc));
                log_out(*st->app, ALG_CONSOLE_INFO, "已复制模块符号声明原型到系统剪贴板");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 602：当前易模块文件信息
std::unique_ptr<DialogSession> open_module_info_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner,
    const core::EcModuleSummary* summary) {
    struct State {
        IdeApp*               app = nullptr;
        alg_window            win = 0;
        alg_widget            path_ed = 0;
        alg_widget            detail_ed = 0;
        core::EcModuleSummary summary;
        bool                  has_summary = false;
        std::string           last_error;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static void apply_ui(State* s) {
            if (!s) return;
            if (s->has_summary) {
                if (s->path_ed) alg_widget_set_text(s->path_ed, s->summary.path.c_str());
                if (s->detail_ed) {
                    std::string txt = detail::format_ec_module_detail(s->summary);
                    if (!s->summary.loaded && !s->last_error.empty()) {
                        txt += "诊断信息：" + s->last_error + "\n";
                    }
                    alg_widget_set_text(s->detail_ed, txt.c_str());
                }
            } else {
                if (s->path_ed) alg_widget_set_text(s->path_ed, "");
                if (s->detail_ed) {
                    alg_widget_set_text(
                        s->detail_ed,
                        "当前尚未选择易模块文件。\n"
                        "请点击上方「...」按钮选择一个 .ec 易模块文件以查看其版本、作者、说明及公开符号树。");
                }
            }
        }

        static void inspect_path(State* s, std::shared_ptr<bool> alive,
                                 const std::string& ec_path, const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                s->summary = sum;
                s->has_summary = true;
                s->last_error = err;
                apply_ui(s);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive || pw.empty()) return;
                        inspect_path(s, alive, ec_path, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (ok && !password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
            }
            s->summary = std::move(sum);
            s->has_summary = true;
            s->last_error = ok ? std::string{} : err;
            apply_ui(s);
        }
    };

    auto* st = new State();
    st->app = &app;
    if (summary) {
        st->summary = *summary;
        st->has_summary = true;
    } else if (!app.project_doc.raw.moduleRecords.modules.empty()) {
        const auto& rec = app.project_doc.raw.moduleRecords.modules.front();
        std::string err;
        const std::string resolved = detail::resolve_ide_module_path(app, rec.path);
        const std::string pw = lookup_ide_module_password(app, rec.path, rec.name);
        const bool ok = core::inspect_ec_module_file(resolved, pw, st->summary, err);
        if (st->summary.name.empty() && !rec.name.empty()) st->summary.name = rec.name;
        st->has_summary = true;
        if (!ok) st->last_error = err;
    }

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "module_info", "易模块文件信息",
        520, 290, false,
        [st](DialogSession& sess) {
            st->win = sess.win;
            st->path_ed = sess.find("mi_path");
            st->detail_ed = sess.find("mi_detail");
            State::apply_ui(st);
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_mod") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择易语言模块", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                    [st, alive = st->alive](const std::string& p) {
                        const std::string pw = (alive && *alive && st->app)
                            ? core::lookup_module_password(st->app->project_doc, p)
                            : std::string{};
                        State::inspect_path(st, alive, p, pw, 0);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "open_tree") == 0) {
                open_module_tree_info_dialog(*st->app, true, nullptr, sess.win,
                                             st->has_summary ? &st->summary : nullptr);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
