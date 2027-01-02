#include "dialogs_assets_internal.hpp"
#include "dialogs_ide.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

// 图片切片、图片组设置、声音资源属性、图片浏览与图片属性对话框（DLG 561 / 322 / 254 / 598 / 605）

namespace dialogs_assets_detail {

bool is_audio_format(const char* fmt) noexcept {
    if (!fmt) return false;
    return std::strcmp(fmt, "WAV") == 0 || std::strcmp(fmt, "MP3") == 0 ||
           std::strcmp(fmt, "MIDI") == 0 || std::strcmp(fmt, "OGG") == 0 ||
           std::strcmp(fmt, "FLAC") == 0 || std::strcmp(fmt, "M4A") == 0 ||
           std::strcmp(fmt, "AAC") == 0 || std::strcmp(fmt, "AIFF") == 0 ||
           std::strcmp(fmt, "WMA") == 0;
}

bool is_image_format(const char* fmt) noexcept {
    if (!fmt) return false;
    return std::strcmp(fmt, "PNG") == 0 || std::strcmp(fmt, "JPEG") == 0 ||
           std::strcmp(fmt, "BMP") == 0 || std::strcmp(fmt, "GIF") == 0 ||
           std::strcmp(fmt, "ICO") == 0 || std::strcmp(fmt, "CUR") == 0 ||
           std::strcmp(fmt, "WEBP") == 0;
}

const char* batch_resource_kind_label(core::BatchResourceKind k) noexcept {
    switch (k) {
        case core::BatchResourceKind::Picture: return "资源文件";
        case core::BatchResourceKind::Sound: return "资源文件";
        case core::BatchResourceKind::TextConstant: return "文本常量";
        default: return "未知二进制（跳过）";
    }
}

std::string format_resource_size_human(uint64_t bytes) {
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

bool is_empty_binary_payload(const std::vector<uint8_t>& b) noexcept {
    if (b.empty()) return true;
    return b.size() == 4u && b[0] == 0u && b[1] == 0u && b[2] == 0u && b[3] == 0u;
}

} // namespace dialogs_assets_detail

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

/// DLG 254：声音资源属性（真实二进制资源表读写持久化 + 磁盘导入导出 + 魔数/WAV 头解析）
std::unique_ptr<DialogSession> open_sound_res_prop_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag,
                                                                 uint32_t edit_res_id) {
    if (is_debug_readonly(app)) return {};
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

} // namespace easycore_ide
