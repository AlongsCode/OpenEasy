#include "dialogs_config_internal.hpp"
#include "dialogs_config.h"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_core/ide_lib_usage.hpp"
#include "ide_core/ide_pinyin.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

// 支持库配置与工程整体搜寻对话框（DLG 321 / 30773）

/// DLG 321：支持库配置（lib/ 目录切换与扫描、SHA-256 缓存、32 位隔离沙盒探测与热载入、拼音筛选、COM 标记）
std::unique_ptr<DialogSession> open_lib_config_dialog(IdeApp& app, bool show,
                                                      bool* out_zero_diag,
                                                      const char* initial_select_stem) {
    if (is_debug_readonly(app)) return {};
    struct EntryMeta {
        size_t      scanned_idx = static_cast<size_t>(-1);
        std::string stem;
        std::string file_name;
        std::string display_name;
        uint32_t    project_slot = 0xFFFFFFFFu;
        bool        in_use = false;
        bool        is_core = false;
        bool        required_ui = false;
        bool        mandatory() const { return is_core || required_ui; }
        bool        is_com = false;
        bool        from_project_dir = false;
        bool        has_win_units = false;
        uint32_t    os_mask = 0;
        uint64_t    ext_os_mask = 0;
        bool        has_meta = false;
    };
    struct State {
        IdeApp*                app = nullptr;
        CheckedListModel       model;
        std::vector<EntryMeta> entries;
        std::set<std::string>  removed_stems;
        alg_widget             dir_edit = 0;
        alg_widget             search = 0;
        alg_widget             filter_cmb = 0;
        alg_widget             platform_cmb = 0;
        uint64_t               platform_filter = 0;
        alg_widget             detail = 0;
        alg_widget             count_lbl = 0;
        int32_t                filter_mode = 0; // 0=全部, 1=仅已勾选, 2=含窗口组件, 3=已探测/缓存
        alg_widget             remove_btn = 0;
        alg_widget             probe_btn = 0;
        std::shared_ptr<bool>  alive = std::make_shared<bool>(true);

        void fill_item_from_summary(const FneLibrarySummary& s, EntryMeta& meta,
                                    bool checked, CheckedListItem& it) {
            meta.is_com = s.is_com;
            meta.from_project_dir = s.from_project_dir;
            meta.os_mask = s.is_com ? edk::abi::os_win : s.os_mask;
            meta.ext_os_mask = s.is_com
                ? edk::platform::Raw(edk::platform::ExtOs::Windows)
                : (s.ext_os_mask ? s.ext_os_mask : edk::platform::from_legacy_bits(s.os_mask));
            const int32_t unit_cnt = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
            meta.has_win_units = (unit_cnt > 0);
            meta.has_meta = (s.loaded || s.cached || !s.name.empty());
            meta.display_name = meta.has_meta ? s.name : s.file_name;

            const bool safe_view_blocked = (app && app->safe_view_only && meta.from_project_dir);
            it.check_locked = meta.mandatory() || meta.is_com || safe_view_blocked;
            it.checked = !safe_view_blocked && (meta.mandatory() || (!meta.is_com && checked));
            if (meta.is_com) {
                it.col1 = std::string("★ ") + (meta.has_meta ? (s.name + " (" + meta.stem + ")") : s.file_name);
                it.col2 = "COM";
                it.col3 = "COM包装";
            } else {
                it.col1 = meta.has_meta ? (s.name + " (" + meta.stem + ")") : s.file_name;
                it.col2 = (s.loaded || s.cached)
                    ? (std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver))
                    : "-";
                it.col3 = (s.loaded || s.cached)
                    ? (std::to_string(s.cmd_count) + " / " + std::to_string(s.type_count) + " / " +
                       std::to_string(unit_cnt))
                    : "-";
            }

            std::string status_tag;
            auto arch_enc_suffix = [&]() -> std::string {
                std::string tags;
                if (s.bitness == 64u) tags += "·x64";
                else if (s.bitness == 32u) tags += "·x86";
                if (s.loaded) {
                    if (s.language == edk::abi::lang::utf8) tags += "·UTF-8";
                    else if (s.language == edk::abi::lang::gbk) tags += "·GBK";
                }
                return tags;
            };
            if (meta.is_core) {
                status_tag = "[核心运行时 · 必需] ";
            } else if (meta.required_ui) {
                status_tag = "[工程界面库 · 必需] ";
            } else if (meta.is_com) {
                status_tag = "[COM包装] ";
            } else if (s.loaded_slot != 0xFFFFu) {
                status_tag = "[已载入·槽" + std::to_string(s.loaded_slot) + arch_enc_suffix() + "] ";
            } else if (s.loaded) {
                status_tag = "[已探测" + arch_enc_suffix() + "] ";
            } else if (s.cached) {
                status_tag = "[已缓存" + arch_enc_suffix() + "] ";
            } else if (!s.error.empty()) {
                status_tag = "[探测失败] ";
            } else {
                status_tag = (s.bitness == 64u ? "[未探测·x64] " : (s.bitness == 32u ? "[未探测·x86] " : "[未探测] "));
            }
            if (meta.from_project_dir) {
                status_tag = "[工程目录] " + status_tag;
            }
            if (!meta.is_core && !meta.is_com && app) {
                const auto trust_st = library_trust_status(*app, s);
                if (trust_st == core::LibTrustStatus::UntrustedModified) {
                    status_tag = "[哈希与官方不符] " + status_tag;
                } else if (trust_st == core::LibTrustStatus::UntrustedUnknown) {
                    status_tag = "[未信任] " + status_tag;
                }
            }
            if (meta.in_use) {
                status_tag = "[使用中] " + status_tag;
            }

            if (meta.is_com) {
                it.col4 = status_tag + "COM 类型库包装文件（仅列示，不作为 .fne 载入）";
            } else if (!s.explain.empty()) {
                it.col4 = status_tag + dialogs_config_detail::flatten_oneline(s.explain, 84);
            } else if (s.loaded || s.cached) {
                it.col4 = status_tag + std::to_string(s.cmd_count) + "命令 · " +
                          std::to_string(s.type_count) + "类型 · " + std::to_string(s.const_count) + "常量";
                if (unit_cnt > 0) it.col4 += " · " + std::to_string(unit_cnt) + "组件";
            } else if (!s.error.empty()) {
                it.col4 = status_tag + dialogs_config_detail::flatten_oneline(s.error, 72);
            } else {
                it.col4 = status_tag + "独立隔离沙盒后台自动读取名称与元数据中（也可点击「探测」）";
            }

            // 预计算中文拼音首字母与全拼，支持原版 e.exe 拼音简码快速查找（如 kzjm / tsgn / yyjk）
            it.search_pinyin = meta.stem + " " + s.file_name;
            if (!s.name.empty()) {
                it.search_pinyin += " " + core::pinyin_initials_utf8(s.name) +
                                    " " + core::pinyin_full_utf8(s.name);
            }

            // TODO: COM 包装库现在只能看不能用，要接 com.run/ocx.run 的 InitCtl 才拿得到元数据
            std::string det;
            if (meta.is_com) {
                det = "★ " + s.file_name + "  [COM 包装支持库]\n";
                det += "相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8) + "\n";
                const std::string pdir = dialogs_config_detail::parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "相关目录：" + pdir + "\n";
                det += "说明：该文件为 COM 类型库包装文件（*.npk / *.opk），本 IDE 默认不执行原生 COM 载入，仅作工程引用展示。";
            } else if (meta.has_meta) {
                det = s.name + " [" + s.file_name + "]";
                if (s.loaded || s.cached) {
                    det += "  v" + std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver);
                }
                det += "   " + status_tag;
                if (s.loaded || s.cached) {
                    det += "\n提供了 " + std::to_string(s.type_count) + " 种数据类型，" +
                           std::to_string(s.cmd_count) + " 种命令，" +
                           std::to_string(s.const_count) + " 个常量，" +
                           std::to_string(unit_cnt) + " 个窗口组件。";
                }
                det += "\n相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8);
                const std::string pdir = dialogs_config_detail::parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "\n相关目录：" + pdir;
                if (!s.guid.empty()) det += "\n数字签名：" + s.guid;
                if (!s.sha256.empty()) det += "\nSHA-256 ：" + s.sha256;
                if (!s.categories.empty()) {
                    det += "\n命令分类：";
                    const size_t show_cats = std::min<size_t>(s.categories.size(), 12u);
                    for (size_t ci = 0; ci < show_cats; ++ci) {
                        if (ci > 0) det += "、";
                        det += s.categories[ci];
                    }
                    if (s.categories.size() > show_cats) {
                        det += " 等共 " + std::to_string(s.categories.size()) + " 类";
                    }
                }
                if (!s.explain.empty()) {
                    det += "\n说明：" + s.explain;
                } else if (!s.error.empty()) {
                    det += "\n错误：" + s.error;
                }
            } else {
                det = s.file_name + "  [尚未探测]\n";
                det += "相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8) + "\n";
                const std::string pdir = dialogs_config_detail::parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "相关目录：" + pdir + "\n";
                if (!s.sha256.empty()) det += "SHA-256 ：" + s.sha256 + "\n";
                det += "说明：支持库名称由独立隔离沙盒进程（JobObject UI 隔离 + 降权令牌 + 超时看门狗）在后台自动读取并写入本地 SHA-256 缓存，也可点击「扫描全部(&S)」或「探测(&P)」立即重试。";
                if (!s.error.empty()) det += "\n上次探测错误：" + s.error;
            }
            if (meta.is_core) det = "核心运行时由工程决定，不能取消或重复加载。\n" + det;
            if (meta.required_ui) det = "当前工程的窗口依赖此界面库，不能取消或移除。\n" + det;
            if (meta.in_use && !meta.mandatory()) {
                det = "当前工程正在使用此支持库 [使用中]，取消勾选前请先移除相关代码、声明或组件引用。\n" + det;
            }
            if (meta.from_project_dir) {
                det += "\n来源：当前工程目录（仅对当前工程有效，不写入全局默认启用列表）";
                if (safe_view_blocked) {
                    det += "\n安全限制：当前为安全查看模式，已禁止探测或载入工程目录中的支持库。";
                }
            }
            if (meta.ext_os_mask) {
                const auto platforms = core::format_supported_ext_os_list(meta.ext_os_mask);
                det += "\n支持平台：" + platforms;
                if (!core::library_supports_ext_os(meta.ext_os_mask,
                                                   edk::platform::from_legacy_os(active_project_target_os(*app)))) {
                    it.col4 = "[当前目标不可用] " + it.col4;
                }
            }
            it.detail = std::move(det);
        }

        void set_count_status(const std::string& text, bool is_error) const {
            dialogs_config_detail::set_themed_status_label(count_lbl, text, is_error);
        }

        void sync_count() {
            if (!count_lbl) return;
            int32_t loaded_cnt = 0;
            int32_t probe_done = 0, probe_total = 0;
            bool probing = false;
            if (app) {
                loaded_cnt = static_cast<int32_t>(app->fne_host.active_libraries().size());
                probing = is_async_probe_running(*app, &probe_done, &probe_total);
            }
            int32_t meta_cnt = 0;
            for (const auto& e : entries) {
                if (e.has_meta) ++meta_cnt;
            }
            std::string s = "已勾选 " + std::to_string(model.checked_count()) + " / " +
                            std::to_string(model.all_items.size()) + "（已探测/缓存 " +
                            std::to_string(meta_cnt) + " · 实载 " + std::to_string(loaded_cnt) + "）";
            if (probing && probe_total > 0) {
                s += "  ·  隔离沙盒读取中 " + std::to_string(probe_done) + "/" + std::to_string(probe_total);
            }
            set_count_status(s, false);
        }

        void sync_detail(int32_t vis_row) {
            const auto* entry = vis_row >= 0 && vis_row < static_cast<int32_t>(model.visible_idx.size())
                ? &entries[static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis_row)])] : nullptr;
            if (remove_btn) alg_widget_set_enabled(remove_btn, entry && !entry->mandatory());
            const bool allow_probe = entry && !entry->is_core && !entry->is_com &&
                                     !(app && app->safe_view_only && entry->from_project_dir);
            if (probe_btn) alg_widget_set_enabled(probe_btn, allow_probe);
            if (!detail) return;
            if (vis_row >= 0 && vis_row < static_cast<int32_t>(model.visible_idx.size())) {
                const auto& it = model.all_items[static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis_row)])];
                alg_widget_set_text(detail, it.detail.c_str());
            } else {
                const std::string empty_msg =
                    "当前筛选条件下无匹配的支持库（工作列表共 " + std::to_string(entries.size()) + " 项）。";
                alg_widget_set_text(detail, empty_msg.c_str());
            }
        }

        void apply_current_filter(const std::string& preferred_stem = "") {
            if (platform_cmb && app) {
                platform_filter = dialogs_config_detail::resolve_lib_platform_filter_mask(
                    algui_combo_box_selected(platform_cmb), active_project_target_os(*app));
            }
            const std::string q = search ? alg_widget_get_text(search) : "";
            model.rebuild_filter(q);
            if (model.list) {
                const auto os = edk::platform::from_legacy_os(active_project_target_os(*app));
                const alg_color gray = app->light_theme ? alg_color{125, 130, 140, 255}
                                                        : alg_color{145, 150, 160, 255};
                for (size_t row = 0; row < model.visible_idx.size(); ++row) {
                    const auto mask = entries[model.visible_idx[row]].ext_os_mask;
                    const bool dim = mask && !core::library_supports_ext_os(mask, os);
                    for (int col = 1; col < 5; ++col)
                        algui_list_view_set_cell_color(model.list, static_cast<int32_t>(row), col, dim ? gray : alg_color{});
                }
            }
            int32_t sel_vis = -1;
            if (!preferred_stem.empty()) {
                for (size_t vi = 0; vi < model.visible_idx.size(); ++vi) {
                    const size_t ri = static_cast<size_t>(model.visible_idx[vi]);
                    if (ri < entries.size() && entries[ri].stem == preferred_stem) {
                        sel_vis = static_cast<int32_t>(vi);
                        break;
                    }
                }
            }
            if (sel_vis < 0 && !model.visible_idx.empty()) sel_vis = 0;
            if (model.list && sel_vis >= 0) {
                algui_list_view_set_selected(model.list, sel_vis);
            }
            sync_detail(sel_vis);
            sync_count();
        }

        void rebuild_entries(bool preserve_checks) {
            if (!app) return;
            std::unordered_map<std::string, bool> prev_checks;
            std::string prev_stem;
            if (preserve_checks) {
                for (size_t i = 0; i < entries.size() && i < model.all_items.size(); ++i) {
                    prev_checks[entries[i].stem] = model.all_items[i].checked;
                }
                if (model.list) {
                    const int32_t vis = algui_list_view_selected(model.list);
                    if (vis >= 0 && vis < static_cast<int32_t>(model.visible_idx.size())) {
                        const size_t ri = static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis)]);
                        if (ri < entries.size()) prev_stem = entries[ri].stem;
                    }
                }
            }

            entries.clear();
            model.all_items.clear();

            if (dir_edit) {
                alg_widget_set_text(dir_edit, app->fne_host.lib_dir_utf8().c_str());
            }

            const auto& scanned = app->fne_host.scanned_libraries();
            const std::string active_core_stem = app->fne_host.core_stem();
            std::set<std::string> default_set;
            for (const auto& nm : app->support_lib_settings.default_enabled) {
                default_set.insert(lib_stem_lower(nm));
            }
            default_set.insert(active_core_stem);

            const auto required = app->project_doc.loaded
                ? core::required_ui_provider(app->project_doc.raw) : std::string_view{};
            std::set<uint32_t> used_slots;
            if (app->project_doc.loaded) {
                used_slots = core::compute_used_library_slots(app->project_doc.raw, app->sdk_meta);
            }
            auto resolve_project_slot = [&](const FneLibrarySummary& s, const std::string& stem) -> uint32_t {
                if (app->project_doc.loaded) {
                    const auto& libs = app->project_doc.raw.program.libraries;
                    for (size_t li = 0; li < libs.size(); ++li) {
                        if ((!libs[li].guid.empty() && !s.guid.empty() &&
                             edk::runtime::same_id(libs[li].guid, s.guid)) ||
                            (!libs[li].file.empty() && lib_stem_lower(libs[li].file) == stem)) {
                            return static_cast<uint32_t>(li);
                        }
                    }
                }
                if (s.loaded_slot != 0xFFFFu) return static_cast<uint32_t>(s.loaded_slot);
                return 0xFFFFFFFFu;
            };

            if (!scanned.empty()) {
                std::vector<size_t> order;
                order.reserve(scanned.size());
                for (size_t i = 0; i < scanned.size(); ++i) {
                    const auto& s = scanned[i];
                    const std::string stem = lib_stem_lower(s.file_name);
                    if (s.loaded_slot != 0u) {
                        if (core::is_core_lib_guid(s.guid) || core::is_core_lib_stem(stem)) continue;
                        if (stem != required && removed_stems.count(stem) > 0) continue;
                    }
                    order.push_back(i);
                }
                const bool use_default_pref =
                    !app->project_doc.loaded && app->fne_host.active_libraries().size() <= 1;
                auto rank_of = [&](size_t idx) -> int {
                    const auto& s = scanned[idx];
                    const std::string stem = lib_stem_lower(s.file_name);
                    if (s.loaded_slot == 0u) return 0;
                    if (!required.empty() && stem == required) return 0;
                    if (s.loaded_slot != 0xFFFFu) return 1;
                    if (use_default_pref && default_set.count(stem) > 0) return 2;
                    if (!s.is_com && (s.loaded || s.cached)) return 3;
                    if (!s.is_com) return 4;
                    return 5; // COM 包装支持库排在末尾
                };
                std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                    const int ra = rank_of(a);
                    const int rb = rank_of(b);
                    if (ra != rb) return ra < rb;
                    if (ra == 0 && (scanned[a].loaded_slot == 0u) != (scanned[b].loaded_slot == 0u)) {
                        return scanned[a].loaded_slot == 0u;
                    }
                    if (ra == 1 && scanned[a].loaded_slot != scanned[b].loaded_slot) {
                        return scanned[a].loaded_slot < scanned[b].loaded_slot;
                    }
                    return lib_stem_lower(scanned[a].file_name) < lib_stem_lower(scanned[b].file_name);
                });

                entries.reserve(order.size());
                model.all_items.reserve(order.size());
                for (size_t idx : order) {
                    const auto& s = scanned[idx];
                    EntryMeta meta;
                    meta.scanned_idx = idx;
                    meta.file_name = s.file_name;
                    meta.stem = lib_stem_lower(s.file_name);
                    meta.is_core = s.loaded_slot == 0u;
                    meta.required_ui = !s.is_com && !required.empty() && required == meta.stem;
                    meta.is_com = s.is_com;
                    meta.from_project_dir = s.from_project_dir;
                    meta.project_slot = resolve_project_slot(s, meta.stem);
                    meta.in_use = (meta.project_slot != 0xFFFFFFFFu && used_slots.count(meta.project_slot) > 0u);

                    bool checked = s.loaded_slot != 0xFFFFu;
                    if (preserve_checks) {
                        if (auto pit = prev_checks.find(meta.stem); pit != prev_checks.end()) {
                            checked = pit->second;
                        }
                    } else if (!checked && !meta.is_com && use_default_pref && default_set.count(meta.stem) > 0) {
                        checked = true;
                    }
                    CheckedListItem it;
                    fill_item_from_summary(s, meta, checked, it);
                    entries.push_back(std::move(meta));
                    model.all_items.push_back(std::move(it));
                }
            }

            if (model.list) {
                apply_current_filter(prev_stem);
            }
        }
    };
    auto* st = new State{&app};
    st->rebuild_entries(/*preserve_checks=*/false);

    const std::string init_stem = initial_select_stem ? lib_stem_lower(initial_select_stem) : std::string{};
    return open_json_dialog(
        app.engine, app.window, "lib_config", "支持库配置（以 ★ 开头为 COM 包装支持库）", 760, 568, true,
        [st, init_stem, show](DialogSession& sess) {
            st->dir_edit = sess.find("lc_dir");
            st->search = sess.find("lc_search");
            st->filter_cmb = sess.find("lc_filter");
            st->platform_cmb = sess.find("lc_platform");
            st->detail = sess.find("lc_detail");
            st->count_lbl = sess.find("lc_count");
            st->probe_btn = sess.find("lc_probe");
            st->remove_btn = sess.find("lc_remove");
            if (st->dir_edit && st->app) {
                alg_widget_set_text(st->dir_edit, st->app->fne_host.lib_dir_utf8().c_str());
            }
            st->model.extra_filter = [st](size_t i) -> bool {
                if (i >= st->entries.size() || i >= st->model.all_items.size()) return false;
                if (st->platform_filter && !(st->entries[i].ext_os_mask & st->platform_filter)) return false;
                if (st->filter_mode == 1) return st->model.all_items[i].checked;
                if (st->filter_mode == 2) return st->entries[i].has_win_units;
                if (st->filter_mode == 3) return st->entries[i].has_meta;
                return true;
            };
            st->model.extra_match = [st](size_t i, const std::string& q) -> bool {
                if (i >= st->entries.size() || i >= st->model.all_items.size()) return false;
                return static_cast<bool>(core::match_symbol_utf8(st->model.all_items[i].col1, st->entries[i].stem, q));
            };
            st->model.on_changed = [st] { st->sync_count(); };
            alg_widget lv = sess.find("lc_list");
            if (lv) {
                alg_list_column cols[5]{
                    {"启用", 44.0f, 40.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"支持库名称", 216.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"版本", 52.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"命令/类型/组件", 104.0f, 82.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态 / 说明", 0.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 5);
                algui_list_view_on_select(
                    lv,
                    [](alg_widget, int32_t row, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_detail(row);
                    },
                    st);
            }
            if (st->search) {
                algui::EditBox(st->search).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_current_filter();
                    },
                    st);
            }
            if (st->filter_cmb) {
                algui_combo_box_set_selected(st->filter_cmb, 0);
                algui_combo_box_on_change(
                    st->filter_cmb,
                    [](alg_widget, int32_t idx, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s) return;
                        s->filter_mode = std::clamp<int32_t>(idx, 0, 3);
                        s->apply_current_filter();
                    },
                    st);
            }
            if (st->platform_cmb) {
                algui_combo_box_on_change(st->platform_cmb,
                    [](alg_widget, int32_t, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_current_filter();
                    }, st);
            }
            st->apply_current_filter(init_stem);
            if (st->app && show) {
                std::shared_ptr<bool> alive = st->alive;
                st->app->lib_config_refresh_cb = [st, alive]() {
                    if (!alive || !*alive || !st->app) return;
                    st->rebuild_entries(/*preserve_checks=*/true);
                };
                if (!is_async_probe_running(*st->app)) {
                    (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                }
            }
            sess.cleanup = [st] {
                if (st->app) st->app->lib_config_refresh_cb = nullptr;
                if (st->alive) *st->alive = false;
                st->model.unbind();
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "apply_filter") == 0) {
                if (st->filter_cmb) {
                    st->filter_mode = std::clamp<int32_t>(algui_combo_box_selected(st->filter_cmb), 0, 3);
                }
                st->apply_current_filter();
            } else if (std::strcmp(cmd, "browse_dir") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_FOLDER, "选择易语言支持库目录 (lib)", nullptr,
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || !st->app) return;
                        std::string msg;
                        if (change_support_lib_directory(*st->app, p, msg)) {
                            st->removed_stems.clear();
                            st->rebuild_entries(/*preserve_checks=*/true);
                            (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                        } else if (!msg.empty()) {
                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "refresh_dir") == 0 && st->app) {
                const std::string dir = st->app->fne_host.lib_dir_utf8();
                if (!dir.empty()) {
                    rescan_support_library_directory(*st->app, dir);
                }
                st->removed_stems.clear();
                st->rebuild_entries(/*preserve_checks=*/true);
                populate_library_tree(*st->app);
                (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "已刷新支持库目录，共检测到 " +
                            std::to_string(st->app->fne_host.scanned_libraries().size()) + " 个支持库文件");
            } else if (std::strcmp(cmd, "install_lib") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                open_install_lib_dialog(
                    *st->app, true, nullptr, sess.win,
                    [st, alive]() {
                        if (!alive || !*alive || !st->app) return;
                        st->removed_stems.clear();
                        st->rebuild_entries(/*preserve_checks=*/true);
                        (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                    });
            } else if (std::strcmp(cmd, "scan_all") == 0 && st->app) {
                if (start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/true)) {
                    log_out(*st->app, ALG_CONSOLE_INFO,
                            "已启动独立隔离沙盒后台扫描全部未缓存/重试支持库名称与元数据...");
                    st->sync_count();
                } else {
                    st->rebuild_entries(/*preserve_checks=*/true);
                    log_out(*st->app, ALG_CONSOLE_INFO, "当前目录下全部支持库均已有名称缓存，无需重复扫描");
                }
            } else if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (int32_t idx : st->model.visible_idx) {
                    const size_t ui = static_cast<size_t>(idx);
                    if (ui >= st->entries.size()) continue;
                    auto& item = st->model.all_items[ui];
                    if (!item.check_locked) item.checked = on;
                }
                if (st->model.list) {
                    algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                }
                st->sync_count();
            } else if (std::strcmp(cmd, "remove_lib") == 0 && st->model.list && st->app) {
                const int32_t vis = algui_list_view_selected(st->model.list);
                if (vis >= 0 && vis < static_cast<int32_t>(st->model.visible_idx.size())) {
                    const size_t real = static_cast<size_t>(st->model.visible_idx[static_cast<size_t>(vis)]);
                    if (real < st->entries.size()) {
                        if (st->entries[real].mandatory()) {
                            log_out(*st->app, ALG_CONSOLE_WARN, "当前工程必需 " + st->entries[real].stem + "，不可移除");
                        } else {
                            if (st->app->project_doc.loaded && st->entries[real].project_slot != 0xFFFFFFFFu) {
                                const auto hits = core::find_library_usages(
                                    st->app->project_doc.raw, st->app->sdk_meta,
                                    st->entries[real].project_slot, 64u);
                                if (!hits.empty()) {
                                    const std::string& lib_disp = !st->entries[real].display_name.empty()
                                        ? st->entries[real].display_name : st->entries[real].stem;
                                    const std::string diag = core::format_uncheck_blocked_message(lib_disp, hits);
                                    st->set_count_status(diag, true);
                                    if (st->detail) alg_widget_set_text(st->detail, diag.c_str());
                                    log_out(*st->app, ALG_CONSOLE_WARN, diag);
                                    return;
                                }
                            }
                            const std::string rm_stem = st->entries[real].stem;
                            const std::string rm_name = st->model.all_items[real].col1;
                            st->removed_stems.insert(rm_stem);
                            st->rebuild_entries(/*preserve_checks=*/true);
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "已从当前配置列表移除支持库：" + rm_name + "（未删除磁盘文件，点击「刷新」可恢复显示）");
                        }
                    }
                }
            } else if (std::strcmp(cmd, "probe_lib") == 0 && st->model.list && st->app) {
                const int32_t vis = algui_list_view_selected(st->model.list);
                if (vis >= 0 && vis < static_cast<int32_t>(st->model.visible_idx.size())) {
                    const size_t real = static_cast<size_t>(st->model.visible_idx[static_cast<size_t>(vis)]);
                    if (real < st->entries.size()) {
                        if (st->entries[real].is_core) return;
                        if (st->entries[real].is_com) {
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "COM 包装支持库 [" + st->entries[real].file_name + "] 仅展示，不进入 .fne 沙盒探测");
                        } else if (st->entries[real].scanned_idx < st->app->fne_host.scanned_libraries().size()) {
                            const size_t sidx = st->entries[real].scanned_idx;
                            auto run_probe = [st, alive = st->alive, real, sidx]() {
                                if (!alive || !*alive || !st->app) return;
                                if (real >= st->entries.size() || sidx >= st->app->fne_host.scanned_libraries().size()) return;
                                std::string err;
                                const bool ok = probe_scanned_library_and_cache(*st->app, sidx, err);
                                const auto& updated = st->app->fne_host.scanned_libraries()[sidx];
                                st->fill_item_from_summary(
                                    updated, st->entries[real], st->model.all_items[real].checked,
                                    st->model.all_items[real]);
                                st->apply_current_filter(st->entries[real].stem);
                                log_out(*st->app, ok ? ALG_CONSOLE_INFO : ALG_CONSOLE_WARN,
                                        ok ? ("已在独立沙盒探测并缓存支持库: " + updated.name + " [" + updated.file_name + "]")
                                           : ("探测支持库失败 [" + updated.file_name + "]: " + err));
                            };
                            auto untrusted = collect_untrusted_selected_libraries(*st->app, {st->entries[real].stem});
                            if (!untrusted.empty()) {
                                ensure_libraries_trusted(
                                    *st->app, "安全信任确认 — 探测未认证支持库", std::move(untrusted),
                                    /*allow_safe_view=*/false,
                                    [run_probe](int decision) {
                                        if (decision == 2) run_probe();
                                    },
                                    sess.win);
                            } else {
                                run_probe();
                            }
                        }
                    }
                }
            } else if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (st->app->project_doc.loaded) {
                    std::vector<std::string> blocked_messages;
                    bool any_rechecked = false;
                    for (size_t i = 0; i < st->model.all_items.size() && i < st->entries.size(); ++i) {
                        const auto& meta = st->entries[i];
                        if (meta.is_com || meta.mandatory()) continue;
                        if (st->model.all_items[i].checked) continue;
                        if (meta.project_slot == 0xFFFFFFFFu) continue;
                        const auto hits = core::find_library_usages(
                            st->app->project_doc.raw, st->app->sdk_meta, meta.project_slot, 64u);
                        if (!hits.empty()) {
                            st->model.all_items[i].checked = true;
                            any_rechecked = true;
                            const std::string& lib_disp = !meta.display_name.empty()
                                ? meta.display_name : meta.stem;
                            blocked_messages.push_back(core::format_uncheck_blocked_message(lib_disp, hits));
                        }
                    }
                    if (any_rechecked) {
                        if (st->model.list) {
                            algui_list_view_notify(
                                st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                        }
                        st->set_count_status(blocked_messages.front(), true);
                        if (st->detail) {
                            std::string full_diag;
                            for (size_t bi = 0; bi < blocked_messages.size(); ++bi) {
                                if (bi > 0u) full_diag += "\n";
                                full_diag += blocked_messages[bi];
                            }
                            alg_widget_set_text(st->detail, full_diag.c_str());
                        }
                        for (const auto& bm : blocked_messages) {
                            log_out(*st->app, ALG_CONSOLE_WARN, bm);
                        }
                        return;
                    }
                }
                std::vector<std::string> selected_stems;
                for (size_t i = 0; i < st->model.all_items.size() && i < st->entries.size(); ++i) {
                    if (st->entries[i].is_com) continue;
                    if (st->app->safe_view_only && st->entries[i].from_project_dir) continue;
                    if (st->model.all_items[i].checked || st->entries[i].mandatory()) {
                        selected_stems.push_back(st->entries[i].stem);
                    }
                }
                auto apply_and_close = [st, alive = st->alive, sess_ptr = &sess, selected_stems]() {
                    if (!alive || !*alive || !st->app) return;
                    std::string summary;
                    const bool applied = apply_support_library_selection(
                        *st->app, selected_stems, /*persist_settings=*/true, /*sync_project=*/true, &summary,
                        /*persist_cache=*/true);
                    if (!summary.empty()) {
                        log_out(*st->app, applied ? ALG_CONSOLE_INFO : ALG_CONSOLE_ERROR, summary);
                        if (!applied) {
                            st->set_count_status(summary, true);
                            if (st->detail) alg_widget_set_text(st->detail, summary.c_str());
                        }
                    }
                    if (applied) sess_ptr->request_close();
                };
                auto untrusted = collect_untrusted_selected_libraries(*st->app, selected_stems);
                if (!untrusted.empty()) {
                    ensure_libraries_trusted(
                        *st->app, "安全信任确认 — 启用未认证支持库", std::move(untrusted),
                        /*allow_safe_view=*/false,
                        [apply_and_close](int decision) {
                            if (decision == 2) apply_and_close();
                        },
                        sess.win);
                } else {
                    apply_and_close();
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30773：整体搜寻对话框（扫描整个工程的程序集/表格/窗体组件并输出到「查找符号结果」支持双击跳转）
std::unique_ptr<DialogSession> open_global_search_dialog(IdeApp& app, bool show,
                                                         bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "global_search", "整体搜寻", 472, 294, false,
        [&app](DialogSession& sess) {
            if (auto cmb = sess.find("gs_query")) {
                const std::string seed = suggest_find_seed_text(app);
                for (const auto& q : app.recent_search_queries) {
                    if (!q.empty()) algui_combo_box_add_item(cmb, q.c_str());
                }
                if (!seed.empty()) algui_combo_box_set_text(cmb, seed.c_str());
                alg_widget_set_focus(cmb);
            }
            if (auto chk = sess.find("gs_case")) {
                algui_check_box_set_checked(chk, (app.last_find_flags & ALG_FR_MATCHCASE) ? 1 : 0);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                char qbuf[256]{};
                if (auto cmb = sess.find("gs_query")) algui_combo_box_text(cmb, qbuf, sizeof(qbuf));
                const std::string query = qbuf;
                const int32_t scope = sess.find("gs_scope") ? algui_combo_box_selected(sess.find("gs_scope")) : 0;
                const bool match_case =
                    sess.find("gs_case") && algui_check_box_is_checked(sess.find("gs_case")) != 0;
                const bool auto_expand =
                    !sess.find("gs_expand") || algui_check_box_is_checked(sess.find("gs_expand")) != 0;
                const bool out2 =
                    sess.find("gs_out2") && algui_radio_checked(sess.find("gs_out2")) != 0;
                sess.request_close();
                if (!query.empty()) {
                    (void)run_project_global_search(app, query, std::max(0, scope), match_case, auto_expand, out2);
                }
            } else if (std::strcmp(cmd, "open_replace") == 0) {
                char qbuf[256]{};
                if (auto cmb = sess.find("gs_query")) algui_combo_box_text(cmb, qbuf, sizeof(qbuf));
                if (qbuf[0]) app.last_find_query = qbuf;
                sess.request_close();
                defer_ui_task(app, [&app]() { (void)open_global_replace_dialog(app, true); });
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
