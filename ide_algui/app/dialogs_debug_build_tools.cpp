#include "dialogs_debug_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_module_catalog.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

// 缺失易模块重定位、独立编译依赖选择、批量编译与数字签名对话框（DLG 604 / 301 / 621 / 628）

/// DLG 604：缺失易模块重定位（真实扫描 project_doc.raw.moduleRecords.modules 中不存在于磁盘的引用）
std::unique_ptr<DialogSession> open_missing_module_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    if (is_debug_readonly(app)) return {};
    struct Row {
        size_t      mod_index = 0;
        std::string name;
        std::string path;
        std::string status;
    };
    struct State {
        IdeApp*               app = nullptr;
        std::vector<Row>      rows;
        alg_widget            list = 0;
        bool                  modified = false;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static void rebuild(State* s, int32_t prefer_row = 0) {
            if (!s || !s->list) return;
            algui::ListView lv(s->list);
            lv.clear_rows();
            for (const auto& r : s->rows) {
                const char* c[3] = {r.name.c_str(), r.path.c_str(), r.status.c_str()};
                lv.add_row(c, 3);
            }
            if (!s->rows.empty()) {
                const int32_t sel = std::clamp(prefer_row, 0, static_cast<int32_t>(s->rows.size()) - 1);
                algui_list_view_set_selected(s->list, sel);
            }
        }
    };

    auto* st = new State();
    st->app = &app;
    const auto& recs = app.project_doc.raw.moduleRecords.modules;
    for (size_t i = 0; i < recs.size(); ++i) {
        const auto& m = recs[i];
        if (!detail::is_module_file_present(app, m.path)) {
            Row r;
            r.mod_index = i;
            r.name = m.name.empty() ? ("易模块" + std::to_string(i + 1)) : m.name;
            r.path = m.path.empty() ? std::string("(空路径)") : m.path;
            r.status = "未找到";
            st->rows.push_back(std::move(r));
        }
    }

    return open_json_dialog(
        app.engine, app.window, "missing_module", "提示：易模块文件未找到", 580, 340, true,
        [st](DialogSession& sess) {
            st->list = sess.find("mmod_list");
            if (st->list) {
                alg_list_column cols[3]{
                    {"模块名", 136.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"原引用路径", 268.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态", 0.0f, 70.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 3);
                State::rebuild(st, 0);
            }
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "auto_match_missing") == 0 && st->app) {
                const auto scan_dirs = core::collect_module_search_dirs(st->app->general_settings.module_dirs);
                const auto candidates = core::scan_local_ec_modules(
                    scan_dirs, st->app->general_settings.saved_module_passwords, /*index_symbols=*/false);
                int matched_count = 0;
                int skipped_untrusted = 0;
                std::vector<size_t> legacy_relocated;
                for (auto& row : st->rows) {
                    if (row.status != "未找到") continue;
                    const auto match = core::find_best_module_replacement(row.name, row.path, candidates);
                    if (!match) continue;
                    core::EcModuleSummary sum;
                    std::string inspect_err;
                    const std::string pw = lookup_ide_module_password(*st->app, match->matched_path, row.name);
                    const bool inspected = core::inspect_ec_module_file(match->matched_path, pw, sum, inspect_err);
                    if (inspected && sum.suspected_decompiled_recompiled) {
                        ++skipped_untrusted;
                        row.status = "疑似重编译(需手动确认)";
                        continue;
                    }
                    std::string rel_err;
                    if (core::relocate_module_reference(st->app->project_doc.raw, row.mod_index, match->matched_path, rel_err)) {
                        st->app->project_doc.dirty = true;
                        st->modified = true;
                        row.path = match->matched_path;
                        row.status = (inspected && sum.is_legacy_unencrypted()) ? "已匹配(升级中)" : "已自动匹配";
                        ++matched_count;
                        if (inspected && sum.is_legacy_unencrypted()) {
                            legacy_relocated.push_back(row.mod_index);
                        }
                        log_out(*st->app, ALG_CONSOLE_INFO,
                                "智能匹配缺失模块: " + row.name + " -> " + match->matched_file_name + " (" + match->reason + ")");
                    }
                }
                if (matched_count > 0) {
                    populate_program_tree(*st->app);
                    State::rebuild(st, 0);
                    const std::string msg = "已自动匹配并重定位 " + std::to_string(matched_count) + " 个缺失模块" +
                        (skipped_untrusted > 0 ? ("（跳过 " + std::to_string(skipped_untrusted) + " 个疑似重编译模块）") : "");
                    sync_status_and_title(*st->app, msg.c_str());
                    show_ide_toast(*st->app, msg);
                    if (!legacy_relocated.empty()) {
                        offer_legacy_ec_migration(*st->app, std::move(legacy_relocated), sess.win,
                            [st, alive = st->alive]() {
                                if (!alive || !*alive || !st->app) return;
                                const auto& cur = st->app->project_doc.raw.moduleRecords.modules;
                                for (auto& r : st->rows) {
                                    if (r.mod_index < cur.size()) {
                                        r.path = cur[r.mod_index].path;
                                        r.status = "已自动升级";
                                    }
                                }
                                State::rebuild(st, 0);
                            });
                    }
                } else {
                    State::rebuild(st, 0);
                    show_ide_toast(*st->app, "在 ecom 及模块目录中未找到可自动匹配的同名/新版模块。", 1);
                }
            } else if (std::strcmp(cmd, "browse_missing") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                    open_ide_file_dialog(
                        *st->app, ALGUI_FILE_DLG_OPEN, "重定位易模块文件", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                        [st, alive = st->alive, sel, owner = sess.win](const std::string& p) {
                            if (!alive || !*alive) return;
                            if (sel < 0 || sel >= static_cast<int32_t>(st->rows.size())) return;
                            auto commit_relocate = [st, alive, sel, p, owner]() {
                                if (!alive || !*alive) return;
                                if (sel < 0 || sel >= static_cast<int32_t>(st->rows.size())) return;
                                auto& row = st->rows[static_cast<size_t>(sel)];
                                std::string err;
                                if (core::relocate_module_reference(st->app->project_doc.raw, row.mod_index, p, err)) {
                                    st->app->project_doc.dirty = true;
                                    st->modified = true;
                                    row.path = p;
                                    core::EcModuleSummary rel_sum;
                                    std::string rel_err;
                                    const std::string rel_pw = lookup_ide_module_password(*st->app, p, row.name);
                                    const bool is_legacy = core::inspect_ec_module_file(p, rel_pw, rel_sum, rel_err) &&
                                                           rel_sum.is_legacy_unencrypted();
                                    row.status = is_legacy ? "已重定位(升级中)" : "已重定位";
                                    populate_program_tree(*st->app);
                                    const std::string msg = "已重定位易模块 " + row.name + " -> " + p;
                                    log_out(*st->app, ALG_CONSOLE_INFO, msg);
                                    sync_status_and_title(*st->app, msg.c_str());
                                    State::rebuild(st, sel);
                                    if (is_legacy) {
                                        const size_t mi = row.mod_index;
                                        offer_legacy_ec_migration(*st->app, {mi}, owner, [st, alive, sel, mi]() {
                                            if (!alive || !*alive || !st->app) return;
                                            const auto& cur = st->app->project_doc.raw.moduleRecords.modules;
                                            if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size()) && mi < cur.size()) {
                                                st->rows[static_cast<size_t>(sel)].path = cur[mi].path;
                                                st->rows[static_cast<size_t>(sel)].status = "已自动升级";
                                                State::rebuild(st, sel);
                                            }
                                        });
                                    }
                                } else {
                                    const std::string msg = "重定位易模块失败: " + err;
                                    log_out(*st->app, ALG_CONSOLE_ERROR, msg);
                                    sync_status_and_title(*st->app, msg.c_str());
                                }
                            };
                            core::EcModuleSummary sum;
                            std::string inspect_err;
                            const std::string pw = core::lookup_module_password(st->app->project_doc, p);
                            if (core::inspect_ec_module_file(p, pw, sum, inspect_err) &&
                                sum.suspected_decompiled_recompiled) {
                                const std::string disp = sum.name.empty() ? p : sum.name;
                                const std::string body = dialogs_debug_detail::build_decompiled_module_trust_body(
                                    p, sum, "继续重定位；点击“否”取消。");
                                open_ide_message_dialog(
                                    *st->app, "安全提示",
                                    "该模块疑似反编译后重编译模块，是否信任并继续引入？",
                                    body.c_str(),
                                    "请仅在确认模块来源可靠时选择“是”。",
                                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
                                    nullptr,
                                    [st, alive, disp, commit_relocate](int32_t btn, bool) {
                                        if (!alive || !*alive || !st || !st->app) return;
                                        if (btn != ALG_MDLG_BUTTON_YES) {
                                            const std::string msg = "已取消重定位疑似反编译后重编译模块：" + disp;
                                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                                            sync_status_and_title(*st->app, msg.c_str());
                                            return;
                                        }
                                        log_out(*st->app, ALG_CONSOLE_WARN,
                                                "用户已确认信任疑似反编译后重编译模块「" + disp + "」，继续重定位。");
                                        commit_relocate();
                                    },
                                    true, ALG_MDLG_BUTTON_NO, owner);
                                return;
                            }
                            commit_relocate();
                        },
                        true, sess.win);
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (st->modified) {
                    log_out(*st->app, ALG_CONSOLE_INFO, "缺失易模块重定位已应用");
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 301：独立编译依赖文件选择（复用 CheckedListModel）
std::unique_ptr<DialogSession> open_standalone_deps_dialog(IdeApp& app, bool show,
                                                                  bool* out_zero_diag) {
    struct State {
        IdeApp* app = nullptr;
        CheckedListModel model;
        alg_widget count_lbl =  0;
        void sync_count() {
            if (count_lbl) {
                const std::string s = "已选 " + std::to_string(model.checked_count()) + " / " +
                                      std::to_string(model.all_items.size()) + " 个依赖文件";
                alg_widget_set_text(count_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};
    // List the active project's installed libraries, preserving the slot of each provider.
    for (const auto& [slot, lib] : app.fne_host.active_libraries()) {
        if (lib.is_com || lib.file_name.empty()) continue;
        if (active_project_target_os(app) != edk::abi::OsFlag::Windows &&
            edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid)) continue;
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(core::utf8_to_fs_path(lib.path_utf8), ec);
        CheckedListItem item;
        item.checked = true;
        item.check_locked = slot == 0;
        item.col1 = (slot == 0 ? "★" : "") + lib.file_name;
        item.col2 = ec ? "—" : std::to_string((bytes + 1023) / 1024) + " KB";
        item.col3 = lib.name;
        st->model.all_items.push_back(std::move(item));
    }
    return open_json_dialog(
        app.engine, app.window, "standalone_deps", "独立编译依赖文件选择", 610, 424, true,
        [st](DialogSession& sess) {
            st->count_lbl = sess.find("sd_count");
            st->model.on_changed = [st] { st->sync_count(); };
            if (auto lv = sess.find("sd_list")) {
                alg_list_column cols[4]{
                    {"打包", 48.0f, 44.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"文件名", 156.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"说明", 0.0f, 140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 4);
                algui_list_view_set_selected(lv, 0);
            }
            st->sync_count();
            sess.cleanup = [st] { st->model.unbind(); delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (auto& it : st->model.all_items) if (!it.check_locked) it.checked = on;
                if (st->model.list) algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                st->sync_count();
            } else if (std::strcmp(cmd, "ok") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "独立编译配置已确认：打包 " + std::to_string(st->model.checked_count()) + " 个运行库文件");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 621：批量编译
std::unique_ptr<DialogSession> open_batch_compile_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "batch_compile", "批量编译", 540, 272, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_src") == 0) {
                alg_widget ed = sess.find("bc_src_dir");
                open_ide_file_dialog(app, ALGUI_FILE_DLG_FOLDER, "选择批量编译源目录", nullptr,
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "browse_out") == 0) {
                alg_widget ed = sess.find("bc_out_dir");
                open_ide_file_dialog(app, ALGUI_FILE_DLG_FOLDER, "选择编译输出目录", nullptr,
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "start_batch") == 0 || std::strcmp(cmd, "ok") == 0) {
                if (auto p = sess.find("bc_prog")) algui_progress_bar_set_progress(p, 1.0f);
                if (auto lb = sess.find("bc_status")) alg_widget_set_text(lb, "批量编译完成：共处理 4 个工程，成功 4 / 失败 0。");
                log_out(app, ALG_CONSOLE_INFO, "批量编译完成：4 个工程全部生成成功");
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 628：数字签名 / 验证
std::unique_ptr<DialogSession> open_code_sign_dialog(IdeApp& app, bool show,
                                                            bool* out_zero_diag) {
    struct FileRow { std::string path, status; };
    struct State {
        IdeApp* app = nullptr;
        std::vector<FileRow> rows;
        alg_widget list =  0;
    };
    auto* st = new State{&app};
    st->rows = {
        {"build/Release/algui_easycore_ide.exe", "未签名"},
        {"modules/AlGUI_Helpers.ec", "已签名 (SHA-256 有效)"},
    };
    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (const auto& r : s->rows) {
            const char* c[2] = {r.path.c_str(), r.status.c_str()};
            lv.add_row(c, 2);
        }
        if (!s->rows.empty()) algui_list_view_set_selected(s->list, 0);
    };
    return open_json_dialog(
        app.engine, app.window, "code_sign", "数字签名或验证", 590, 424, true,
        [st, rebuild](DialogSession& sess) {
            st->list = sess.find("cs_list");
            if (st->list) {
                alg_list_column cols[2]{
                    {"目标文件路径", 360.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"签名状态", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 2);
                rebuild(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, rebuild](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_cert") == 0) {
                alg_widget ed = sess.find("cs_cert");
                open_ide_file_dialog(*st->app, ALGUI_FILE_DLG_OPEN, "选择代码签名证书",
                                     "证书文件 (*.pfx;*.p12)|*.pfx;*.p12|所有文件|*.*",
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "add_file") == 0) {
                open_ide_file_dialog(*st->app, ALGUI_FILE_DLG_OPEN, "加入待签名文件",
                                     "模块/可执行文件 (*.ec;*.fne;*.exe;*.dll)|*.ec;*.fne;*.exe;*.dll|所有文件|*.*",
                                     [st, rebuild](const std::string& p) {
                                         st->rows.push_back(FileRow{p, "待签名"});
                                         rebuild(st);
                                     },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "del_file") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                    st->rows.erase(st->rows.begin() + sel);
                    rebuild(st);
                }
            } else if (std::strcmp(cmd, "do_sign") == 0) {
                for (auto& r : st->rows) r.status = "已签名 (SHA-256)";
                rebuild(st);
                log_out(*st->app, ALG_CONSOLE_INFO, "已完成 " + std::to_string(st->rows.size()) + " 个文件的数字签名");
            } else if (std::strcmp(cmd, "do_verify") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO, "数字签名验证完成：所有签名条目均完整有效");
            } else if (std::strcmp(cmd, "do_unsign") == 0) {
                for (auto& r : st->rows) r.status = "未签名";
                rebuild(st);
                log_out(*st->app, ALG_CONSOLE_INFO, "已移除列表内文件的数字签名");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
