#include "dialogs_debug_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_core/ide_module_catalog.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

// 易模块管理对话框（DLG 294）

/// DLG 294：易模块管理对话框（真实读写 project_doc.raw.moduleRecords + 加密 .ec 解锁与会话密码持久 + 继续公开 + 刷新模块 + 嵌套详情与符号树）
std::unique_ptr<DialogSession> open_module_manager_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    if (is_debug_readonly(app)) return {};
    namespace fs = std::filesystem;
    struct ModEntry {
        bool                  referenced = true;
        size_t                mod_index = 0;
        bool                  reexport = false;
        bool                  legacy = false;
        std::string           display_name;
        std::string           ver_status;
        std::string           reexport_label;
        std::string           path;
        std::string           detail;
        core::EcModuleSummary summary;
    };
    struct State {
        IdeApp*               app = nullptr;
        alg_window            win = 0;
        std::vector<ModEntry> mods;
        std::vector<size_t>   visible_idx;
        alg_widget            search = 0;
        alg_widget            list = 0;
        alg_widget            reexport_chk = 0;
        alg_widget            enable_btn = 0;
        alg_widget            upgrade_btn = 0;
        alg_widget            refresh_btn = 0;
        alg_widget            delete_btn = 0;
        alg_widget            detail = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static fs::path resolve_default_ecom_dir() {
            const std::string exe_dir = ec::platform::executable_dir();
            if (exe_dir.empty()) return {};
            const fs::path base = core::utf8_to_fs_path(exe_dir);
            return (base / "ecom").lexically_normal();
        }

        static std::string normalize_key(const std::string& p) {
            std::string k = p;
            for (char& ch : k) {
                if (ch == '\\') ch = '/';
                else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            return k;
        }

        static void reload_from_project(State* s) {
            if (!s || !s->app) return;
            s->mods.clear();
            std::unordered_set<std::string> seen_paths;
            std::unordered_set<std::string> seen_fnames;

            const auto& recs = s->app->project_doc.raw.moduleRecords.modules;
            s->mods.reserve(recs.size() + 16u);
            for (size_t i = 0; i < recs.size(); ++i) {
                const auto& rec = recs[i];
                const std::string resolved = detail::resolve_ide_module_path(*s->app, rec.path);
                if (!resolved.empty()) {
                    seen_paths.insert(normalize_key(resolved));
                    seen_fnames.insert(normalize_key(core::fs_path_to_utf8(core::utf8_to_fs_path(resolved).filename())));
                }
                if (!rec.path.empty()) {
                    seen_paths.insert(normalize_key(rec.path));
                    seen_fnames.insert(normalize_key(core::fs_path_to_utf8(core::utf8_to_fs_path(rec.path).filename())));
                }
                const std::string pw = lookup_ide_module_password(*s->app, rec.path, rec.name);

                core::EcModuleSummary sum;
                std::string err;
                const bool ok = core::inspect_ec_module_file(resolved, pw, sum, err);

                std::string base_name = !rec.name.empty()
                    ? rec.name
                    : (!sum.name.empty() ? sum.name : ("易模块" + std::to_string(i + 1)));
                if (sum.name.empty()) sum.name = base_name;

                ModEntry entry;
                entry.referenced = true;
                entry.mod_index = i;
                entry.legacy = rec.legacy;
                entry.reexport = !rec.legacy && ((rec.flags & 1u) != 0u);
                entry.reexport_label = rec.legacy ? "-" : (entry.reexport ? "是" : "否");
                entry.path = rec.path;

                if (!sum.file_exists) {
                    entry.display_name = "[缺失] " + base_name;
                    entry.ver_status = "已启用 [缺失]";
                    entry.detail = "文件缺失：" + (rec.path.empty() ? std::string("(空路径)") : rec.path) +
                                   "\n请使用「程序 → 缺失易模块重定位」重新指定位置，或移除后重新导入。";
                } else if (ok && sum.loaded) {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 · " + (sum.version.empty() ? std::string("1.0") : sum.version);
                    if (sum.is_legacy_unencrypted()) entry.ver_status += " [旧版]";
                    else if (sum.is_legacy_encrypted_or_protected()) entry.ver_status += " [加密旧版]";
                    else if (sum.was_encrypted) entry.ver_status += " [密]";
                    entry.detail = base_name + " v" + (sum.version.empty() ? std::string("1.0") : sum.version);
                    if (!sum.author.empty()) entry.detail += " · 作者: " + sum.author;
                    if (!rec.legacy) {
                        entry.detail += std::string(" · 继续公开: ") + (entry.reexport ? "是" : "否");
                    }
                    entry.detail += "\n公开子程序 " + std::to_string(sum.public_subs.size()) +
                                    " · 类 " + std::to_string(sum.public_classes.size()) +
                                    " · 类型 " + std::to_string(sum.public_types.size()) +
                                    " · 常量 " + std::to_string(sum.public_consts.size());
                    if (sum.is_legacy_unencrypted()) {
                        entry.detail += "  |  旧版 krnln 模块（可点击「升级旧模块(&U)」自动升级为 ERT 兼容模块）";
                    } else if (sum.is_legacy_encrypted_or_protected()) {
                        entry.detail += "  |  受保护/加密旧版模块（需未加密原工程 .e 方可升级）";
                    } else if (!sum.description.empty()) {
                        entry.detail += "  |  " + sum.description;
                    }
                } else if (sum.needs_password || sum.wrong_password) {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 [已加密]";
                    entry.detail = "该易模块受 WTLE 密码保护，点击「刷新(&R)」或「模块详情...」输入密码解锁后可用于查看符号与编译。";
                    if (!sum.password_hint.empty()) entry.detail += "\n密码提示：" + sum.password_hint;
                } else {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 [异常]";
                    entry.detail = "无法解析易模块文件：" + (err.empty() ? rec.path : err);
                }

                entry.summary = std::move(sum);
                s->mods.push_back(std::move(entry));
            }

            // 顺便扫安装目录 ecom/ 以及系统配置里的模块目录，把本地可用但尚未引用的 .ec 一并列出来
            std::vector<fs::path> scan_dirs;
            auto push_scan_dir = [&](const fs::path& d) {
                if (d.empty()) return;
                std::error_code ec;
                if (!fs::is_directory(d, ec) || ec) return;
                const std::string key = normalize_key(core::fs_path_to_utf8(d.lexically_normal()));
                for (const auto& ex : scan_dirs) {
                    if (normalize_key(core::fs_path_to_utf8(ex)) == key) return;
                }
                scan_dirs.push_back(d.lexically_normal());
            };
            push_scan_dir(resolve_default_ecom_dir());
            for (const auto& d : s->app->general_settings.module_dirs) {
                if (!d.empty()) push_scan_dir(core::utf8_to_fs_path(d));
            }

            for (const auto& dir : scan_dirs) {
                std::error_code ec;
                for (const auto& ent : fs::directory_iterator(dir, ec)) {
                    if (ec) break;
                    if (!ent.is_regular_file(ec) || ec) continue;
                    std::string ext = core::fs_path_to_utf8(ent.path().extension());
                    for (char& ch : ext) {
                        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                    }
                    if (ext != ".ec") continue;
                    const std::string full = core::fs_path_to_utf8(ent.path().lexically_normal());
                    const std::string fname = core::fs_path_to_utf8(ent.path().filename());
                    if (seen_paths.count(normalize_key(full)) || seen_fnames.count(normalize_key(fname))) continue;
                    seen_paths.insert(normalize_key(full));
                    seen_fnames.insert(normalize_key(fname));

                    core::EcModuleSummary sum;
                    std::string err;
                    const bool ok = core::inspect_ec_module_file(full, "", sum, err);
                    const std::string stem = core::fs_path_to_utf8(ent.path().stem());
                    const std::string base_name = !sum.name.empty() ? sum.name : stem;

                    ModEntry entry;
                    entry.referenced = false;
                    entry.mod_index = static_cast<size_t>(-1);
                    entry.reexport_label = "-";
                    entry.path = full;
                    entry.display_name = base_name;
                    entry.ver_status = ok && sum.loaded
                        ? ("本地库 · " + (sum.version.empty() ? std::string("1.0") : sum.version))
                        : (sum.needs_password ? "本地库 [加密]" : "本地库");
                    entry.detail = "本地 ecom 模块（未引入当前工程）— 点击上方「引入所选(&E)」或双击该行即可加入当前工程。";
                    if (ok && sum.loaded) {
                        entry.detail += "\n公开子程序 " + std::to_string(sum.public_subs.size()) +
                                        " · 类 " + std::to_string(sum.public_classes.size()) +
                                        " · 类型 " + std::to_string(sum.public_types.size()) +
                                        " · 常量 " + std::to_string(sum.public_consts.size());
                        if (!sum.description.empty()) entry.detail += "  |  " + sum.description;
                    }
                    entry.summary = std::move(sum);
                    s->mods.push_back(std::move(entry));
                }
            }
        }

        static void sync_selection_ui(State* s, int32_t row) {
            if (!s) return;
            if (row >= 0 && row < static_cast<int32_t>(s->visible_idx.size())) {
                const size_t idx = s->visible_idx[static_cast<size_t>(row)];
                if (idx < s->mods.size()) {
                    const auto& entry = s->mods[idx];
                    if (s->detail) alg_widget_set_text(s->detail, entry.detail.c_str());
                    if (s->reexport_chk) {
                        alg_widget_set_enabled(s->reexport_chk, (entry.referenced && !entry.legacy) ? 1 : 0);
                        algui_check_box_set_checked(s->reexport_chk, (entry.referenced && entry.reexport) ? 1 : 0);
                    }
                    if (s->enable_btn) alg_widget_set_enabled(s->enable_btn, entry.referenced ? 0 : 1);
                    if (s->upgrade_btn) {
                        alg_widget_set_enabled(
                            s->upgrade_btn, (entry.referenced && entry.summary.is_legacy_unencrypted()) ? 1 : 0);
                    }
                    if (s->refresh_btn) alg_widget_set_enabled(s->refresh_btn, entry.referenced ? 1 : 0);
                    if (s->delete_btn) alg_widget_set_enabled(s->delete_btn, entry.referenced ? 1 : 0);
                    return;
                }
            }
            if (s->reexport_chk) {
                algui_check_box_set_checked(s->reexport_chk, 0);
                alg_widget_set_enabled(s->reexport_chk, 0);
            }
            if (s->enable_btn) alg_widget_set_enabled(s->enable_btn, 0);
            if (s->upgrade_btn) alg_widget_set_enabled(s->upgrade_btn, 0);
            if (s->refresh_btn) alg_widget_set_enabled(s->refresh_btn, 0);
            if (s->delete_btn) alg_widget_set_enabled(s->delete_btn, 0);
            if (!s->detail) return;
            if (s->mods.empty()) {
                alg_widget_set_text(
                    s->detail,
                    "当前工程与本地 ecom 目录暂无易模块 (.ec)。可将常用模块放入安装目录 ecom/ 文件夹，或点击「导入模块(&I)...」。");
            } else {
                alg_widget_set_text(s->detail, "未找到匹配当前筛选条件的易模块。");
            }
        }

        static void rebuild_list(State* s, int32_t prefer_row = 0) {
            if (!s || !s->list) return;
            const std::string q = s->search ? alg_widget_get_text(s->search) : "";
            s->visible_idx.clear();
            algui::ListView lv(s->list);
            lv.clear_rows();
            for (size_t i = 0; i < s->mods.size(); ++i) {
                const auto& m = s->mods[i];
                if (!q.empty() &&
                    !CheckedListModel::contains_icase(m.display_name, q) &&
                    !CheckedListModel::contains_icase(m.ver_status, q) &&
                    !CheckedListModel::contains_icase(m.reexport_label, q) &&
                    !CheckedListModel::contains_icase(m.path, q) &&
                    !CheckedListModel::contains_icase(m.detail, q)) {
                    continue;
                }
                s->visible_idx.push_back(i);
                const char* c[4] = {
                    m.display_name.c_str(),
                    m.ver_status.c_str(),
                    m.reexport_label.c_str(),
                    m.path.c_str(),
                };
                lv.add_row(c, 4);
            }
            if (!s->visible_idx.empty()) {
                const int32_t sel = std::clamp(prefer_row, 0, static_cast<int32_t>(s->visible_idx.size()) - 1);
                algui_list_view_set_selected(s->list, sel);
                sync_selection_ui(s, sel);
            } else {
                sync_selection_ui(s, -1);
            }
        }

        static void commit_import_module(State* s, std::shared_ptr<bool> alive,
                                         const std::string& ec_path, const std::string& password,
                                         const core::EcModuleSummary& sum) {
            if (!alive || !*alive || !s || !s->app) return;
            if (!ensure_project_doc_ready(*s->app)) {
                const std::string msg = "当前工程尚未就绪，无法导入易模块。";
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                return;
            }
            std::string err;
            if (!core::add_module_reference(s->app->project_doc.raw, ec_path, password, err)) {
                const std::string msg = "未能导入易模块：" + err;
                log_out(*s->app, ALG_CONSOLE_WARN, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                sync_status_and_title(*s->app, msg.c_str());
                return;
            }
            if (!password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
            }
            s->app->project_doc.dirty = true;
            populate_program_tree(*s->app);
            const std::string disp = sum.name.empty() ? ec_path : sum.name;
            const std::string ok_msg = "已导入易模块: " + disp;
            log_out(*s->app, ALG_CONSOLE_INFO, ok_msg + " (" + ec_path + ")");
            sync_status_and_title(*s->app, ok_msg.c_str());
            reload_from_project(s);
            const size_t ref_cnt = s->app->project_doc.raw.moduleRecords.modules.size();
            const int32_t new_row = ref_cnt > 0 ? static_cast<int32_t>(ref_cnt - 1) : 0;
            rebuild_list(s, new_row);
            if (sum.is_legacy_unencrypted() && ref_cnt > 0) {
                const size_t imported_mod_idx = ref_cnt - 1;
                offer_legacy_ec_migration(*s->app, {imported_mod_idx}, s->win, [s, alive, new_row]() {
                    if (!alive || !*alive) return;
                    State::reload_from_project(s);
                    State::rebuild_list(s, new_row);
                });
            } else if (sum.is_legacy_encrypted_or_protected()) {
                log_out(*s->app, ALG_CONSOLE_WARN,
                        "已导入加密/受保护旧版易模块「" + disp + "」，无法直接自动升级，请提供未加密原工程 (.e) 转换。");
            }
        }

        static void try_import_module(State* s, std::shared_ptr<bool> alive,
                                      const std::string& ec_path, const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (!ok && (sum.needs_password || sum.wrong_password)) {
                if (attempt >= 3) {
                    const std::string msg = "导入加密易模块失败：密码错误次数已达上限";
                    log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                    if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                    return;
                }
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            if (s->detail) alg_widget_set_text(s->detail, "已取消输入密码，未导入加密易模块。");
                            return;
                        }
                        try_import_module(s, alive, ec_path, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (!ok) {
                const std::string msg = "导入易模块失败：" + err;
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                sync_status_and_title(*s->app, msg.c_str());
                return;
            }
            if (sum.suspected_decompiled_recompiled) {
                const std::string disp = sum.name.empty() ? ec_path : sum.name;
                const std::string body = dialogs_debug_detail::build_decompiled_module_trust_body(
                    ec_path, sum, "继续引入；点击“否”取消导入。");
                open_ide_message_dialog(
                    *s->app, "安全提示",
                    "该模块疑似反编译后重编译模块，是否信任并继续引入？",
                    body.c_str(),
                    "请仅在确认模块来源可靠时选择“是”。",
                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
                    nullptr,
                    [s, alive, ec_path, password, sum, disp](int32_t btn, bool) {
                        if (!alive || !*alive || !s || !s->app) return;
                        if (btn != ALG_MDLG_BUTTON_YES) {
                            const std::string msg = "已取消引入疑似反编译后重编译模块：" + disp;
                            log_out(*s->app, ALG_CONSOLE_WARN, msg);
                            if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                            sync_status_and_title(*s->app, msg.c_str());
                            return;
                        }
                        log_out(*s->app, ALG_CONSOLE_WARN,
                                "用户已确认信任疑似反编译后重编译模块「" + disp + "」，继续引入。");
                        commit_import_module(s, alive, ec_path, password, sum);
                    },
                    true, ALG_MDLG_BUTTON_NO, s->win);
                return;
            }
            commit_import_module(s, alive, ec_path, password, sum);
        }

        static void try_refresh_module(State* s, std::shared_ptr<bool> alive,
                                       size_t mod_index, int32_t sel_row,
                                       const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            const auto& recs = s->app->project_doc.raw.moduleRecords.modules;
            if (mod_index >= recs.size()) return;
            const std::string ec_path = recs[mod_index].path;

            core::ModuleRefreshResult rres;
            std::string err;
            const bool ok = core::refresh_module_reference(
                s->app->project_doc, mod_index, password, rres, err,
                s->app->general_settings.module_dirs);
            if (!ok && (rres.needs_password || rres.wrong_password)) {
                if (attempt >= 3) {
                    const std::string msg = "刷新加密易模块失败：密码错误次数已达上限";
                    log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                    reload_from_project(s);
                    rebuild_list(s, sel_row);
                    if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                    return;
                }
                const std::string hint = detail::format_ec_password_prompt(ec_path, rres.summary, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, mod_index, sel_row, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            reload_from_project(s);
                            rebuild_list(s, sel_row);
                            if (s->detail) alg_widget_set_text(s->detail, "已取消输入密码，未能刷新加密易模块。");
                            return;
                        }
                        try_refresh_module(s, alive, mod_index, sel_row, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (!ok) {
                const std::string msg = "刷新易模块失败：" + err;
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                sync_status_and_title(*s->app, msg.c_str());
                reload_from_project(s);
                rebuild_list(s, sel_row);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                return;
            }
            populate_program_tree(*s->app);
            reload_from_project(s);
            rebuild_list(s, sel_row);
            const std::string disp = !rres.summary.name.empty() ? rres.summary.name : ec_path;
            const std::string msg = rres.changed
                ? ("已刷新易模块「" + disp + "」：检测到磁盘文件更新并已同步元数据")
                : ("已刷新易模块「" + disp + "」：磁盘内容与缓存一致");
            log_out(*s->app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(*s->app, msg.c_str());
        }

        static void try_view_info(State* s, std::shared_ptr<bool> alive,
                                  const std::string& ec_path, const std::string& fallback_name,
                                  const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (sum.name.empty() && !fallback_name.empty()) sum.name = fallback_name;
            if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, fallback_name, sum, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            open_module_info_dialog(*s->app, true, nullptr, s->win, &sum);
                            return;
                        }
                        try_view_info(s, alive, ec_path, fallback_name, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (ok && !password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
                const int32_t cur_sel = s->list ? algui_list_view_selected(s->list) : 0;
                reload_from_project(s);
                rebuild_list(s, cur_sel);
            }
            open_module_info_dialog(*s->app, true, nullptr, s->win, &sum);
        }

        static void open_selected_info(State* s, int32_t explicit_row = -1) {
            if (!s || !s->app) return;
            const int32_t sel = (explicit_row >= 0)
                ? explicit_row
                : (s->list ? algui_list_view_selected(s->list) : -1);
            if (sel >= 0 && sel < static_cast<int32_t>(s->visible_idx.size())) {
                const size_t idx = s->visible_idx[static_cast<size_t>(sel)];
                if (idx < s->mods.size()) {
                    const auto& entry = s->mods[idx];
                    const std::string resolved = detail::resolve_ide_module_path(*s->app, entry.path);
                    const std::string pw = core::lookup_module_password(
                        s->app->project_doc, entry.path, entry.summary.name);
                    try_view_info(s, s->alive, resolved, entry.summary.name, pw, 0);
                    return;
                }
            }
            open_module_info_dialog(*s->app, true, nullptr, s->win, nullptr);
        }
    };

    auto* st = new State();
    st->app = &app;
    State::reload_from_project(st);

    return open_json_dialog(
        app.engine, app.window, "module_manager", "易模块管理", 760, 462, true,
        [st](DialogSession& sess) {
            st->win = sess.win;
            st->search = sess.find("mm_search");
            st->list = sess.find("mm_list");
            st->reexport_chk = sess.find("mm_reexport");
            st->enable_btn = sess.find("enable_mod");
            st->upgrade_btn = sess.find("upgrade_mod");
            st->refresh_btn = sess.find("refresh_mod");
            st->delete_btn = sess.find("delete_mod");
            st->detail = sess.find("mm_detail");
            if (st->list) {
                alg_list_column cols[4]{
                    {"模块名称", 156.0f, 96.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"版本/状态", 132.0f, 84.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"继续公开", 68.0f, 52.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"文件路径", 0.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        State::sync_selection_ui(static_cast<State*>(u), row);
                    },
                    st);
                algui_list_view_on_activate(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || row < 0) return;
                        State::sync_selection_ui(s, row);
                        if (row < static_cast<int32_t>(s->visible_idx.size())) {
                            const size_t idx = s->visible_idx[static_cast<size_t>(row)];
                            if (idx < s->mods.size() && !s->mods[idx].referenced) {
                                const std::string p = s->mods[idx].path;
                                const std::string pw = core::lookup_module_password(s->app->project_doc, p);
                                State::try_import_module(s, s->alive, p, pw, 0);
                                return;
                            }
                        }
                        State::open_selected_info(s, row);
                    },
                    st);
                State::rebuild_list(st, 0);
            } else {
                State::sync_selection_ui(st, -1);
            }
            if (st->reexport_chk) {
                alg_widget_on_click(
                    st->reexport_chk,
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->app || !s->list || !s->reexport_chk) return;
                        const int32_t sel = algui_list_view_selected(s->list);
                        if (sel < 0 || sel >= static_cast<int32_t>(s->visible_idx.size())) {
                            algui_check_box_set_checked(s->reexport_chk, 0);
                            return;
                        }
                        const size_t idx = s->visible_idx[static_cast<size_t>(sel)];
                        if (idx >= s->mods.size() || !s->mods[idx].referenced) {
                            algui_check_box_set_checked(s->reexport_chk, 0);
                            return;
                        }
                        const size_t mod_idx = s->mods[idx].mod_index;
                        const std::string disp = s->mods[idx].display_name;
                        const bool want = algui_check_box_is_checked(s->reexport_chk) != 0;
                        std::string err;
                        if (core::set_module_reexport(s->app->project_doc, mod_idx, want, &err)) {
                            const std::string msg = "已设置易模块「" + disp + "」继续公开：" + (want ? "是" : "否");
                            log_out(*s->app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(*s->app, msg.c_str());
                            State::reload_from_project(s);
                            State::rebuild_list(s, sel);
                        } else {
                            algui_check_box_set_checked(s->reexport_chk, s->mods[idx].reexport ? 1 : 0);
                            const std::string msg = "切换继续公开失败：" + err;
                            log_out(*s->app, ALG_CONSOLE_WARN, msg);
                            if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                        }
                    },
                    st);
            }
            if (st->search) {
                algui::EditBox(st->search).on_change(
                    [](alg_widget, void* u) {
                        State::rebuild_list(static_cast<State*>(u), 0);
                    },
                    st);
            }
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "import_mod") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入新易模块", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                    [st, alive = st->alive](const std::string& p) {
                        const std::string pw = (alive && *alive && st->app)
                            ? core::lookup_module_password(st->app->project_doc, p)
                            : std::string{};
                        State::try_import_module(st, alive, p, pw, 0);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "enable_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && !st->mods[idx].referenced) {
                        const std::string p = st->mods[idx].path;
                        const std::string pw = core::lookup_module_password(st->app->project_doc, p);
                        State::try_import_module(st, st->alive, p, pw, 0);
                        return;
                    }
                }
                if (st->detail) alg_widget_set_text(st->detail, "请先在列表中选择一个本地 ecom 目录模块。");
            } else if (std::strcmp(cmd, "upgrade_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        const auto& entry = st->mods[idx];
                        if (entry.summary.is_legacy_unencrypted()) {
                            offer_legacy_ec_migration(*st->app, {entry.mod_index}, sess.win,
                                [st, alive = st->alive, sel]() {
                                    if (!alive || !*alive) return;
                                    State::reload_from_project(st);
                                    State::rebuild_list(st, sel);
                                });
                            return;
                        }
                        if (entry.summary.is_legacy_encrypted_or_protected()) {
                            if (st->detail) {
                                alg_widget_set_text(st->detail, "该旧版模块受 WTLE 加密或保护，无法直接自动升级，请使用未加密原工程 (.e) 转换。");
                            }
                            return;
                        }
                        if (st->detail) {
                            alg_widget_set_text(st->detail, "所选模块已是 ERT 兼容模块或不可自动升级。");
                        }
                        return;
                    }
                }
                if (st->detail) alg_widget_set_text(st->detail, "请先在列表中选择已引入的旧版易模块。");
            } else if (std::strcmp(cmd, "refresh_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        State::try_refresh_module(st, st->alive, st->mods[idx].mod_index, sel, {}, 0);
                        return;
                    }
                }
                State::reload_from_project(st);
                State::rebuild_list(st, std::max(0, sel));
            } else if (std::strcmp(cmd, "delete_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        const size_t mod_idx = st->mods[idx].mod_index;
                        const std::string removed_name = st->mods[idx].display_name;
                        const std::string removed_path = st->mods[idx].path;
                        std::string err;
                        if (core::remove_module_reference(st->app->project_doc.raw, mod_idx, err)) {
                            core::remember_module_password(st->app->project_doc, removed_path, "");
                            st->app->project_doc.dirty = true;
                            populate_program_tree(*st->app);
                            const std::string msg = "已移除易模块引用: " + removed_name;
                            log_out(*st->app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(*st->app, msg.c_str());
                            State::reload_from_project(st);
                            State::rebuild_list(st, sel);
                        } else {
                            const std::string msg = "移除易模块失败: " + err;
                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                            if (st->detail) alg_widget_set_text(st->detail, msg.c_str());
                        }
                    }
                }
            } else if (std::strcmp(cmd, "open_ecom") == 0) {
                const fs::path ecom = State::resolve_default_ecom_dir();
                if (!ecom.empty()) {
                    std::error_code ec;
                    fs::create_directories(ecom, ec);
                    const std::string u8 = core::fs_path_to_utf8(ecom);
                    (void)ec_open_in_file_manager(u8.c_str());
                    if (st->detail) {
                        alg_widget_set_text(st->detail, ("已打开本地模块目录：" + u8 + "\n放入 .ec 文件后点「刷新(&R)」即可列出。").c_str());
                    }
                }
            } else if (std::strcmp(cmd, "view_info") == 0) {
                State::open_selected_info(st);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
