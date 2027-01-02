#include "dialogs_assets_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

// 文件夹新建与归类整理、长文本输入、密码输入与通用列表选择对话框（DLG 624 / 625 / 592 / 600 / 248）

/// DLG 624：请输入文件夹名称
std::unique_ptr<DialogSession> open_new_folder_dialog(
    IdeApp& app, std::function<void(const std::string&)> on_ok, bool show,
    bool* out_zero_diag, alg_window custom_owner) {
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "new_folder", "新建文件夹", 388, 166,
        false,
        [](DialogSession& sess) {
            if (alg_widget ed = sess.find("nf_name")) {
                alg_widget_set_focus(ed);
                algui_edit_box_select_all(ed);
            }
        },
        [&app, on_ok](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string nm = sess.find("nf_name") ? alg_widget_get_text(sess.find("nf_name")) : "";
                if (!nm.empty()) {
                    if (on_ok) {
                        on_ok(nm);
                    } else {
                        std::string err;
                        if (!apply_create_folder(app, 0u, nm, nullptr, &err) && !err.empty()) {
                            log_out(app, ALG_CONSOLE_WARN, "新建文件夹失败: " + err);
                        }
                    }
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 625：文件夹整理（读写当前工程 EditFilter，按程序数据类型过滤 + 归类到右侧目录树 + 嵌套新建文件夹）
std::unique_ptr<DialogSession> open_folder_organize_dialog(IdeApp& app, bool show,
                                                                  bool* out_zero_diag) {
    struct ProgItem {
        int32_t     kind = 0;
        uint32_t    id = 0;
        std::string name;
        uint32_t    folder_index = 0;
    };
    struct State {
        IdeApp* app = nullptr;
        std::vector<eobjparse::sections::FolderGroup> staged_groups;
        std::vector<ProgItem> items;
        std::vector<int32_t> visible;
        TreeModelData tree_data;
        int32_t root_id = 0;
        alg_widget cmb_type =  0;
        alg_widget chk_hide =  0;
        alg_widget list =  0;
        alg_widget tree =  0;

        std::string folder_name(uint32_t fidx) const {
            if (fidx == 0u) return "(未归类)";
            for (const auto& g : staged_groups) {
                if (g.index == fidx) return g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
            }
            return "(未归类)";
        }

        uint32_t find_owner_folder(uint32_t member_id) const {
            if (member_id == 0u) return 0u;
            for (const auto& g : staged_groups) {
                if (std::find(g.memberIds.begin(), g.memberIds.end(), member_id) != g.memberIds.end()) {
                    return g.index;
                }
            }
            return 0u;
        }
    };
    auto* st = new State{&app};
    if (app.has_loaded_project) {
        const auto& raw = app.project_doc.raw;
        st->staged_groups = raw.editFilter.groups;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            const auto& a = raw.program.assemblies[i];
            std::string nm = a.name.empty() ? ("程序集" + std::to_string(i + 1)) : a.name;
            if (a.IsClass()) nm += " (类)";
            st->items.push_back({0, a.id, std::move(nm), st->find_owner_folder(a.id)});
        }
        for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
            const auto& f = raw.resource.forms[i];
            const std::string nm = f.name.empty() ? "_启动窗口" : f.name;
            st->items.push_back({1, f.id, nm, st->find_owner_folder(f.id)});
        }
        for (const auto& dt : raw.program.dataTypes) {
            if (!dt.name.empty()) st->items.push_back({2, dt.id, dt.name, st->find_owner_folder(dt.id)});
        }
        for (const auto& gv : raw.program.globals) {
            if (!gv.name.empty()) st->items.push_back({3, gv.id, gv.name, st->find_owner_folder(gv.id)});
        }
        for (const auto& dc : raw.program.dllCommands) {
            if (!dc.name.empty()) st->items.push_back({4, dc.id, dc.name, st->find_owner_folder(dc.id)});
        }
        for (const auto& c : raw.resource.constants) {
            if (edk::ids::ResourceKindOf(c.id) == edk::ids::ResourceKind::Constant && !c.name.empty()) {
                st->items.push_back({5, c.id, c.name, st->find_owner_folder(c.id)});
            }
        }
        for (const auto& pic : core::list_binary_resources(raw, edk::ids::ResourceKind::Picture)) {
            st->items.push_back({6, pic.id, "图片: " + (pic.name.empty() ? "未命名图片" : pic.name),
                                 st->find_owner_folder(pic.id)});
        }
        for (const auto& snd : core::list_binary_resources(raw, edk::ids::ResourceKind::Sound)) {
            st->items.push_back({6, snd.id, "声音: " + (snd.name.empty() ? "未命名声音" : snd.name),
                                 st->find_owner_folder(snd.id)});
        }
    }

    auto rebuild_tree = [](State* s, uint32_t select_folder_idx = 0u) {
        if (!s) return;
        s->tree_data.nodes.clear();
        s->root_id = s->tree_data.add(-1, "工程根目录（移出文件夹）", CompIcon::ProgRoot, -1, "", -1, "", "",
                                      TreeNodeKind::Generic, -1, 0, -1, 0u, true);
        std::unordered_set<uint32_t> valid_ids;
        for (const auto& g : s->staged_groups) {
            if (g.index != 0u) valid_ids.insert(g.index);
        }
        auto norm_parent = [&](const eobjparse::sections::FolderGroup& g) -> uint32_t {
            return (g.parentIndex != 0u && g.parentIndex != g.index && valid_ids.contains(g.parentIndex))
                       ? g.parentIndex
                       : 0u;
        };
        std::unordered_set<uint32_t> visited;
        int32_t selected_nid = s->root_id;
        std::function<void(int32_t, uint32_t)> add_level = [&](int32_t parent_nid, uint32_t p_idx) {
            for (const auto& g : s->staged_groups) {
                if (g.index == 0u || norm_parent(g) != p_idx) continue;
                if (!visited.insert(g.index).second) continue;
                const std::string lbl = g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
                const int32_t nid = s->tree_data.add(parent_nid, lbl.c_str(), CompIcon::Folder, -1, "", -1, "", "",
                                                     TreeNodeKind::Folder, -1, 0, -1, g.index, true);
                if (select_folder_idx != 0u && g.index == select_folder_idx) selected_nid = nid;
                add_level(nid, g.index);
            }
        };
        add_level(s->root_id, 0u);
        if (s->tree) {
            bind_tree_model(s->tree, s->tree_data, *s->app, true);
            if (selected_nid == s->root_id && s->tree_data.nodes.size() > 1u && select_folder_idx == 0u) {
                selected_nid = 1;
            }
            algui_tree_set_selected(s->tree, selected_nid);
        }
    };

    auto rebuild_items = [](State* s) {
        if (!s || !s->list) return;
        const int32_t kind = s->cmb_type ? std::max(0, algui_combo_box_selected(s->cmb_type)) : 0;
        const bool hide_assigned = s->chk_hide && algui_check_box_is_checked(s->chk_hide) != 0;
        s->visible.clear();
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (int32_t i = 0; i < static_cast<int32_t>(s->items.size()); ++i) {
            const auto& it = s->items[static_cast<size_t>(i)];
            if (it.kind != kind) continue;
            if (hide_assigned && it.folder_index != 0u) continue;
            s->visible.push_back(i);
            const std::string fname = s->folder_name(it.folder_index);
            const char* c[2] = {it.name.c_str(), fname.c_str()};
            lv.add_row(c, 2);
        }
        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
    };

    return open_json_dialog(
        app.engine, app.window, "folder_organize", "文件夹整理", 652, 444, true,
        [st, rebuild_items, rebuild_tree](DialogSession& sess) {
            st->cmb_type = sess.find("fo_type");
            st->chk_hide = sess.find("fo_hide");
            st->list = sess.find("fo_items");
            st->tree = sess.find("fo_tree");
            if (st->list) {
                alg_list_column cols[2]{
                    {"项目名称", 210.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"当前文件夹", 0.0f, 96.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 2);
                rebuild_items(st);
            }
            rebuild_tree(st, 0u);
            if (st->cmb_type) {
                algui_combo_box_on_change(
                    st->cmb_type,
                    [](alg_widget, int32_t, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const int32_t kind = s->cmb_type ? std::max(0, algui_combo_box_selected(s->cmb_type)) : 0;
                        const bool hide_a = s->chk_hide && algui_check_box_is_checked(s->chk_hide) != 0;
                        s->visible.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        for (int32_t i = 0; i < static_cast<int32_t>(s->items.size()); ++i) {
                            const auto& it = s->items[static_cast<size_t>(i)];
                            if (it.kind != kind) continue;
                            if (hide_a && it.folder_index != 0u) continue;
                            s->visible.push_back(i);
                            const std::string fname = s->folder_name(it.folder_index);
                            const char* c[2] = {it.name.c_str(), fname.c_str()};
                            lv.add_row(c, 2);
                        }
                        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
                    },
                    st);
            }
            if (st->chk_hide) {
                alg_widget_on_click(
                    st->chk_hide,
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const int32_t kind = s->cmb_type ? std::max(0, algui_combo_box_selected(s->cmb_type)) : 0;
                        const bool hide_a = s->chk_hide && algui_check_box_is_checked(s->chk_hide) != 0;
                        s->visible.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        for (int32_t i = 0; i < static_cast<int32_t>(s->items.size()); ++i) {
                            const auto& it = s->items[static_cast<size_t>(i)];
                            if (it.kind != kind) continue;
                            if (hide_a && it.folder_index != 0u) continue;
                            s->visible.push_back(i);
                            const std::string fname = s->folder_name(it.folder_index);
                            const char* c[2] = {it.name.c_str(), fname.c_str()};
                            lv.add_row(c, 2);
                        }
                        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
                    },
                    st);
            }
            sess.cleanup = [st] {
                if (st->tree) algui_tree_set_model(st->tree, nullptr);
                delete st;
            };
        },
        [st, rebuild_items, rebuild_tree](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "move_item") == 0) {
                const int32_t row = st->list ? algui_list_view_selected(st->list) : -1;
                const int32_t node = st->tree ? algui_tree_selected(st->tree) : -1;
                if (row >= 0 && row < static_cast<int32_t>(st->visible.size()) &&
                    node >= 0 && node < static_cast<int32_t>(st->tree_data.nodes.size())) {
                    auto& it = st->items[static_cast<size_t>(st->visible[static_cast<size_t>(row)])];
                    const uint32_t target_fidx = st->tree_data.nodes[static_cast<size_t>(node)].folder_index;
                    for (auto& g : st->staged_groups) {
                        auto rm = std::remove(g.memberIds.begin(), g.memberIds.end(), it.id);
                        if (rm != g.memberIds.end()) g.memberIds.erase(rm, g.memberIds.end());
                    }
                    if (target_fidx != 0u && it.id != 0u) {
                        for (auto& g : st->staged_groups) {
                            if (g.index == target_fidx) {
                                g.memberIds.push_back(it.id);
                                g.SetExpanded(true);
                                break;
                            }
                        }
                    }
                    it.folder_index = target_fidx;
                    rebuild_items(st);
                    log_out(*st->app, ALG_CONSOLE_INFO,
                            "已归类项目 “" + it.name + "” → " + st->folder_name(target_fidx));
                }
            } else if (std::strcmp(cmd, "new_folder") == 0) {
                uint32_t parent_idx = 0u;
                const int32_t sel_node = st->tree ? algui_tree_selected(st->tree) : -1;
                if (sel_node >= 0 && sel_node < static_cast<int32_t>(st->tree_data.nodes.size())) {
                    parent_idx = st->tree_data.nodes[static_cast<size_t>(sel_node)].folder_index;
                }
                open_new_folder_dialog(
                    *st->app,
                    [st, rebuild_tree, parent_idx](const std::string& nm) {
                        uint32_t max_idx = 0u;
                        for (const auto& g : st->staged_groups) {
                            if (g.index > max_idx) max_idx = g.index;
                            if (g.parentIndex == parent_idx && g.name == nm) return;
                        }
                        eobjparse::sections::FolderGroup grp;
                        grp.flags0 = eobjparse::sections::kFolderGroupFlagExpanded;
                        grp.index = max_idx + 1u;
                        grp.parentIndex = parent_idx;
                        grp.name = nm;
                        st->staged_groups.push_back(std::move(grp));
                        rebuild_tree(st, max_idx + 1u);
                    },
                    true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (st->app && st->app->has_loaded_project && !st->app->safe_view_only && !is_debug_readonly(*st->app)) {
                    st->app->project_doc.raw.editFilter.groups = st->staged_groups;
                    st->app->project_doc.raw.editFilter.present = !st->staged_groups.empty();
                    st->app->project_doc.dirty = true;
                    populate_program_tree(*st->app);
                    sync_status_and_title(*st->app, "已应用文件夹整理方案");
                    log_out(*st->app, ALG_CONSOLE_INFO, "文件夹整理方案已应用并更新程序树");
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 592：长文本输入对话框（支持组件文本型属性多行编辑、从磁盘导入 UTF-8/GBK/GB18030/UTF-16/UTF-32/Big5/Shift-JIS 文本、以及新建工程长文本常量）
std::unique_ptr<DialogSession> open_long_text_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    const std::string& initial_text_utf8,
    std::function<void(const std::string&)> on_confirm,
    const std::string& title_override_utf8,
    const std::string& prompt_override_utf8) {
    struct State {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        alg_widget memo = 0;
        alg_widget info = 0;
        alg_widget prompt = 0;
        std::string prompt_base_text;
        alg_color prompt_base_color{0, 0, 0, 0};
        float prompt_base_weight = 400.0f;
        std::function<void(const std::string&)> on_confirm;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);
        std::string last_encoding;

        void reset_import_status() const {
            if (!prompt) return;
            alg_widget_set_text(prompt, prompt_base_text.c_str());
            alg_widget_set_style_color_all(prompt, ALG_STYLE_TEXT_COLOR, prompt_base_color);
            alg_widget_set_style_number(prompt, "font-weight", prompt_base_weight,
                                        ALG_STYLE_ANY_STATE);
        }

        void show_import_result(bool ok, const std::string& detail = {}) const {
            if (!prompt) return;
            if (ok) {
                alg_widget_set_text(prompt, ("导入成功 · 用时 " + detail).c_str());
                alg_widget_set_style_color_all(prompt, ALG_STYLE_TEXT_COLOR,
                                               alg_color{74, 222, 128, 255});
            } else {
                alg_widget_set_text(prompt, ("导入失败：" + detail).c_str());
                alg_widget_set_style_color_all(prompt, ALG_STYLE_TEXT_COLOR,
                                               alg_color{255, 107, 107, 255});
            }
            alg_widget_set_style_number(prompt, "font-weight", 700.0f, ALG_STYLE_ANY_STATE);
        }

        void sync_info() const {
            if (!info || !memo) return;
            const char* raw = alg_widget_get_text(memo);
            const std::string_view sv = raw ? std::string_view(raw) : std::string_view{};
            int32_t lines = 1;
            for (char ch : sv) {
                if (ch == '\n') ++lines;
            }
            std::string msg = "行数：" + std::to_string(lines) +
                              "  ·  字节：" + std::to_string(sv.size());
            if (!last_encoding.empty()) {
                msg += "  ·  编码：" + last_encoding;
            }
            msg += "  ·  提示：右键复制/粘贴，回车换行，Ctrl+Enter 确认，Esc 取消";
            alg_widget_set_text(info, msg.c_str());
            alg_widget_invalidate(info);
        }

        void commit_and_close() {
            if (!app || !sess || sess->closing) return;
            const char* raw = memo ? alg_widget_get_text(memo) : nullptr;
            const std::string txt = raw ? std::string(raw) : std::string{};
            if (on_confirm) {
                auto cb = on_confirm;
                sess->request_close();
                cb(txt);
                return;
            }
            if (!is_debug_readonly(*app) && ensure_project_doc_ready(*app)) {
                (void)sync_all_code_editors_to_doc(*app);
                auto& raw_proj = app->project_doc.raw;
                const std::string cname = core::generate_unique_res_name(
                    raw_proj, edk::ids::ResourceKind::Constant, "常量");
                uint32_t max_serial = raw_proj.program.allocatedId;
                for (const auto& existing_c : raw_proj.resource.constants) {
                    const uint32_t low = existing_c.id & 0x00FFFFFFu;
                    if (low >= max_serial) max_serial = low + 1u;
                }
                if (max_serial == 0u) max_serial = 1u;
                eobjparse::sections::ResourceConstant rc;
                rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, max_serial);
                raw_proj.program.allocatedId = max_serial + 1u;
                rc.kind = edk::ids::ResourceKind::Constant;
                rc.type = eobjparse::sections::kConstantLongTextFlag;
                rc.hidden = false;
                rc.name = cname;
                rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
                rc.decodedValue.text = txt;
                rc.decodedValue.textHasNul = true;
                rc.decodedValue.textLengthZero = false;
                rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw_proj.Charset());
                rc.complete = true;
                raw_proj.resource.constants.push_back(std::move(rc));
                raw_proj.resource.rawConstantCollection.clear();
                raw_proj.resource.present = true;
                app->project_doc.dirty = true;
                populate_program_tree(*app);
                reload_open_constants_tab(*app);
                const std::string msg = "已新建长文本常量「" + cname + "」(" +
                                        std::to_string(txt.size()) + " 字节)";
                log_out(*app, ALG_CONSOLE_INFO, msg);
                sync_status_and_title(*app, msg.c_str());
            } else {
                log_out(*app, ALG_CONSOLE_INFO, "长文本编辑已提交（" + std::to_string(txt.size()) + " 字节）");
            }
            sess->request_close();
        }
    };

    const bool prop_mode = static_cast<bool>(on_confirm);
    const std::string dlg_title = !title_override_utf8.empty()
        ? title_override_utf8
        : (prop_mode ? std::string("请输入文本:") : std::string("请输入长文本常量"));
    auto st = std::make_shared<State>(State{&app, nullptr, 0, 0, 0, std::string{},
                                            alg_color{0, 0, 0, 0}, 400.0f,
                                            std::move(on_confirm)});
    const std::string init_lf = core::normalize_text_to_lf(initial_text_utf8);

    return open_json_dialog(
        app.engine, app.window, "long_text", dlg_title.c_str(), 552, 384, true,
        [st, prop_mode, init_lf, prompt_override_utf8](DialogSession& sess) {
            st->sess = &sess;
            st->memo = sess.find("lt_memo");
            st->info = sess.find("lt_info");
            st->prompt = sess.find("lt_prompt");
            if (!prompt_override_utf8.empty()) {
                if (alg_widget lbl = sess.find("lt_prompt")) {
                    alg_widget_set_text(lbl, prompt_override_utf8.c_str());
                }
            }
            if (st->prompt) {
                const char* base_txt = alg_widget_get_text(st->prompt);
                st->prompt_base_text = base_txt ? base_txt : "";
                st->prompt_base_color = alg_widget_style_color(
                    st->prompt, ALG_STYLE_TEXT_COLOR, alg_color{226, 230, 242, 255},
                    ALG_STYLE_ANY_STATE);
                st->prompt_base_weight = alg_widget_style_number(
                    st->prompt, "font-weight", 400.0f, ALG_STYLE_ANY_STATE);
            }
            if (st->memo) {
                if (prop_mode || !init_lf.empty()) {
                    alg_widget_set_text(st->memo, init_lf.c_str());
                }
                if (st->app) attach_edit_box_context_menu(*st->app, st->memo);
                algui_edit_box_focus(st->memo);
                algui::EditBox(st->memo).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_info();
                    },
                    st.get());
                alg_widget_on_key(
                    st->memo,
                    [](alg_widget, int32_t key, int32_t shift, int32_t ctrl, int32_t alt, void* u) -> int32_t {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->sess) return 0;
                        if (algui_popup_top() != 0) return 0;
                        if (key == ALG_KEY_ENTER && ctrl != 0 && alt == 0) {
                            s->commit_and_close();
                            return 1;
                        }
                        if (key == ALG_KEY_ESCAPE && shift == 0 && ctrl == 0 && alt == 0) {
                            s->sess->request_close();
                            return 1;
                        }
                        return 0;
                    },
                    st.get());
            }
            st->sync_info();
            sess.cleanup = [st] {
                *st->alive = false;
                st->sess = nullptr;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "import_txt") == 0) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入文本文件",
                    "文本文件 (*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv)|*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv|所有文件 (*.*)|*.*",
                    [st, alive, owner_win = sess.win](const std::string& p) {
                        if (!alive || !*alive || p.empty() || !st->memo) return;
                        auto do_import = [st, alive, p]() {
                        if (!alive || !*alive || !st->memo) return;
                        const auto import_t0 = std::chrono::steady_clock::now();
                        auto elapsed_ms_text = [&]() -> std::string {
                            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - import_t0).count();
                            if (us < 1000) return "<1 ms";
                            return std::to_string((us + 500) / 1000) + " ms";
                        };
                        std::ifstream ifs(core::utf8_to_fs_path(p), std::ios::binary | std::ios::ate);
                        if (!ifs) {
                            st->show_import_result(false, "无法打开所选文件");
                            show_ide_toast(*st->app, "无法打开文本文件: " + p, 2);
                            return;
                        }
                        const std::streamoff sz = ifs.tellg();
                        if (sz < 0) {
                            st->show_import_result(false, "无法读取文件大小");
                            show_ide_toast(*st->app, "无法读取文本文件大小: " + p, 2);
                            return;
                        }
                        ifs.seekg(0, std::ios::beg);
                        try {
                            std::string raw(static_cast<size_t>(sz), '\0');
                            if (sz > 0) {
                                if (!ifs.read(raw.data(), sz)) {
                                    st->show_import_result(false, "读取文本文件失败");
                                    show_ide_toast(*st->app, "读取文本文件失败: " + p, 2);
                                    return;
                                }
                                raw.resize(static_cast<size_t>(ifs.gcount()));
                            }
                            std::string detected_enc;
                            std::string content = core::decode_imported_text_file_owned(std::move(raw), &detected_enc);
                            st->last_encoding = detected_enc;
                            const size_t imported_bytes = content.size();
                            alg_widget_set_text(st->memo, content.c_str());
                            std::string().swap(content);
                            st->sync_info();
                            st->show_import_result(true, elapsed_ms_text());
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "已导入文本文件 [" + detected_enc + "] (" + std::to_string(imported_bytes) + " 字节): " + p);
                        } catch (const std::bad_alloc&) {
                            st->show_import_result(false, "内存不足");
                            const std::string err = "内存不足，无法导入该文本文件";
                            log_out(*st->app, ALG_CONSOLE_ERROR, err + ": " + p);
                            show_ide_toast(*st->app, err, 2);
                        } catch (const std::length_error&) {
                            st->show_import_result(false, "文本过长");
                            const std::string err = "文本过长，无法导入该文本文件";
                            log_out(*st->app, ALG_CONSOLE_ERROR, err + ": " + p);
                            show_ide_toast(*st->app, err, 2);
                        }
                        };
                        std::error_code size_ec;
                        const auto fsz = std::filesystem::file_size(core::utf8_to_fs_path(p), size_ec);
                        constexpr uintmax_t kWarnImportBytes = 100ull * 1024ull * 1024ull;
                        if (!size_ec && fsz > kWarnImportBytes) {
                            const double mb = static_cast<double>(fsz) / (1024.0 * 1024.0);
                            char msg_buf[256];
                            std::snprintf(msg_buf, sizeof(msg_buf),
                                "所选文本约 %.1f MB，超过 100 MB。\n导入后可能占用 1 GB 以上内存，是否继续导入？",
                                mb);
                            open_ide_message_dialog(
                                *st->app, "导入大文本确认", "文件超过 100 MB", msg_buf, nullptr,
                                ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
                                [do_import, alive](int32_t btn, bool) {
                                    if (btn == ALG_MDLG_BUTTON_YES && alive && *alive) do_import();
                                },
                                true, 0, owner_win);
                            return;
                        }
                        do_import();
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "clear_txt") == 0) {
                if (st->memo) {
                    alg_widget_set_text(st->memo, "");
                    st->last_encoding.clear();
                    st->sync_info();
                    st->reset_import_status();
                    log_out(*st->app, ALG_CONSOLE_INFO, "已清空长文本内容");
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                st->commit_and_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 600：密码输入对话框（带掩码 edit_box，支持真实 WTLE 加密 .e/.ec 解锁回调）
std::unique_ptr<DialogSession> open_password_input_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    const std::string& hint_utf8,
    std::function<void(const std::string&, bool)> on_submit,
    alg_window custom_owner) {
    struct State {
        IdeApp* app = nullptr;
        std::string hint;
        std::function<void(const std::string&, bool)> on_submit;
        bool has_custom_submit = false;
    };
    auto* st = new State{&app, hint_utf8, std::move(on_submit), false};
    st->has_custom_submit = static_cast<bool>(st->on_submit);

    auto do_submit = [](State* s, DialogSession& sess) {
        if (!s) return;
        const std::string pw = sess.find("pw_edit") ? alg_widget_get_text(sess.find("pw_edit")) : "";
        const bool rem = sess.find("pw_remember") && algui_check_box_is_checked(sess.find("pw_remember")) != 0;
        auto cb = s->on_submit;
        IdeApp* a = s->app;
        sess.request_close();
        if (cb) {
            cb(pw, rem);
        } else if (a) {
            log_out(*a, ALG_CONSOLE_INFO,
                    std::string("密码校验已提交（长度=") + std::to_string(pw.size()) +
                        (rem ? "，已勾选会话记忆" : "") + "）");
        }
    };

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "password_input", "密码输入", 452, 276, false,
        [st](DialogSession& sess) {
            if (auto h = sess.find("pw_hint")) {
                if (!st->hint.empty()) {
                    alg_widget_set_text(h, st->hint.c_str());
                } else if (st->has_custom_submit) {
                    alg_widget_set_text(h, "该易语言工程或模块受 WTLE 密码保护，请输入访问密码解锁打开。");
                }
            }
            if (auto ed = sess.find("pw_edit")) {
                if (st->has_custom_submit) {
                    alg_widget_set_text(ed, "");
                }
                alg_widget_set_focus(ed);
                struct EnterCtx {
                    State* st;
                    DialogSession* sess;
                    void (*submit_fn)(State*, DialogSession&);
                };
                auto* ectx = new EnterCtx{st, &sess, +[](State* s, DialogSession& ss) {
                    if (!s) return;
                    const std::string pw = ss.find("pw_edit") ? alg_widget_get_text(ss.find("pw_edit")) : "";
                    const bool rem = ss.find("pw_remember") && algui_check_box_is_checked(ss.find("pw_remember")) != 0;
                    auto cb = s->on_submit;
                    IdeApp* a = s->app;
                    ss.request_close();
                    if (cb) cb(pw, rem);
                    else if (a) {
                        log_out(*a, ALG_CONSOLE_INFO,
                                std::string("密码校验已提交（长度=") + std::to_string(pw.size()) +
                                    (rem ? "，已勾选会话记忆" : "") + "）");
                    }
                }};
                alg_widget_on_key(ed, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
                    auto* ec = static_cast<EnterCtx*>(u);
                    if (ec && key == ALG_KEY_ENTER) {
                        ec->submit_fn(ec->st, *ec->sess);
                        return 1;
                    }
                    return 0;
                }, ectx);
                sess.cleanup = [st, ectx] {
                    delete ectx;
                    delete st;
                };
            } else {
                sess.cleanup = [st] { delete st; };
            }
        },
        [st, do_submit](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                do_submit(st, sess);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 248：通用列表选择对话框
std::unique_ptr<DialogSession> open_list_select_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    static constexpr const char* kChoices[][2] = {
        {"_启动窗口", "主桌面窗体（Windows 窗口程序入口）"},
        {"窗口_设置向导", "辅助参数配置子窗口"},
        {"程序集_主逻辑", "核心事件调度与启动子程序"},
        {"类_配置管理器", "持久化读写 JSON 工程配置"},
        {"资源_工具条图标", "16×16 紫线框暗色矢量图集"},
    };
    return open_json_dialog(
        app.engine, app.window, "list_select", "请选择", 464, 336, true,
        [](DialogSession& sess) {
            if (auto lv = sess.find("ls_list")) {
                alg_list_column cols[2]{
                    {"候选项目", 156.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"说明", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(lv, cols, 2);
                algui::ListView wrap(lv);
                for (const auto& c : kChoices) {
                    const char* cells[2] = {c[0], c[1]};
                    wrap.add_row(cells, 2);
                }
                algui_list_view_set_selected(lv, 0);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const int32_t r = sess.find("ls_list") ? algui_list_view_selected(sess.find("ls_list")) : 0;
                const char* nm = (r >= 0 && r < static_cast<int32_t>(std::size(kChoices))) ? kChoices[r][0] : "";
                log_out(app, ALG_CONSOLE_INFO, std::string("列表选择结果: ") + nm);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
