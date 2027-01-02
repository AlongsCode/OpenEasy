#include "dialogs_assets_internal.hpp"
#include "dialogs_ide.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

// 统一资源导入、批量导入、预览与持久化管理对话框（DLG 253）

/// DLG 253：统一资源属性（图片/音频/任意二进制文件导入替换、自动预览、名称编辑、磁盘导出与持久化）
std::unique_ptr<DialogSession> open_resource_dialog(IdeApp& app, bool show,
                                                    bool* out_zero_diag,
                                                    uint32_t edit_res_id,
                                                    bool start_batch) {
    if (is_debug_readonly(app)) return {};
    struct State {
        struct PendingDelete {
            uint32_t                 res_id = 0;
            std::string              name;
        };
        struct EmptyTarget {
            bool                     active = false;
            uint32_t                 res_id = 0;
            edk::ids::ResourceKind   res_kind = edk::ids::ResourceKind::Picture;
            std::string              name;
            std::string              remark;
            bool                     is_public = false;
        };
        struct Item {
            bool                     existing = false;
            uint32_t                 res_id = 0;
            edk::ids::ResourceKind   res_kind = edk::ids::ResourceKind::Picture;
            core::BatchResourceKind  kind = core::BatchResourceKind::BinaryConstant;
            std::string              name;
            std::string              source_path;
            std::string              remark;
            bool                     is_public = false;
            uint64_t                 size_bytes = 0;
            bool                     checked = true;
            bool                     duplicate = false;
            bool                     loaded = false;
            std::vector<uint8_t>     bytes;
        };

        IdeApp*                    app = nullptr;
        EmptyTarget                empty_target;
        std::vector<Item>          items;
        std::vector<PendingDelete> pending_deletes;
        std::vector<std::string>   pending_sources;
        std::vector<std::string>   excluded_sources;
        CheckedListModel           model;
        int32_t                    selected = -1;
        bool                       suppress_select = false;
        alg_widget                 lv = 0;
        alg_widget                 cell_tip = 0;
        alg_widget                 ed_name = 0;
        alg_widget                 preview = 0;
        alg_widget                 lb_type = 0;
        alg_widget                 lb_bytes = 0;
        alg_widget                 lb_dim = 0;
        alg_widget                 summary = 0;
        alg_widget                 confirm = 0;
        alg_widget                 prefix_edit = 0;
        alg_widget                 recursive_chk = 0;
        alg_image                  owned_img = 0;
        std::shared_ptr<bool>      alive = std::make_shared<bool>(true);

        static bool is_audio_format(const char* fmt) noexcept { return dialogs_assets_detail::is_audio_format(fmt); }
        static bool is_image_format(const char* fmt) noexcept { return dialogs_assets_detail::is_image_format(fmt); }
        static const char* kind_label(core::BatchResourceKind k) { return dialogs_assets_detail::batch_resource_kind_label(k); }
        static std::string size_human(uint64_t bytes) { return dialogs_assets_detail::format_resource_size_human(bytes); }
        static bool is_excluded(const std::vector<std::string>& v, const std::string& p) {
            return std::find(v.begin(), v.end(), p) != v.end();
        }
        static bool is_empty_binary_payload(const std::vector<uint8_t>& b) { return dialogs_assets_detail::is_empty_binary_payload(b); }
        int32_t existing_index() const {
            for (size_t i = 0; i < items.size(); ++i) if (items[i].existing) return static_cast<int32_t>(i);
            return -1;
        }
        int32_t pending_count() const {
            int32_t n = 0;
            for (const auto& it : items) if (!it.existing) ++n;
            return n;
        }
        int32_t checked_pending_count() const {
            int32_t n = 0;
            for (const auto& it : items) if (!it.existing && it.checked) ++n;
            return n;
        }
        bool ensure_loaded(Item& it) {
            if (it.loaded) return true;
            if (it.source_path.empty()) { it.loaded = true; return true; }
            std::vector<uint8_t> bytes;
            std::string err;
            if (!detail::read_binary_res_file(it.source_path, bytes, err)) {
                if (app) log_out(*app, ALG_CONSOLE_WARN, "读取资源文件失败: " + err);
                it.loaded = true;
                return false;
            }
            it.bytes = std::move(bytes);
            it.size_bytes = it.bytes.size();
            it.loaded = true;
            return true;
        }
        void sync_checks_from_model() {
            if (model.all_items.size() != items.size()) return;
            for (size_t i = 0; i < items.size(); ++i) items[i].checked = model.all_items[i].checked;
        }
        void refresh_model_rows() {
            model.all_items.clear();
            model.all_items.reserve(items.size());
            for (const auto& it : items) {
                CheckedListItem row;
                row.checked = it.checked;
                row.col1 = it.name;
                row.col2 = kind_label(it.kind);
                row.col3 = it.size_bytes > 0 ? size_human(it.size_bytes) : std::string("-");
                row.col4 = it.existing
                               ? (it.bytes.empty() ? std::string("当前资源（空，待导入）")
                                                   : std::string("当前资源（已有）"))
                               : it.source_path;
                model.all_items.push_back(std::move(row));
            }
            model.rebuild_filter("");
        }
        void update_footer() {
            const int32_t np = pending_count();
            const int32_t ex = existing_index();
            const int32_t nd = static_cast<int32_t>(pending_deletes.size());
            const int32_t checked_n = checked_pending_count();
            if (summary) {
                std::string s;
                if (nd > 0 && np == 0 && ex < 0) {
                    s = "待删除资源 " + std::to_string(nd) + " 项（点击「删除并关闭」生效）";
                } else if (nd > 0) {
                    s = "待删除 " + std::to_string(nd) + " 项" +
                        (np > 0 ? ("；待导入 " + std::to_string(np) + " 项（已勾选 " +
                                  std::to_string(checked_n) + " 项）") : std::string());
                } else if (np > 0 && ex >= 0) {
                    const bool ex_empty = items[static_cast<size_t>(ex)].bytes.empty();
                    s = std::string(ex_empty ? "当前资源（空，待导入）" : "当前资源 1 项") +
                        " + 待导入 " + std::to_string(np) + " 项（已勾选 " +
                        std::to_string(checked_n) + " 项）";
                } else if (np > 0) {
                    s = std::string(empty_target.active
                                        ? ("新建资源「" + empty_target.name + "」（空） + 待导入 ")
                                        : std::string("待导入 ")) +
                        std::to_string(np) + " 项（已勾选 " + std::to_string(checked_n) +
                        " 项）" + (empty_target.active ? "；首个文件将写入该资源" : "");
                } else if (ex >= 0) {
                    const bool ex_empty = items[static_cast<size_t>(ex)].bytes.empty();
                    s = ex_empty
                            ? std::string("当前资源为空（待导入）；可选择文件导入或按 Del 移除")
                            : std::string("当前资源：选中后可双击导入/替换、导出、清空或设置图片组");
                } else if (empty_target.active) {
                    s = "新建资源「" + empty_target.name + "」尚未导入内容；点击「添加文件（可多选）」或「选择文件夹」开始";
                } else {
                    s = "点击「添加文件（可多选）」或「选择文件夹」开始；选 1 个=插入，选多个=批量导入";
                }
                alg_widget_set_text(summary, s.c_str());
            }
            if (confirm) {
                std::string label;
                if (nd > 0 && np == 0 && ex < 0) label = "删除并关闭(&A)";
                else if (nd > 0 && np == 0) label = "保存更改(&A)";
                else if (nd > 0 && np > 0) label = "删除并导入 " + std::to_string(checked_n) + " 项(&A)";
                else if (np == 0 && ex >= 0) label = "保存(&A)";
                else if (np == 1 && ex < 0) label = "插入资源(&A)";
                else if (np == 1 && ex >= 0) label = "保存并插入(&A)";
                else if (np > 1) label = "批量导入 " + std::to_string(checked_n) + " 项(&A)";
                else if (ex >= 0) label = "保存(&A)";
                else label = "插入(&A)";
                alg_widget_set_text(confirm, label.c_str());
            }
        }
        void remove_selected_item() {
            if (selected < 0 || selected >= static_cast<int32_t>(items.size())) return;
            Item& it = items[static_cast<size_t>(selected)];
            if (it.existing) {
                if (it.res_id != 0u) pending_deletes.push_back(PendingDelete{it.res_id, it.name});
                const int32_t old = selected;
                items.erase(items.begin() + old);
                const int32_t next = items.empty() ? -1 : (old < static_cast<int32_t>(items.size()) ? old
                                                                                                     : static_cast<int32_t>(items.size()) - 1);
                selected = next;
                refresh_model_rows();
                select_item(next);
            } else {
                if (!it.source_path.empty()) excluded_sources.push_back(it.source_path);
                rebuild_pending();
            }
        }
        void clear_preview() {
            if (preview) algui_image_view_set(preview, 0);
            if (owned_img) { alg_image_destroy(owned_img); owned_img = 0; }
        }
        void refresh_preview() {
            clear_preview();
            if (selected < 0 || selected >= static_cast<int32_t>(items.size())) {
                if (lb_type) alg_widget_set_text(lb_type, "当前类型：-");
                if (lb_bytes) alg_widget_set_text(lb_bytes, "数据尺寸：0 字节");
                if (lb_dim) alg_widget_set_text(lb_dim, "附加信息：-");
                return;
            }
            Item& it = items[static_cast<size_t>(selected)];
            if (ed_name) alg_widget_set_text(ed_name, it.name.c_str());
            const bool binary_like = (it.kind == core::BatchResourceKind::Picture ||
                                      it.kind == core::BatchResourceKind::Sound);
            if (binary_like) (void)ensure_loaded(it);
            const uint8_t* data = it.bytes.empty() ? nullptr : it.bytes.data();
            const size_t sz = it.bytes.size();
            const char* fmt = data ? core::detect_binary_resource_format(
                                         data, sz,
                                         it.kind == core::BatchResourceKind::Sound
                                             ? edk::ids::ResourceKind::Sound
                                             : edk::ids::ResourceKind::Picture)
                                   : nullptr;
            std::string tline = "当前类型：";
            tline += kind_label(it.kind);
            if (fmt) { tline += " · "; tline += fmt; }
            if (lb_type) alg_widget_set_text(lb_type, tline.c_str());
            const uint64_t shown_size = !it.bytes.empty() ? static_cast<uint64_t>(sz) : it.size_bytes;
            const std::string bline = "数据尺寸：" + size_human(shown_size);
            if (lb_bytes) alg_widget_set_text(lb_bytes, bline.c_str());
            std::string dline = "附加信息：-";
            if (data && sz > 0) {
                constexpr size_t kMaxPreviewImageBytes = 32u * 1024u * 1024u;
                if (is_image_format(fmt) && sz <= kMaxPreviewImageBytes) {
                    alg_image img = alg_image_load_memory(app->engine, data, sz);
                    if (img) {
                        owned_img = img;
                        if (preview) algui_image_view_set(preview, img);
                        const alg_size asz = alg_image_size(img);
                        dline = "附加信息：" + std::to_string(static_cast<int>(asz.w)) + " × " +
                                std::to_string(static_cast<int>(asz.h)) + " px";
                    } else {
                        dline = "附加信息：图片解码失败";
                    }
                } else if (is_image_format(fmt)) {
                    dline = "附加信息：图片较大，已跳过预览";
                } else {
                    const core::WavHeaderInfo wav = core::parse_wav_header_info(data, sz);
                    if (wav.valid) {
                        char buf[96]{};
                        if (wav.duration_sec > 0.0) {
                            std::snprintf(buf, sizeof(buf), "附加信息：%.1fkHz %uch %.1fs",
                                          static_cast<double>(wav.sample_rate) / 1000.0,
                                          static_cast<unsigned>(wav.channels), wav.duration_sec);
                        } else {
                            std::snprintf(buf, sizeof(buf), "附加信息：%.1fkHz %uch",
                                          static_cast<double>(wav.sample_rate) / 1000.0,
                                          static_cast<unsigned>(wav.channels));
                        }
                        dline = buf;
                    } else if (is_audio_format(fmt)) {
                        dline = "附加信息：音频资源 (字节集)";
                    } else {
                        dline = "附加信息：二进制字节集";
                    }
                }
            } else if (it.kind == core::BatchResourceKind::TextConstant) {
                dline = "附加信息：文本常量（导入后写入常量表）";
            } else if (it.kind == core::BatchResourceKind::BinaryConstant) {
                dline = "附加信息：未识别的二进制文件（默认跳过，不会导入）";
            }
            if (lb_dim) alg_widget_set_text(lb_dim, dline.c_str());
        }
        void select_item(int32_t idx) {
            if (idx < 0 || idx >= static_cast<int32_t>(items.size())) idx = items.empty() ? -1 : 0;
            selected = idx;
            refresh_preview();
            update_footer();
            if (lv && selected >= 0) {
                suppress_select = true;
                algui_list_view_set_selected(lv, selected);
                suppress_select = false;
            }
        }
        void rebuild_pending() {
            if (!app) return;
            Item existing_item;
            const int32_t ex = existing_index();
            if (ex >= 0) existing_item = items[static_cast<size_t>(ex)];
            std::vector<std::string> clean_sources;
            for (const auto& sp : pending_sources) {
                if (!is_excluded(excluded_sources, sp)) clean_sources.push_back(sp);
            }
            const std::string prefix = prefix_edit ? alg_widget_get_text(prefix_edit) : "";
            const bool rec = recursive_chk && algui_check_box_is_checked(recursive_chk) != 0;
            const auto plan = core::plan_batch_resource_import(app->project_doc.raw, clean_sources, prefix, rec);
            // 导入阶段不限制/不跳过同内容文件，导入后在资源页统一检测并标记
            std::vector<Item> next;
            if (ex >= 0) next.push_back(existing_item);
            for (const auto& p : plan) {
                if (is_excluded(excluded_sources, p.source_path_utf8)) continue;
                Item it;
                it.existing = false;
                it.kind = p.kind;
                it.name = p.resource_name;
                it.source_path = p.source_path_utf8;
                it.size_bytes = p.size_bytes;
                it.checked = p.selected;
                it.loaded = false;
                next.push_back(std::move(it));
            }
            items = std::move(next);
            refresh_model_rows();
            int32_t next_sel = selected;
            if (ex >= 0 && items.size() > 1) next_sel = static_cast<int32_t>(items.size()) - 1;
            else if (!items.empty()) next_sel = static_cast<int32_t>(items.size()) - 1;
            select_item(next_sel);
        }
        void add_paths(const std::vector<std::string>& paths) {
            if (!app || paths.empty()) return;
            // 单个文件且当前选中已有资源：按原「导入文件」语义替换该资源内容（保留资源名/类型/ID）
            if (paths.size() == 1 && selected >= 0 && selected < static_cast<int32_t>(items.size()) &&
                items[static_cast<size_t>(selected)].existing) {
                Item& it = items[static_cast<size_t>(selected)];
                std::vector<uint8_t> bytes;
                std::string err;
                if (!detail::read_binary_res_file(paths.front(), bytes, err)) {
                    log_out(*app, ALG_CONSOLE_ERROR, "导入资源失败: " + err);
                    show_ide_toast(*app, "导入资源失败: " + err, 2);
                    return;
                }
                if (bytes.empty()) {
                    log_out(*app, ALG_CONSOLE_WARN, "所选资源文件为空，未导入: " + paths.front());
                    return;
                }
                it.bytes = std::move(bytes);
                it.size_bytes = it.bytes.size();
                it.loaded = true;
                it.source_path = paths.front();
                it.remark = "批量导入：" + paths.front();
                refresh_model_rows();
                select_item(selected);
                log_out(*app, ALG_CONSOLE_INFO, "已加载资源 (" + std::to_string(it.size_bytes) +
                                                 " 字节): " + paths.front());
                return;
            }
            bool changed = false;
            for (const auto& p : paths) {
                if (p.empty()) continue;
                if (std::find(pending_sources.begin(), pending_sources.end(), p) == pending_sources.end()) {
                    pending_sources.push_back(p);
                    changed = true;
                }
                excluded_sources.erase(std::remove(excluded_sources.begin(), excluded_sources.end(), p),
                                       excluded_sources.end());
            }
            if (changed || !items.empty()) rebuild_pending();
        }
        bool save_existing() {
            const int32_t ex = existing_index();
            if (ex < 0) return true;
            Item& it = items[static_cast<size_t>(ex)];
            if (!app || !ensure_project_doc_ready(*app)) {
                log_out(*app, ALG_CONSOLE_ERROR, "当前工程尚未就绪，无法保存资源");
                return false;
            }
            if (selected == ex && ed_name) {
                const std::string custom = alg_widget_get_text(ed_name);
                if (!custom.empty()) it.name = custom;
            }
            if (it.bytes.empty()) {
                if (it.res_id != 0u) {
                    std::string err;
                    if (!core::delete_binary_resource(app->project_doc.raw, it.res_id, err)) {
                        log_out(*app, ALG_CONSOLE_ERROR, "删除资源失败: " + err);
                        return false;
                    }
                    app->project_doc.dirty = true;
                    populate_program_tree(*app);
                    reload_open_resources_tab(*app);
                    const std::string msg = "已删除资源: " + it.name;
                    log_out(*app, ALG_CONSOLE_INFO, msg);
                    sync_status_and_title(*app, msg.c_str());
                }
                return true;
            }
            core::BinaryResourceItem item;
            item.id = it.res_id;
            item.kind = it.res_kind;
            item.name = it.name.empty() ? detail::generate_unique_res_name(
                                              app->project_doc.raw, it.res_kind, "资源")
                                        : it.name;
            item.remark = it.remark;
            item.is_public = it.is_public;
            const size_t saved_bytes = it.bytes.size();
            item.data = it.bytes;
            uint32_t saved_id = 0u;
            std::string err;
            if (!core::upsert_binary_resource(app->project_doc.raw, item, saved_id, err)) {
                log_out(*app, ALG_CONSOLE_ERROR, "保存资源失败: " + err);
                show_ide_toast(*app, "保存资源失败: " + err, 2);
                return false;
            }
            it.res_id = saved_id;
            it.name = item.name;
            app->project_doc.dirty = true;
            populate_program_tree(*app);
            reload_open_resources_tab(*app);
            const std::string msg = "已保存资源「" + item.name + "」(" +
                                    std::to_string(saved_bytes) + " 字节)";
            log_out(*app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(*app, msg.c_str());
            return true;
        }
        bool commit_all() {
            if (!app) return false;
            if (selected >= 0 && selected < static_cast<int32_t>(items.size()) && ed_name) {
                const std::string custom = alg_widget_get_text(ed_name);
                if (!custom.empty()) items[static_cast<size_t>(selected)].name = custom;
            }
            sync_checks_from_model();
            if (!ensure_project_doc_ready(*app)) {
                log_out(*app, ALG_CONSOLE_ERROR, "当前工程尚未就绪，无法保存资源");
                return false;
            }
            const int32_t ex = existing_index();
            bool did_action = false;
            if (ex >= 0) {
                if (!save_existing()) return false;
                did_action = true;
            }
            if (empty_target.active) {
                bool has_pending = false;
                for (const auto& it : items) {
                    if (!it.existing && it.checked && !it.source_path.empty()) { has_pending = true; break; }
                }
                if (has_pending && empty_target.res_id != 0u) {
                    std::string err;
                    if (!core::delete_binary_resource(app->project_doc.raw, empty_target.res_id, err)) {
                        log_out(*app, ALG_CONSOLE_ERROR, "移除空占位资源失败: " + err);
                        show_ide_toast(*app, "移除空占位资源失败: " + err, 2);
                        return false;
                    }
                    log_out(*app, ALG_CONSOLE_INFO, "已移除空占位资源「" + empty_target.name + "」");
                    app->project_doc.dirty = true;
                    populate_program_tree(*app);
                    reload_open_resources_tab(*app);
                    did_action = true;
                }
                empty_target.active = false;
            }
            std::vector<core::BatchResourcePlanItem> plan;
            for (size_t i = 0; i < items.size(); ++i) {
                const auto& it = items[i];
                if (it.existing || !it.checked || it.source_path.empty()) continue;
                core::BatchResourcePlanItem p;
                p.source_path_utf8 = it.source_path;
                p.resource_name = it.name;
                p.kind = it.kind;
                p.size_bytes = it.size_bytes;
                p.selected = true;
                plan.push_back(std::move(p));
            }
            if (!plan.empty()) {
                core::BatchResourceImportSummary sum;
                const bool any = core::execute_batch_resource_import(app->project_doc.raw, plan, sum);
                if (!any) {
                    log_out(*app, ALG_CONSOLE_WARN, "没有可导入的有效资源文件");
                    show_ide_toast(*app, "没有可导入的有效资源文件", 2);
                    return false;
                }
                app->project_doc.dirty = true;
                populate_program_tree(*app);
                reload_open_constants_tab(*app);
                reload_open_resources_tab(*app);
                const int32_t total_added = sum.pictures_added + sum.sounds_added + sum.constants_added;
                const std::string msg = "导入成功：资源 " + std::to_string(total_added) + " 项";
                log_out(*app, ALG_CONSOLE_INFO, msg);
                sync_status_and_title(*app, msg.c_str());
                show_ide_toast(*app, msg);
                did_action = true;
            }
            if (!pending_deletes.empty()) {
                int32_t deleted = 0;
                for (const auto& pd : pending_deletes) {
                    if (pd.res_id == 0u) continue;
                    std::string err;
                    if (!core::delete_binary_resource(app->project_doc.raw, pd.res_id, err)) {
                        log_out(*app, ALG_CONSOLE_ERROR, "删除资源失败: " + err);
                        show_ide_toast(*app, "删除资源失败: " + err, 2);
                        return false;
                    }
                    ++deleted;
                }
                pending_deletes.clear();
                app->project_doc.dirty = true;
                populate_program_tree(*app);
                reload_open_constants_tab(*app);
                reload_open_resources_tab(*app);
                const std::string msg = "已删除资源 " + std::to_string(deleted) + " 项";
                log_out(*app, ALG_CONSOLE_INFO, msg);
                sync_status_and_title(*app, msg.c_str());
                show_ide_toast(*app, msg);
                did_action = true;
            }
            if (did_action) return true;
            log_out(*app, ALG_CONSOLE_WARN, "请先添加至少一个资源文件");
            show_ide_toast(*app, "请先添加至少一个资源文件", 2);
            return false;
        }
    };

    auto* st = new State();
    st->app = &app;
    if (edit_res_id != 0u) {
        const auto all_res = core::list_all_binary_resources(app.project_doc.raw);
        for (const auto& item : all_res) {
            if (item.id == edit_res_id) {
                State::Item it;
                it.existing = true;
                it.res_id = item.id;
                it.res_kind = item.kind;
                it.kind = (item.kind == edk::ids::ResourceKind::Sound)
                              ? core::BatchResourceKind::Sound
                              : core::BatchResourceKind::Picture;
                it.name = item.name;
                it.remark = item.remark;
                it.is_public = item.is_public;
                if (State::is_empty_binary_payload(item.data)) {
                    st->empty_target.active = true;
                    st->empty_target.res_id = item.id;
                    st->empty_target.res_kind = item.kind;
                    st->empty_target.name = item.name;
                    st->empty_target.remark = item.remark;
                    st->empty_target.is_public = item.is_public;
                    break;
                }
                it.bytes = item.data;
                it.size_bytes = item.data.size();
                it.loaded = true;
                st->items.push_back(std::move(it));
                break;
            }
        }
    }

    const std::string dlg_title = (!st->items.empty() && st->items.front().existing &&
                                   !st->items.front().name.empty())
                                      ? ("导入资源 - " + st->items.front().name)
                                      : (st->empty_target.active && !st->empty_target.name.empty()
                                             ? ("导入资源 - " + st->empty_target.name)
                                             : std::string("导入资源"));

    return open_json_dialog(
        app.engine, app.window, "resource_dialog", dlg_title.c_str(), 840, 560, true,
        [st, start_batch](DialogSession& sess) {
            st->lv = sess.find("rd_list");
            st->ed_name = sess.find("rd_name");
            st->preview = sess.find("rd_preview");
            st->lb_type = sess.find("rd_type");
            st->lb_bytes = sess.find("rd_bytes");
            st->lb_dim = sess.find("rd_dim");
            st->summary = sess.find("rd_summary");
            st->confirm = sess.find("rd_confirm");
            st->prefix_edit = sess.find("br_prefix");
            if (st->prefix_edit) alg_widget_set_text(st->prefix_edit, "资源_");
            st->recursive_chk = sess.find("br_recursive");
            st->model.on_changed = [st]() {
                st->sync_checks_from_model();
                st->update_footer();
            };
            if (st->lv) {
                alg_list_column cols[5]{
                    {"选", 44.0f, 40.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"资源名", 164.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"类型", 88.0f, 70.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"来源", 220.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(st->lv, cols, 5);
                st->cell_tip = algui_cell_tip_create(alg_window_root(sess.win));
                if (st->cell_tip) algui_list_view_set_cell_tip(st->lv, st->cell_tip);
                algui_list_view_on_select(
                    st->lv,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || s->suppress_select) return;
                        int32_t idx = row;
                        if (row >= 0 && row < static_cast<int32_t>(s->model.visible_idx.size())) {
                            idx = s->model.visible_idx[static_cast<size_t>(row)];
                        }
                        if (idx >= 0 && idx < static_cast<int32_t>(s->items.size())) {
                            s->selected = idx;
                            s->refresh_preview();
                            s->update_footer();
                        }
                    },
                    st);
                algui_list_view_on_activate(
                    st->lv,
                    [](alg_widget lv, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s) return;
                        int32_t idx = row;
                        if (row >= 0 && row < static_cast<int32_t>(s->model.visible_idx.size())) {
                            idx = s->model.visible_idx[static_cast<size_t>(row)];
                        }
                        if (idx < 0 || idx >= static_cast<int32_t>(s->model.all_items.size())) return;
                        s->model.all_items[static_cast<size_t>(idx)].checked =
                            !s->model.all_items[static_cast<size_t>(idx)].checked;
                        s->sync_checks_from_model();
                        if (lv) algui_list_view_notify(lv, 0, static_cast<int32_t>(s->model.visible_idx.size()));
                        s->update_footer();
                    },
                    st);
                alg_widget_on_key(
                    st->lv,
                    [](alg_widget, int32_t key, int32_t shift, int32_t ctrl, int32_t alt, void* u) -> int32_t {
                        auto* s = static_cast<State*>(u);
                        if (!s) return 0;
                        if (key == ALG_KEY_DELETE && shift == 0 && ctrl == 0 && alt == 0) {
                            s->remove_selected_item();
                            return 1;
                        }
                        return 0;
                    },
                    st);
            }
            if (!st->items.empty()) {
                st->refresh_model_rows();
                st->select_item(0);
            } else {
                st->update_footer();
                if (start_batch && st->lv) {
                    // 保持空白列表，等待用户点击「添加文件（可多选）」
                }
            }
            sess.cleanup = [st] {
                *st->alive = false;
                st->model.unbind();
                if (st->cell_tip) algui_cell_tip_hide(st->cell_tip);
                if (st->preview) algui_image_view_set(st->preview, 0);
                if (st->owned_img) alg_image_destroy(st->owned_img);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            static constexpr const char* kAllResFilter =
                "所有文件 (*.*)|*.*"
                "|图片文件 (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.ico;*.webp)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.ico;*.webp"
                "|音频文件 (*.wav;*.mp3;*.mid;*.midi;*.ogg;*.flac)|*.wav;*.mp3;*.mid;*.midi;*.ogg;*.flac";
            if (!cmd) return;
            if (std::strcmp(cmd, "pick_file") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog_multi(
                    *st->app, ALGUI_FILE_DLG_OPEN, "添加资源文件（可多选）", kAllResFilter,
                    [st, alive](const std::vector<std::string>& paths) {
                        if (!alive || !*alive || paths.empty()) return;
                        st->add_paths(paths);
                    },
                    true, sess.win, nullptr, nullptr);
            } else if (std::strcmp(cmd, "pick_dir") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_FOLDER, "选择要导入的资源文件夹", nullptr,
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || p.empty()) return;
                        if (std::find(st->pending_sources.begin(), st->pending_sources.end(), p) ==
                            st->pending_sources.end()) {
                            st->pending_sources.push_back(p);
                        }
                        st->rebuild_pending();
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "rescan") == 0) {
                st->rebuild_pending();
            } else if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (auto& row : st->model.all_items) row.checked = on;
                st->sync_checks_from_model();
                if (st->lv) algui_list_view_notify(st->lv, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                st->update_footer();
            } else if (std::strcmp(cmd, "remove_item") == 0 || std::strcmp(cmd, "clear_img") == 0) {
                st->remove_selected_item();
            } else if (std::strcmp(cmd, "open_group") == 0 && st->app) {
                open_image_group_dialog(*st->app, true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "play") == 0 && st->app) {
                if (st->selected < 0 || st->selected >= static_cast<int32_t>(st->items.size())) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前没有可演播的声音资源，请先导入音频文件");
                    return;
                }
                State::Item& it = st->items[static_cast<size_t>(st->selected)];
                (void)st->ensure_loaded(it);
                const char* fmt = it.bytes.empty() ? nullptr : core::detect_binary_resource_format(
                                                           it.bytes.data(), it.bytes.size(),
                                                           edk::ids::ResourceKind::Sound);
                if (it.bytes.empty() || !State::is_audio_format(fmt)) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前选中项不是可演播的音频资源");
                    return;
                }
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "开始演播声音资源「" + it.name + "」 (" + std::string(fmt ? fmt : "音频") + ", " +
                            std::to_string(it.bytes.size()) + " 字节)");
            } else if (std::strcmp(cmd, "stop") == 0 && st->app) {
                log_out(*st->app, ALG_CONSOLE_INFO, "已停止声音演播");
            } else if (std::strcmp(cmd, "export_img") == 0 && st->app) {
                if (st->selected < 0 || st->selected >= static_cast<int32_t>(st->items.size())) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前没有可导出的资源数据，请先导入文件");
                    return;
                }
                State::Item& it = st->items[static_cast<size_t>(st->selected)];
                (void)st->ensure_loaded(it);
                if (it.bytes.empty()) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前没有可导出的资源数据，请先导入文件");
                    return;
                }
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_SAVE, "输出资源到文件", kAllResFilter,
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || st->selected < 0 ||
                            st->selected >= static_cast<int32_t>(st->items.size())) return;
                        State::Item& cur = st->items[static_cast<size_t>(st->selected)];
                        std::string err;
                        if (detail::write_binary_res_file(p, cur.bytes, err)) {
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "已输出资源 (" + std::to_string(cur.bytes.size()) + " 字节) 到: " + p);
                        } else {
                            log_out(*st->app, ALG_CONSOLE_ERROR, "输出资源失败: " + err);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (st->commit_all()) sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

std::unique_ptr<DialogSession> open_image_res_prop_dialog(IdeApp& app, bool show,
                                                          bool* out_zero_diag,
                                                          uint32_t edit_res_id) {
    return open_resource_dialog(app, show, out_zero_diag, edit_res_id, false);
}

} // namespace easycore_ide
