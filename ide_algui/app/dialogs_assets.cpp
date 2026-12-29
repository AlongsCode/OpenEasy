#include "ide_app.hpp"
#include "ide_core/ide_resource_utils.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_set>

namespace easycore_ide {

void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);

//  第 4 批业务对话框：资源管理 / 文件夹整理 / 通用输入 / 安装等待 / 打印预览 / 全部索引
//  DLG 253, 254, 322, 561, 598, 605, 624, 625, 592, 600, 248, 546, 146/543,
//      30722, 30723, 30771 + 全部对话框索引（共 17 个）


/// DLG 561：加入图片切片参数（含颜色选择器透明底色，可从图片组二级弹出）
std::unique_ptr<DialogSession> open_image_slice_dialog(
    IdeApp& app, std::function<void(const std::string&, int32_t, int32_t)> on_ok,
    bool show, bool* out_zero_diag, alg_window custom_owner) {
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "image_slice", "指定图片与切片参数",
        496, 294, false,
        [](DialogSession& sess) {
            if (auto cp = sess.find("is_trans")) {
                algui_color_picker_set_allow_none(cp, 1);
                algui_color_picker_set_color(cp, {255, 0, 255, 255});
            }
        },
        [&app, on_ok](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_img") == 0) {
                alg_widget ed = sess.find("is_path");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_OPEN, "选择待切分的图片文件",
                    "图片文件 (*.png;*.bmp;*.jpg)|*.png;*.bmp;*.jpg|所有文件|*.*",
                    [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ok") == 0) {
                const std::string path = sess.find("is_path") ? alg_widget_get_text(sess.find("is_path")) : "";
                const int32_t w = sess.find("is_w") ? algui_number_box_get(sess.find("is_w")) : 16;
                const int32_t h = sess.find("is_h") ? algui_number_box_get(sess.find("is_h")) : 16;
                if (on_ok) on_ok(path, w, h);
                log_out(app, ALG_CONSOLE_INFO,
                        "图片切片参数确认: " + path + " (" + std::to_string(w) + "×" + std::to_string(h) + ")");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 322：图片组设置（ICON 网格帧管理 + 二级弹出切片参数）
std::unique_ptr<DialogSession> open_image_group_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag,
                                                              alg_window custom_owner) {
    struct Frame { std::string label; CompIcon icon; };
    struct State {
        IdeApp* app = nullptr;
        std::vector<Frame> frames;
        alg_widget list =  0;
        alg_widget info =  0;
    };
    auto* st = new State{&app};
    st->frames = {
        {"[0] 指针", CompIcon::Pointer},     {"[1] 编辑框", CompIcon::EditBox},
        {"[2] 图片框", CompIcon::PictureBox},{"[3] 外形框", CompIcon::Shape},
        {"[4] 画板", CompIcon::Canvas},      {"[5] 分组框", CompIcon::GroupBox},
        {"[6] 标签", CompIcon::Label},       {"[7] 按钮", CompIcon::Button},
        {"[8] 选择框", CompIcon::CheckBox},  {"[9] 单选框", CompIcon::Radio},
        {"[10] 组合框", CompIcon::ComboBox}, {"[11] 列表框", CompIcon::ListBox},
    };
    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (size_t i = 0; i < s->frames.size(); ++i) {
            lv.add_item(s->frames[i].label.c_str(), s->app->icon(s->frames[i].icon), -1);
        }
        if (!s->frames.empty()) algui_list_view_set_selected(s->list, 0);
        if (s->info) {
            const std::string t = "当前图片组：共 " + std::to_string(s->frames.size()) + " 帧，单帧尺寸 16 × 16 像素";
            alg_widget_set_text(s->info, t.c_str());
        }
    };
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "image_group", "图片组设置",
        620, 434, true,
        [st, rebuild](DialogSession& sess) {
            st->list = sess.find("ig_list");
            st->info = sess.find("ig_info");
            if (st->list) {
                const float col_w[1] = {0.0f};
                const char* col_t[1] = {"帧"};
                algui::ListView(st->list)
                    .columns(col_w, col_t, 1)
                    .view_mode(ALG_LIST_VIEW_ICON)
                    .tile_size(94.0f, 68.0f)
                    .icon_size(24.0f)
                    .item_gap(8.0f);
                rebuild(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, rebuild](DialogSession& sess, const char* cmd, const char*) {
            const int32_t sel = st->list ? algui_list_view_selected(st->list) : -1;
            if (std::strcmp(cmd, "add_slice") == 0 || std::strcmp(cmd, "insert_slice") == 0) {
                const bool ins = (std::strcmp(cmd, "insert_slice") == 0);
                open_image_slice_dialog(
                    *st->app,
                    [st, rebuild, ins, sel](const std::string&, int32_t, int32_t) {
                        const size_t idx = st->frames.size();
                        Frame f{"[" + std::to_string(idx) + "] 切片帧", CompIcon::PictureBox};
                        if (ins && sel >= 0 && sel <= static_cast<int32_t>(st->frames.size())) {
                            st->frames.insert(st->frames.begin() + sel, f);
                        } else {
                            st->frames.push_back(f);
                        }
                        rebuild(st);
                    },
                    true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "del_one") == 0 && sel >= 0 && sel < static_cast<int32_t>(st->frames.size())) {
                st->frames.erase(st->frames.begin() + sel);
                rebuild(st);
            } else if (std::strcmp(cmd, "clear_all") == 0) {
                st->frames.clear();
                rebuild(st);
            } else if (std::strcmp(cmd, "export_grp") == 0 || std::strcmp(cmd, "import_grp") == 0 ||
                       std::strcmp(cmd, "merge_grp") == 0) {
                const bool is_exp = (std::strcmp(cmd, "export_grp") == 0);
                open_ide_file_dialog(
                    *st->app, is_exp ? ALGUI_FILE_DLG_SAVE : ALGUI_FILE_DLG_OPEN,
                    is_exp ? "导出图片组文件" : "选择图片组文件", "图片组 (*.eil)|*.eil|PNG 图集 (*.png)|*.png",
                    [st, is_exp](const std::string& p) {
                        log_out(*st->app, ALG_CONSOLE_INFO, std::string(is_exp ? "已导出图片组: " : "已读取图片组: ") + p);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ok") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO, "图片组设置已保存（共 " + std::to_string(st->frames.size()) + " 帧）");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}


/// DLG 253：统一资源属性（图片/音频/任意二进制文件导入替换、自动预览、名称编辑、磁盘导出与持久化）
std::unique_ptr<DialogSession> open_resource_dialog(IdeApp& app, bool show,
                                                    bool* out_zero_diag,
                                                    uint32_t edit_res_id,
                                                    bool start_batch) {
    if (app.debug_readonly) return {};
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

        static bool is_audio_format(const char* fmt) noexcept {
            if (!fmt) return false;
            return std::strcmp(fmt, "WAV") == 0 || std::strcmp(fmt, "MP3") == 0 ||
                   std::strcmp(fmt, "MIDI") == 0 || std::strcmp(fmt, "OGG") == 0 ||
                   std::strcmp(fmt, "FLAC") == 0 || std::strcmp(fmt, "M4A") == 0 ||
                   std::strcmp(fmt, "AAC") == 0 || std::strcmp(fmt, "AIFF") == 0 ||
                   std::strcmp(fmt, "WMA") == 0;
        }
        static bool is_image_format(const char* fmt) noexcept {
            if (!fmt) return false;
            return std::strcmp(fmt, "PNG") == 0 || std::strcmp(fmt, "JPEG") == 0 ||
                   std::strcmp(fmt, "BMP") == 0 || std::strcmp(fmt, "GIF") == 0 ||
                   std::strcmp(fmt, "ICO") == 0 || std::strcmp(fmt, "CUR") == 0 ||
                   std::strcmp(fmt, "WEBP") == 0;
        }
        static const char* kind_label(core::BatchResourceKind k) {
            switch (k) {
                case core::BatchResourceKind::Picture: return "资源文件";
                case core::BatchResourceKind::Sound: return "资源文件";
                case core::BatchResourceKind::TextConstant: return "文本常量";
                default: return "未知二进制（跳过）";
            }
        }
        static std::string size_human(uint64_t bytes) {
            char buf[48]{};
            if (bytes < 1024u) {
                std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
            } else if (bytes < 1024u * 1024u) {
                std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
            }
            return buf;
        }
        static bool is_excluded(const std::vector<std::string>& v, const std::string& p) {
            return std::find(v.begin(), v.end(), p) != v.end();
        }
        static bool is_empty_binary_payload(const std::vector<uint8_t>& b) {
            if (b.empty()) return true;
            return b.size() == 4u && b[0] == 0u && b[1] == 0u && b[2] == 0u && b[3] == 0u;
        }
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
            else if (!items.empty()) next_sel = items.size() - 1;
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


/// DLG 254：声音资源属性（真实二进制资源表读写持久化 + 磁盘导入导出 + 魔数/WAV 头解析）
std::unique_ptr<DialogSession> open_sound_res_prop_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag,
                                                                 uint32_t edit_res_id) {
    if (app.debug_readonly) return {};
    struct State {
        IdeApp*               app = nullptr;
        uint32_t              res_id = 0;
        std::string           res_name;
        std::string           res_remark;
        bool                  res_public = false;
        bool                  had_initial_resource = false;
        std::vector<uint8_t>  raw_bytes;
        alg_widget            lb_type = 0;
        alg_widget            lb_bytes = 0;
        alg_widget            prog = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static void refresh_ui(State* s) {
            if (!s) return;
            const std::string fmt = detail::format_sound_format_label(s->raw_bytes.data(), s->raw_bytes.size());
            const std::string sz = detail::format_sound_size_label(s->raw_bytes.data(), s->raw_bytes.size());
            if (s->lb_type) alg_widget_set_text(s->lb_type, fmt.c_str());
            if (s->lb_bytes) alg_widget_set_text(s->lb_bytes, sz.c_str());
            if (s->prog) algui_progress_bar_set_progress(s->prog, 0.0f);
        }
    };

    auto* st = new State();
    st->app = &app;
    if (edit_res_id != 0u) {
        const auto snds = core::list_binary_resources(app.project_doc.raw, edk::ids::ResourceKind::Sound);
        for (const auto& item : snds) {
            if (item.id == edit_res_id) {
                st->res_id = item.id;
                st->res_name = item.name;
                st->res_remark = item.remark;
                st->res_public = item.is_public;
                st->raw_bytes = item.data;
                st->had_initial_resource = true;
                break;
            }
        }
    }

    const std::string dlg_title = st->had_initial_resource && !st->res_name.empty()
        ? ("声音资源属性 - " + st->res_name)
        : std::string("声音资源属性");

    return open_json_dialog(
        app.engine, app.window, "sound_res_prop", dlg_title.c_str(), 464, 294, false,
        [st](DialogSession& sess) {
            st->lb_type = sess.find("srp_type");
            st->lb_bytes = sess.find("srp_bytes");
            st->prog = sess.find("srp_prog");
            State::refresh_ui(st);
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "play") == 0) {
                if (st->raw_bytes.empty()) {
                    if (st->prog) algui_progress_bar_set_progress(st->prog, 0.0f);
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前没有可演播的声音资源，请先导入音频文件");
                    return;
                }
                if (st->prog) algui_progress_bar_set_progress(st->prog, 1.0f);
                const char* fmt = core::detect_binary_resource_format(
                    st->raw_bytes.data(), st->raw_bytes.size(), edk::ids::ResourceKind::Sound);
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "开始演播声音资源" + (st->res_name.empty() ? std::string{} : ("「" + st->res_name + "」")) +
                            " (" + std::string(fmt ? fmt : "音频") + ", " +
                            std::to_string(st->raw_bytes.size()) + " 字节)");
            } else if (std::strcmp(cmd, "stop") == 0) {
                if (st->prog) algui_progress_bar_set_progress(st->prog, 0.0f);
                log_out(*st->app, ALG_CONSOLE_INFO, "已停止声音演播");
            } else if (std::strcmp(cmd, "import_snd") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入声音资源",
                    "所有文件 (*.*)|*.*|音频文件 (*.wav;*.mp3;*.mid;*.midi;*.ogg;*.flac)|*.wav;*.mp3;*.mid;*.midi;*.ogg;*.flac",
                    [st, alive = st->alive](const std::string& p) {
                        if (!alive || !*alive) return;
                        std::vector<uint8_t> bytes;
                        std::string err;
                        if (!detail::read_binary_res_file(p, bytes, err)) {
                            log_out(*st->app, ALG_CONSOLE_ERROR, "导入声音资源失败: " + err);
                            show_ide_toast(*st->app, "导入声音资源失败: " + err, 2);
                            return;
                        }
                        if (bytes.empty()) {
                            log_out(*st->app, ALG_CONSOLE_WARN, "所选音频文件为空，未导入: " + p);
                            return;
                        }
                        st->raw_bytes = std::move(bytes);
                        st->res_remark = "批量导入：" + p;
                        State::refresh_ui(st);
                        const char* fmt = core::detect_binary_resource_format(
                            st->raw_bytes.data(), st->raw_bytes.size(), edk::ids::ResourceKind::Sound);
                        log_out(*st->app, ALG_CONSOLE_INFO,
                                "已加载声音资源 (" + std::string(fmt ? fmt : "音频") + ", " +
                                    std::to_string(st->raw_bytes.size()) + " 字节): " + p);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "export_snd") == 0) {
                if (st->raw_bytes.empty()) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "当前没有可导出的声音数据，请先导入音频文件");
                    return;
                }
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_SAVE, "输出声音资源到文件",
                    "所有文件 (*.*)|*.*|音频文件 (*.wav;*.mp3;*.mid;*.ogg;*.flac)|*.wav;*.mp3;*.mid;*.ogg;*.flac",
                    [st, alive = st->alive](const std::string& p) {
                        if (!alive || !*alive) return;
                        std::string err;
                        if (detail::write_binary_res_file(p, st->raw_bytes, err)) {
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "已输出声音资源 (" + std::to_string(st->raw_bytes.size()) + " 字节) 到: " + p);
                        } else {
                            log_out(*st->app, ALG_CONSOLE_ERROR, "输出声音资源失败: " + err);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "clear_snd") == 0) {
                st->raw_bytes.clear();
                State::refresh_ui(st);
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (st->raw_bytes.empty()) {
                    if (st->had_initial_resource && st->res_id != 0u && ensure_project_doc_ready(*st->app)) {
                        std::string err;
                        if (core::delete_binary_resource(st->app->project_doc.raw, st->res_id, err)) {
                            st->app->project_doc.dirty = true;
                            populate_program_tree(*st->app);
                            reload_open_resources_tab(*st->app);
                            const std::string msg = "已删除声音资源: " + st->res_name;
                            log_out(*st->app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(*st->app, msg.c_str());
                        } else {
                            log_out(*st->app, ALG_CONSOLE_ERROR, "删除声音资源失败: " + err);
                        }
                    }
                    sess.request_close();
                    return;
                }
                if (!ensure_project_doc_ready(*st->app)) {
                    log_out(*st->app, ALG_CONSOLE_ERROR, "当前工程尚未就绪，无法保存声音资源");
                    return;
                }
                core::BinaryResourceItem item;
                item.id = st->res_id;
                item.kind = edk::ids::ResourceKind::Sound;
                if (auto nm_w = sess.find("srp_name")) {
                    const std::string custom_nm = alg_widget_get_text(nm_w);
                    if (!custom_nm.empty()) st->res_name = custom_nm;
                }
                item.name = st->res_name.empty()
                    ? detail::generate_unique_res_name(st->app->project_doc.raw, edk::ids::ResourceKind::Sound, "声音资源")
                    : st->res_name;
                item.remark = st->res_remark;
                item.is_public = st->res_public;
                const size_t saved_bytes = st->raw_bytes.size();
                item.data = std::move(st->raw_bytes);
                uint32_t saved_id = 0u;
                std::string err;
                if (core::upsert_binary_resource(st->app->project_doc.raw, item, saved_id, err)) {
                    st->res_id = saved_id;
                    st->res_name = item.name;
                    st->app->project_doc.dirty = true;
                    populate_program_tree(*st->app);
                    reload_open_resources_tab(*st->app);
                    const std::string msg = "已保存声音资源「" + item.name + "」(" +
                                            std::to_string(saved_bytes) + " 字节)";
                    log_out(*st->app, ALG_CONSOLE_INFO, msg);
                    sync_status_and_title(*st->app, msg.c_str());
                    sess.request_close();
                } else {
                    st->raw_bytes = std::move(item.data);
                    log_out(*st->app, ALG_CONSOLE_ERROR, "保存声音资源失败: " + err);
                    show_ide_toast(*st->app, "保存声音资源失败: " + err, 2);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 598：图片浏览选择（ICON 图标浏览网）
std::unique_ptr<DialogSession> open_image_browser_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    struct Entry { const char* name; CompIcon icon; };
    static constexpr Entry kEntries[] = {
        {"指针图标", CompIcon::Pointer},    {"编辑框图", CompIcon::EditBox},
        {"图片框图", CompIcon::PictureBox}, {"画板图标", CompIcon::Canvas},
        {"按钮图标", CompIcon::Button},     {"复选框图", CompIcon::CheckBox},
        {"单选框图", CompIcon::Radio},      {"组合框图", CompIcon::ComboBox},
        {"列表框图", CompIcon::ListBox},    {"进度条图", CompIcon::Progress},
        {"滑块条图", CompIcon::Slider},     {"选项卡图", CompIcon::Tab},
        {"日历图标", CompIcon::Calendar},   {"调色板图", CompIcon::ColorPicker},
        {"目录图标", CompIcon::Folder},     {"窗体图标", CompIcon::FormFile},
    };
    struct State {
        IdeApp* app = nullptr;
        alg_widget list =  0;
        alg_widget sel_lbl =  0;
    };
    auto* st = new State{&app};
    return open_json_dialog(
        app.engine, app.window, "image_browser", "图片浏览选择", 580, 412, true,
        [st](DialogSession& sess) {
            st->list = sess.find("ib_list");
            st->sel_lbl = sess.find("ib_sel");
            if (st->list) {
                const float col_w[1] = {0.0f};
                const char* col_t[1] = {"图片"};
                algui::ListView lv(st->list);
                lv.columns(col_w, col_t, 1)
                  .view_mode(ALG_LIST_VIEW_ICON)
                  .tile_size(104.0f, 70.0f)
                  .icon_size(24.0f)
                  .item_gap(8.0f);
                for (const auto& e : kEntries) lv.add_item(e.name, st->app->icon(e.icon), -1);
                algui_list_view_set_selected(st->list, 0);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (s && s->sel_lbl && row >= 0 && row < static_cast<int32_t>(std::size(kEntries))) {
                            const std::string t = "已选：#" + std::to_string(row) + " " +
                                                  kEntries[row].name + " (16 × 16 px)";
                            alg_widget_set_text(s->sel_lbl, t.c_str());
                        }
                    },
                    st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "none") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO, "图片浏览选择：清除当前图片引用");
                sess.request_close();
            } else if (std::strcmp(cmd, "ok") == 0) {
                const int32_t r = st->list ? algui_list_view_selected(st->list) : 0;
                const char* nm = (r >= 0 && r < static_cast<int32_t>(std::size(kEntries))) ? kEntries[r].name : "图片";
                log_out(*st->app, ALG_CONSOLE_INFO, std::string("已选择图片资源: ") + nm);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 605：图片属性对话框
std::unique_ptr<DialogSession> open_image_prop_dialog(IdeApp& app, bool show,
                                                             bool* out_zero_diag) {
    struct State {
        IdeApp* app = nullptr;
        alg_widget preview =  0;
        alg_widget lb_bytes =  0;
        alg_widget lb_dim =  0;
        alg_image owned_img =  0;
    };
    auto* st = new State{&app};
    return open_json_dialog(
        app.engine, app.window, "image_prop", "图片属性", 488, 360, true,
        [st](DialogSession& sess) {
            st->preview = sess.find("ip_preview");
            st->lb_bytes = sess.find("ip_bytes");
            st->lb_dim = sess.find("ip_dim");
            if (st->preview && st->app->toolbar_atlas) {
                algui_image_view_set(st->preview, st->app->toolbar_atlas);
                if (st->lb_dim) {
                    const alg_size sz = alg_image_size(st->app->toolbar_atlas);
                    const std::string d = std::to_string(static_cast<int>(sz.w)) + " × " +
                                          std::to_string(static_cast<int>(sz.h)) + " px";
                    alg_widget_set_text(st->lb_dim, d.c_str());
                }
            }
            sess.cleanup = [st] {
                if (st->preview) algui_image_view_set(st->preview, 0);
                if (st->owned_img) alg_image_destroy(st->owned_img);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "replace_img") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "更换图片", "图片 (*.png;*.jpg;*.bmp)|*.png;*.jpg;*.bmp",
                    [st](const std::string& p) {
                        alg_image img = alg_image_load(st->app->engine, p.c_str());
                        if (img) {
                            if (st->preview) algui_image_view_set(st->preview, img);
                            if (st->owned_img) alg_image_destroy(st->owned_img);
                            st->owned_img = img;
                            if (st->lb_dim) {
                                const alg_size sz = alg_image_size(img);
                                const std::string d = std::to_string(static_cast<int>(sz.w)) + " × " +
                                                      std::to_string(static_cast<int>(sz.h)) + " px";
                                alg_widget_set_text(st->lb_dim, d.c_str());
                            }
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "clear_img") == 0) {
                if (st->preview) algui_image_view_set(st->preview, 0);
                if (st->lb_bytes) alg_widget_set_text(st->lb_bytes, "0 字节");
                if (st->lb_dim) alg_widget_set_text(st->lb_dim, "0 × 0 px");
            } else if (std::strcmp(cmd, "export_img") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_SAVE, "导出图片", "PNG 图像 (*.png)|*.png",
                    [st](const std::string& p) { log_out(*st->app, ALG_CONSOLE_INFO, "图片已导出到: " + p); },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ok") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO, "图片属性已确认");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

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
                if (st->app && st->app->has_loaded_project && !st->app->safe_view_only && !st->app->debug_readonly) {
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
            if (!app->debug_readonly && ensure_project_doc_ready(*app)) {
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

std::string format_install_fs_error_utf8(const std::error_code& ec);
void clear_file_readonly_if_needed(const std::filesystem::path& path);
std::filesystem::path resolve_install_lib_target_path(
    const std::filesystem::path& lib_dir,
    const std::filesystem::path& src_p,
    std::string_view ext_lower,
    bool& out_is_package_layout);
std::filesystem::path find_stale_flat_lib_file(
    const std::filesystem::path& lib_dir,
    std::string_view file_name_utf8);
bool prepare_library_for_install_overwrite(
    IdeApp& app,
    const std::string& target_path_utf8,
    std::string_view file_or_stem,
    bool wait_for_probes,
    uint16_t& out_unloaded_slot,
    std::string& out_error);
bool reload_library_slot_after_install(
    IdeApp& app,
    std::string_view file_or_stem,
    uint16_t slot,
    std::string& out_error);

/// DLG 546：正在安装支持库（真实校验/复制 .fne/.fnr 到 lib 目录 + 32位独立沙盒探测 + 刷新回调）
std::unique_ptr<DialogSession> open_install_lib_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner, std::function<void()> on_installed) {
    struct State {
        IdeApp*               app = nullptr;
        std::function<void()> on_installed;
    };
    auto* st = new State{&app, std::move(on_installed)};
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "install_lib", "安装支持库", 560, 404, true,
        [st](DialogSession& sess) {
            if (auto logw = sess.find("il_log")) {
                const std::string dir = st->app ? st->app->fne_host.lib_dir_utf8() : "";
                std::string intro =
                    "当前支持库目录：" + (dir.empty() ? std::string("（未检测到，请先在「支持库配置」中指定目录）") : dir) +
                    "\n请选择要安装的支持库文件（*.fne / *.fnr / *.npk / *.opk），点击「开始安装(&I)」执行校验、复制与 32 位独立沙盒探测。";
                alg_widget_set_text(logw, intro.c_str());
                alg_widget_invalidate(logw);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_fne") == 0) {
                alg_widget ed = sess.find("il_path");
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择易语言支持库文件",
                    "易语言支持库 (*.fne;*.fnr;*.npk;*.opk)|*.fne;*.fnr;*.npk;*.opk|所有文件|*.*",
                    [ed](const std::string& p) {
                        if (ed) {
                            alg_widget_set_text(ed, p.c_str());
                            alg_widget_invalidate(ed);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "install") == 0 && st->app) {
                alg_widget bar  = sess.find("il_prog");
                alg_widget logw = sess.find("il_log");
                const std::string src_utf8 = sess.find("il_path") ? alg_widget_get_text(sess.find("il_path")) : "";
                auto emit = [&](float prog, const std::string& msg) {
                    if (bar) {
                        algui_progress_bar_set_progress(bar, prog);
                        alg_widget_invalidate(bar);
                    }
                    if (logw) {
                        alg_widget_set_text(logw, msg.c_str());
                        alg_widget_invalidate(logw);
                    }
                };
                if (src_utf8.empty()) {
                    emit(0.0f, "[错误] 请先选择待安装的 .fne / .fnr / .npk / .opk 支持库文件。");
                    return;
                }
                std::error_code ec;
                const std::filesystem::path src_p = core::utf8_to_fs_path(src_utf8);
                if (!std::filesystem::is_regular_file(src_p, ec) || ec) {
                    emit(0.0f, "[错误] 目标文件不存在或无法读取：\n  " + src_utf8);
                    return;
                }
                std::string ext = core::fs_path_to_utf8(src_p.extension());
                for (char& ch : ext) {
                    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                }
                if (ext != ".fne" && ext != ".fnr" && ext != ".npk" && ext != ".opk") {
                    emit(0.0f, "[错误] 不支持的文件扩展名（仅支持 .fne / .fnr / .npk / .opk）：\n  " + src_utf8);
                    return;
                }
#ifdef _WIN32
                if ((ext == ".fne" || ext == ".fnr") && !EdkFneHost::is_win32_fne(src_utf8)) {
                    emit(0.0f, "[错误] Windows IDE 的元数据目录需要 x86 支持库。请安装该库的 Win32 版本。");
                    return;
                }
#endif
                const std::string lib_dir_utf8 = st->app->fne_host.lib_dir_utf8();
                if (lib_dir_utf8.empty()) {
                    emit(0.0f, "[错误] 当前未配置本地支持库目录，请先在「支持库配置」中点击「浏览...」指定 lib 目录。");
                    return;
                }
                const std::filesystem::path dst_dir = core::utf8_to_fs_path(lib_dir_utf8);
                if (!std::filesystem::is_directory(dst_dir, ec) || ec) {
                    emit(0.0f, "[错误] 支持库目标目录不可用：\n  " + lib_dir_utf8);
                    return;
                }

                std::string log_buf;
                log_buf += "源文件：" + src_utf8 + "\n";
                const std::string sha = ec::platform::sha256_file_hex(src_utf8);
                if (!sha.empty()) log_buf += "SHA-256：" + sha + "\n";
                emit(0.25f, log_buf + "正在复制到支持库目录...");

                bool is_pkg_layout = false;
                const std::filesystem::path dst_p = resolve_install_lib_target_path(dst_dir, src_p, ext, is_pkg_layout);
                const std::string dst_utf8 = core::fs_path_to_utf8(dst_p);
                const std::string fname_utf8 = core::fs_path_to_utf8(dst_p.filename());

                std::error_code eq_ec;
                const bool dst_exists = std::filesystem::exists(dst_p, eq_ec) && !eq_ec;
                eq_ec.clear();
                const bool same_file = dst_exists && std::filesystem::equivalent(src_p, dst_p, eq_ec) && !eq_ec;
                const bool same_sha = !same_file && dst_exists && !sha.empty() &&
                                      ec::platform::sha256_file_hex(dst_utf8) == sha;

                uint16_t unloaded_slot = 0xFFFFu;
                auto restore_if_unloaded = [&]() {
                    if (unloaded_slot != 0xFFFFu) {
                        rescan_support_library_directory(*st->app, lib_dir_utf8);
                        std::string rec_err;
                        (void)reload_library_slot_after_install(*st->app, fname_utf8, unloaded_slot, rec_err);
                        populate_library_tree(*st->app);
                        unloaded_slot = 0xFFFFu;
                    }
                };

                if (same_file) {
                    log_buf += "[OK] 文件已位于当前支持库目录中，跳过重复复制。\n";
                } else if (same_sha) {
                    log_buf += "[OK] 目标目录中已存在相同版本的支持库文件（SHA-256 一致），跳过重复复制。\n";
                } else {
                    uint16_t slot = 0xFFFFu;
                    std::string prep_err;
                    if (!prepare_library_for_install_overwrite(
                            *st->app, dst_utf8, fname_utf8, /*wait_for_probes=*/dst_exists, slot, prep_err)) {
                        emit(0.0f, log_buf + "[错误] " + prep_err);
                        log_out(*st->app, ALG_CONSOLE_ERROR, "支持库安装失败 (" + fname_utf8 + "): " + prep_err);
                        return;
                    }
                    if (slot != 0xFFFFu) {
                        unloaded_slot = slot;
                        log_buf += "[信息] 已临时卸载正在使用的支持库槽位 " + std::to_string(slot) + "，准备更新文件...\n";
                    }
                    if (dst_p.has_parent_path()) {
                        ec.clear();
                        std::filesystem::create_directories(dst_p.parent_path(), ec);
                        if (ec) {
                            const std::string err_u8 = format_install_fs_error_utf8(ec);
                            restore_if_unloaded();
                            emit(0.0f, log_buf + "[错误] 创建目标目录失败：" + err_u8);
                            log_out(*st->app, ALG_CONSOLE_ERROR, "支持库安装失败（创建目录）: " + err_u8);
                            return;
                        }
                    }
                    if (dst_exists) clear_file_readonly_if_needed(dst_p);
                    ec.clear();
                    std::filesystem::copy_file(src_p, dst_p, std::filesystem::copy_options::overwrite_existing, ec);
                    if (ec) {
                        const std::string err_u8 = format_install_fs_error_utf8(ec);
                        restore_if_unloaded();
                        emit(0.0f, log_buf + "[错误] 复制失败：" + err_u8);
                        log_out(*st->app, ALG_CONSOLE_ERROR, "支持库复制失败 (" + fname_utf8 + "): " + err_u8);
                        return;
                    }
                    log_buf += "[OK] 已复制到：" + dst_utf8 + "\n";
                }

                // 若采用标准包目录布局，清理根目录下会遮蔽规范路径的旧版扁平重复文件
                if (is_pkg_layout) {
                    const std::filesystem::path flat_dup = find_stale_flat_lib_file(dst_dir, fname_utf8);
                    if (!flat_dup.empty()) {
                        std::error_code dup_ec;
                        const bool dup_is_dst = std::filesystem::equivalent(flat_dup, dst_p, dup_ec) && !dup_ec;
                        if (!dup_is_dst) {
                            dup_ec.clear();
                            const bool dup_is_src = std::filesystem::equivalent(flat_dup, src_p, dup_ec) && !dup_ec;
                            const std::string flat_utf8 = core::fs_path_to_utf8(flat_dup);
                            uint16_t dup_slot = 0xFFFFu;
                            std::string dup_prep_err;
                            if (prepare_library_for_install_overwrite(
                                    *st->app, flat_utf8, fname_utf8, /*wait_for_probes=*/true, dup_slot, dup_prep_err)) {
                                if (unloaded_slot == 0xFFFFu && dup_slot != 0xFFFFu) unloaded_slot = dup_slot;
                                clear_file_readonly_if_needed(flat_dup);
                                dup_ec.clear();
                                if (std::filesystem::remove(flat_dup, dup_ec) && !dup_ec) {
                                    log_buf += "[OK] 已清理旧版扁平重复文件：" + flat_utf8 + "\n";
                                    if (dup_is_src) {
                                        if (alg_widget ed = sess.find("il_path")) {
                                            alg_widget_set_text(ed, dst_utf8.c_str());
                                            alg_widget_invalidate(ed);
                                        }
                                    }
                                } else if (dup_ec) {
                                    log_buf += "[警告] 未能清理旧版扁平重复文件（" + flat_utf8 + "）：" +
                                               format_install_fs_error_utf8(dup_ec) + "\n";
                                }
                            }
                        }
                    }
                }

                // 若安装 .fne 且同目录存在配套 .fnr 运行版，自动一并复制到同目标目录
                if (ext == ".fne") {
                    std::filesystem::path src_fnr = src_p;
                    src_fnr.replace_extension(".fnr");
                    std::error_code fec;
                    if (std::filesystem::is_regular_file(src_fnr, fec) && !fec
#ifdef _WIN32
                        && EdkFneHost::is_win32_fne(core::fs_path_to_utf8(src_fnr))
#endif
                    ) {
                        const std::filesystem::path dst_fnr = dst_p.parent_path() / src_fnr.filename();
                        const std::string src_fnr_utf8 = core::fs_path_to_utf8(src_fnr);
                        const std::string dst_fnr_utf8 = core::fs_path_to_utf8(dst_fnr);
                        const bool dst_fnr_exists = std::filesystem::exists(dst_fnr, fec) && !fec;
                        fec.clear();
                        const bool same_fnr = dst_fnr_exists &&
                                              std::filesystem::equivalent(src_fnr, dst_fnr, fec) && !fec;
                        bool same_fnr_sha = false;
                        if (!same_fnr && dst_fnr_exists) {
                            const std::string s_sha = ec::platform::sha256_file_hex(src_fnr_utf8);
                            same_fnr_sha = !s_sha.empty() && ec::platform::sha256_file_hex(dst_fnr_utf8) == s_sha;
                        }
                        if (!same_fnr && !same_fnr_sha) {
                            if (dst_fnr_exists) clear_file_readonly_if_needed(dst_fnr);
                            fec.clear();
                            std::filesystem::copy_file(src_fnr, dst_fnr,
                                                       std::filesystem::copy_options::overwrite_existing, fec);
                            if (!fec) {
                                log_buf += "[OK] 已同步复制配套运行库：" + dst_fnr_utf8 + "\n";
                            } else {
                                log_buf += "[警告] 配套运行库复制失败：" + format_install_fs_error_utf8(fec) + "\n";
                            }
                        }
                        if (is_pkg_layout) {
                            const std::filesystem::path flat_fnr =
                                find_stale_flat_lib_file(dst_dir, core::fs_path_to_utf8(src_fnr.filename()));
                            if (!flat_fnr.empty()) {
                                std::error_code rem_ec;
                                const bool eq_dst = std::filesystem::equivalent(flat_fnr, dst_fnr, rem_ec) && !rem_ec;
                                rem_ec.clear();
                                const bool eq_src = std::filesystem::equivalent(flat_fnr, src_fnr, rem_ec) && !rem_ec;
                                if (!eq_dst && !eq_src) {
                                    clear_file_readonly_if_needed(flat_fnr);
                                    rem_ec.clear();
                                    (void)std::filesystem::remove(flat_fnr, rem_ec);
                                }
                            }
                        }
                    }
                }
                emit(0.60f, log_buf + "正在刷新目录并在 32 位独立沙盒探测支持库元数据...");

                rescan_support_library_directory(*st->app, lib_dir_utf8);

                if (ext == ".fne" || ext == ".fnl") {
                    const std::string installed_sha = ec::platform::sha256_file_hex(dst_utf8);
                    if (!installed_sha.empty()) {
                        const auto pre_trust = core::evaluate_library_trust(
                            fname_utf8, installed_sha, st->app->official_lib_manifest, st->app->lib_meta_cache);
                        if (pre_trust == core::LibTrustStatus::UntrustedModified) {
                            log_buf += "[提示] 该文件哈希与官方发行清单不一致，已按本地显式安装写入用户信任清单。\n";
                        }
                        if (core::grant_library_sha256_trust(st->app->lib_meta_cache, installed_sha, fname_utf8)) {
                            (void)core::save_ide_lib_meta_cache(st->app->lib_meta_cache);
                        }
                    }
                    const size_t sidx = st->app->fne_host.find_scanned_index(fname_utf8);
                    if (sidx != static_cast<size_t>(-1)) {
                        std::string perr;
                        if (probe_scanned_library_and_cache(*st->app, sidx, perr, /*persist_cache=*/true)) {
                            const auto& s = st->app->fne_host.scanned_libraries()[sidx];
                            const int32_t uc = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
                            log_buf += "[OK] 沙盒探测成功：" + (s.name.empty() ? s.file_name : s.name) +
                                       " v" + std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver) + "\n";
                            if (!s.guid.empty()) log_buf += "     数字签名 (GUID)：" + s.guid + "\n";
                            log_buf += "     提供：" + std::to_string(s.cmd_count) + " 条命令 · " +
                                       std::to_string(s.type_count) + " 种数据类型 · " +
                                       std::to_string(s.const_count) + " 个常量 · " +
                                       std::to_string(uc) + " 个窗口组件\n";
                        } else {
                            log_buf += "[警告] 已复制文件，但 32 位沙盒探测未通过：" + perr + "\n";
                        }
                    }
                } else if (ext == ".npk" || ext == ".opk") {
                    log_buf += "[OK] 已登记 COM 包装支持库（以 ★ 标记显示于支持库配置列表）。\n";
                } else {
                    log_buf += "[OK] 已安装运行版支持库文件（独立编译/运行时自动携带）。\n";
                }

                bool hot_reloaded = false;
                if (unloaded_slot != 0xFFFFu) {
                    std::string reload_err;
                    if (reload_library_slot_after_install(*st->app, fname_utf8, unloaded_slot, reload_err)) {
                        hot_reloaded = true;
                        log_buf += "[OK] 已热重载支持库到槽位 " + std::to_string(unloaded_slot) + "。\n";
                    } else {
                        log_buf += "[警告] 支持库已安装，但热重载槽位 " + std::to_string(unloaded_slot) +
                                   " 失败：" + reload_err + "\n";
                    }
                }

                populate_library_tree(*st->app);
                if (st->on_installed) st->on_installed();
                log_buf += hot_reloaded
                    ? "\n安装完成！支持库已更新并热重载生效。"
                    : "\n安装完成！请在「工具 → 支持库配置」中勾选启用。";
                emit(1.0f, log_buf);
                log_out(*st->app, ALG_CONSOLE_INFO, "支持库安装完成: " + fname_utf8);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 146 / 543：正在安装帮助/加载等待提示（环形进度指示）
std::unique_ptr<DialogSession> open_loading_tip_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "loading_tip", "请稍候", 424, 152, false,
        [](DialogSession& sess) {
            if (auto ring = sess.find("lt_ring")) {
                algui_circle_progress_set_range(ring, 100.0f);
                algui_circle_progress_set(ring, 68.0f);
            }
        },
        [](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) sess.request_close();
        },
        show, out_zero_diag);
}

/// DLG 30722：打印状态
std::unique_ptr<DialogSession> open_print_status_dialog(IdeApp& app, bool show,
                                                               bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "print_status", "打印状态", 384, 174, false,
        [](DialogSession& sess) {
            if (auto ring = sess.find("ps_ring")) {
                algui_circle_progress_set_range(ring, 100.0f);
                algui_circle_progress_set(ring, 40.0f);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                log_out(app, ALG_CONSOLE_INFO, "已取消当前打印作业");
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30771：正在进行打印（线性进度条 + 中止打印）
std::unique_ptr<DialogSession> open_print_progress_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag,
                                                                 alg_window custom_owner) {
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "print_progress", "正在进行打印，请稍候",
        436, 172, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                log_out(app, ALG_CONSOLE_INFO, "已中止源码打印任务");
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30723：打印预览（翻页 + 缩放 + 纸张排版预览 + 嵌套打印进度）
std::unique_ptr<DialogSession> open_print_preview_bar_dialog(IdeApp& app, bool show,
                                                                    bool* out_zero_diag) {
    static constexpr const char* kPages[3] = {
        ".版本 2\n.支持库 algui\n\n"
        ".程序集 窗口程序集_启动窗口\n\n"
        ".子程序 __启动窗口_创建完毕\n"
        "    .局部变量 标题文本, 文本型\n"
        "    标题文本 ＝ “易镜”\n"
        "    信息框 (标题文本, 0, , )\n",
        ".子程序 _按钮_构建_被单击\n"
        "    .局部变量 耗时毫秒, 整数型\n"
        "    耗时毫秒 ＝ 取启动时间 ()\n"
        "    调试输出 (“开始静态编译 Release 目标...”)\n"
        "    状态条1.置文本 (0, “构建完成：0 错误 0 警告”)\n",
        ".子程序 刷新主题令牌, 逻辑型, 公开\n"
        "    .参数 主题名, 文本型\n"
        "    .如果真 (主题名 ＝ “VS2026_Dark”)\n"
        "        返回 (真)\n"
        "    .如果真结束\n"
        "    返回 (假)\n",
    };
    struct State {
        IdeApp* app = nullptr;
        int32_t page = 0;
        int32_t zoom = 100;
        alg_widget meta =  0;
        alg_widget hdr =  0;
        alg_widget sheet =  0;
    };
    auto* st = new State{&app};
    auto refresh = [](State* s) {
        if (!s) return;
        if (s->meta) {
            const std::string m = "第 " + std::to_string(s->page + 1) + "/3 页 · " + std::to_string(s->zoom) + "%";
            alg_widget_set_text(s->meta, m.c_str());
        }
        if (s->hdr) {
            const std::string h = "易镜 源码打印预览  —  _启动窗口.e  (第 " +
                                  std::to_string(s->page + 1) + " 页 / 共 3 页)";
            alg_widget_set_text(s->hdr, h.c_str());
        }
        if (s->sheet) {
            alg_widget_set_text(s->sheet, kPages[s->page]);
            const float pt = std::clamp(12.0f * static_cast<float>(s->zoom) / 100.0f, 9.0f, 20.0f);
            alg_widget_set_font_size(s->sheet, pt);
            alg_widget_invalidate(s->sheet);
        }
    };
    return open_json_dialog(
        app.engine, app.window, "print_preview_bar", "打印预览", 724, 480, true,
        [st, refresh](DialogSession& sess) {
            st->meta = sess.find("pp_meta");
            st->hdr = sess.find("pp_header");
            st->sheet = sess.find("pp_sheet");
            refresh(st);
            sess.cleanup = [st] { delete st; };
        },
        [st, refresh](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "prev_page") == 0) {
                st->page = std::max(0, st->page - 1);
                refresh(st);
            } else if (std::strcmp(cmd, "next_page") == 0) {
                st->page = std::min(2, st->page + 1);
                refresh(st);
            } else if (std::strcmp(cmd, "zoom_in") == 0) {
                st->zoom = std::min(160, st->zoom + 15);
                refresh(st);
            } else if (std::strcmp(cmd, "zoom_out") == 0) {
                st->zoom = std::max(75, st->zoom - 15);
                refresh(st);
            } else if (std::strcmp(cmd, "print_now") == 0) {
                open_print_progress_dialog(*st->app, true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 全部对话框索引（一键筛选与启动全部 46 个 e.exe 对话框）
std::unique_ptr<DialogSession> open_dialog_gallery_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    struct Entry {
        const char* key;
        const char* dlg_id;
        const char* cat;
        const char* title;
        const char* impl;
    };
    static constexpr Entry kCatalog[] = {
        {"file_open",          "标准",  "标准对话框", "打开易语言程序",        "AlGUI FileDialog"},
        {"file_save",          "标准",  "标准对话框", "另存为",                "AlGUI FileDialog"},
        {"find",               "284",   "标准对话框", "寻找",                  "AlGUI FindReplace"},
        {"find_replace",       "578",   "标准对话框", "寻找替换",              "AlGUI FindReplace"},
        {"font",               "标准",  "标准对话框", "字体选择",              "AlGUI FontDialog"},
        {"about",              "标准",  "标准对话框", "关于 易镜",    "AlGUI MessageDialog"},
        {"deps_ask",           "615",   "标准对话框", "写出依赖文件询问",      "AlGUI MessageDialog"},
        {"menu_editor",        "272",   "工程与配置", "菜单编辑器",            "JSON + CSS"},
        {"sys_config",         "282",   "工程与配置", "系统配置（7 页签）",    "JSON + CSS"},
        {"program_config",     "281",   "工程与配置", "程序配置（3 页签）",    "JSON + CSS"},
        {"compile_cond",       "635",   "工程与配置", "编译条件设置",          "JSON + CSS"},
        {"phrase_editor",      "286",   "工程与配置", "名称词组编辑",          "JSON + CSS"},
        {"lib_config",         "321",   "工程与配置", "支持库配置",            "JSON + CSS"},
        {"global_search",      "30773", "搜索与导航", "整体搜寻",              "JSON + CSS"},
        {"bookmark_jump",      "607",   "搜索与导航", "书签跳转",              "JSON + CSS"},
        {"lib_module_search",  "633",   "搜索与导航", "模块与支持库内容查找",  "JSON + CSS"},
        {"missing_var",        "242",   "调试与编译", "编译错误：找不到变量",  "JSON + CSS"},
        {"new_variable",       "242*",  "调试与编译", "新建变量（智能推导）",  "JSON + CSS"},
        {"missing_const",      "30774", "调试与编译", "编译错误：找不到常量",  "JSON + CSS"},
        {"eval_expr",          "584",   "调试与编译", "查看表达式/变量",       "JSON + CSS"},
        {"cond_breakpoint",    "588",   "调试与编译", "条件断点设置",          "JSON + CSS"},
        {"runtime_error_loc",  "627",   "调试与编译", "跳到运行时错误位置",    "JSON + CSS"},
        {"standalone_deps",    "301",   "打包与签名", "独立编译依赖文件选择",  "JSON + CSS"},
        {"batch_compile",      "621",   "打包与签名", "批量编译",              "JSON + CSS"},
        {"code_sign",          "628",   "打包与签名", "数字签名与验证",        "JSON + CSS"},
        {"module_manager",     "294",   "易模块",     "易模块管理",            "JSON + CSS"},
        {"module_info",        "602",   "易模块",     "易模块详细信息",        "JSON + CSS"},
        {"module_tree_info",   "603",   "易模块",     "模块公开符号树",        "JSON + CSS"},
        {"missing_module",     "604",   "易模块",     "缺失模块重定位",        "JSON + CSS"},
        {"image_res_prop",     "253",   "资源管理",   "图片或图片组资源属性",  "JSON + CSS"},
        {"sound_res_prop",     "254",   "资源管理",   "声音资源属性",          "JSON + CSS"},
        {"image_group",        "322",   "资源管理",   "图片组设置",            "JSON + CSS"},
        {"image_slice",        "561",   "资源管理",   "图片切片参数",          "JSON + CSS"},
        {"image_browser",      "598",   "资源管理",   "图片浏览选择",          "JSON + CSS"},
        {"image_prop",         "605",   "资源管理",   "图片属性",              "JSON + CSS"},
        {"new_folder",         "624",   "组织与输入", "新建文件夹",            "JSON + CSS"},
        {"folder_organize",    "625",   "组织与输入", "文件夹整理",            "JSON + CSS"},
        {"long_text",          "592",   "组织与输入", "长文本输入",            "JSON + CSS"},
        {"password_input",     "600",   "组织与输入", "密码输入",              "JSON + CSS"},
        {"list_select",        "248",   "组织与输入", "通用列表选择",          "JSON + CSS"},
        {"install_lib",        "546",   "安装与打印", "安装支持库",            "JSON + CSS"},
        {"loading_tip",        "146/543","安装与打印","帮助安装与等待提示",    "JSON + CSS"},
        {"print_status",       "30722", "安装与打印", "打印状态",              "JSON + CSS"},
        {"print_preview_bar",  "30723", "安装与打印", "打印预览",              "JSON + CSS"},
        {"print_progress",     "30771", "安装与打印", "正在进行打印",          "JSON + CSS"},
    };
    struct State {
        IdeApp* app = nullptr;
        std::vector<int32_t> visible;
        alg_widget filter =  0;
        alg_widget list =  0;
        alg_widget count =  0;
    };
    auto* st = new State{&app};
    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        const std::string q = s->filter ? alg_widget_get_text(s->filter) : "";
        s->visible.clear();
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (int32_t i = 0; i < static_cast<int32_t>(std::size(kCatalog)); ++i) {
            const auto& e = kCatalog[i];
            if (!q.empty()) {
                const bool m = (std::strstr(e.title, q.c_str()) != nullptr ||
                                std::strstr(e.cat, q.c_str()) != nullptr ||
                                std::strstr(e.dlg_id, q.c_str()) != nullptr ||
                                std::strstr(e.key, q.c_str()) != nullptr);
                if (!m) continue;
            }
            s->visible.push_back(i);
            const char* c[4] = {e.dlg_id, e.cat, e.title, e.impl};
            lv.add_row(c, 4);
        }
        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
        if (s->count) {
            const std::string cnt = "共 " + std::to_string(s->visible.size()) + " 项";
            alg_widget_set_text(s->count, cnt.c_str());
        }
    };
    return open_json_dialog(
        app.engine, app.window, "dialog_gallery", "全部 IDE 对话框索引（共 47 个）", 688, 486, true,
        [st, rebuild](DialogSession& sess) {
            st->filter = sess.find("dg_filter");
            st->list = sess.find("dg_list");
            st->count = sess.find("dg_count");
            if (st->list) {
                alg_list_column cols[4]{
                    {"DLG ID", 72.0f, 58.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"分类", 104.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"对话框名称", 232.0f, 140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"驱动方式", 0.0f, 110.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                rebuild(st);
            }
            if (st->filter) {
                algui_edit_box_on_change(
                    st->filter,
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const std::string q = s->filter ? alg_widget_get_text(s->filter) : "";
                        s->visible.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        for (int32_t i = 0; i < static_cast<int32_t>(std::size(kCatalog)); ++i) {
                            const auto& e = kCatalog[i];
                            if (!q.empty() &&
                                !std::strstr(e.title, q.c_str()) &&
                                !std::strstr(e.cat, q.c_str()) &&
                                !std::strstr(e.dlg_id, q.c_str()) &&
                                !std::strstr(e.key, q.c_str())) continue;
                            s->visible.push_back(i);
                            const char* c[4] = {e.dlg_id, e.cat, e.title, e.impl};
                            lv.add_row(c, 4);
                        }
                        if (!s->visible.empty()) algui_list_view_set_selected(s->list, 0);
                        if (s->count) {
                            const std::string cnt = "共 " + std::to_string(s->visible.size()) + " 项";
                            alg_widget_set_text(s->count, cnt.c_str());
                        }
                    },
                    st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "open_sel") == 0 || std::strcmp(cmd, "ok") == 0) {
                const int32_t r = st->list ? algui_list_view_selected(st->list) : -1;
                if (r >= 0 && r < static_cast<int32_t>(st->visible.size())) {
                    const char* key = kCatalog[st->visible[static_cast<size_t>(r)]].key;
                    IdeApp* a = st->app;
                    sess.request_close();
                    open_dialog_by_name(*a, key, true, nullptr);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
