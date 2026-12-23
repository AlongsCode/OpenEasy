#pragma once

#include "dialogs_embedded.h"
#include "panels_decl.h"
#include "theme.h"
#include "title_icon.h"

#include <algui/algui.hpp>
#include <algui/algui_decl.hpp>
#include <algui/algui_extras.hpp>

#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>

namespace easycore_ide {

/// 统一暗色模态 OS 对话框会话（可托管任意 dialogs/*.json 或 4 个 AlGUI 内置标准对话框）
struct DialogSession {
    alg_engine engine =  0;
    alg_window owner =  0;
    alg_window win =  0;
    alg_image  title_icon =  0;
    alg_widget popup_panel =  0; // 仅 font_dialog / message_dialog 使用（满窗暗色弹层）
    algui::DeclDoc decl_doc;

    std::function<void(DialogSession&, const char*, const char*)> on_command;
    std::function<void()> cleanup;
    bool closing = false;
    bool self_owned = false; // show=true 时由 alg_window_on_close 自回收；show=false 由 unique_ptr 回收

    void request_close() {
        if (closing || !win) return;
        closing = true;
        alg_window_request_close(win);
    }

    alg_widget find(const char* id) const { return decl_doc.find(id); }

    void teardown_contents() {
        if (cleanup) {
            auto fn = std::move(cleanup);
            fn();
        }
        // 必须先解绑 DeclDoc 命令回调（控件树此时仍存活）
        decl_doc = algui::DeclDoc{};
        if (popup_panel && algui_popup_top() == popup_panel) {
            algui_popup_close(popup_panel);
        }
        popup_panel = 0;
        if (title_icon) {
            alg_image_destroy(title_icon);
            title_icon = 0;
        }
    }

    ~DialogSession() {
        if (!self_owned && win) {
            alg_window_on_close(win, nullptr, nullptr);
            teardown_contents();
            alg_window_destroy(win);
            win = 0;
        }
    }
};

inline void ALG_CALL dialog_host_on_win_close(alg_window, void* user) {
    auto* sess = static_cast<DialogSession*>(user);
    if (!sess) return;
    sess->closing = true;
    sess->teardown_contents();
    sess->win = 0; // 即将由 Engine::sweep_closed_windows 延迟析构
    if (sess->self_owned) delete sess;
}

/// 统一配置模态对话框标题栏（跟随当前暗色 / 亮色主题）
inline alg_image configure_dialog_title(alg_window win, alg_engine engine, bool light) {
    auto bar = alg_window_title_part(win, ALG_TITLE_BAR);
    auto label = alg_window_title_part(win, ALG_TITLE_LABEL);
    if (!bar || !label) return 0;
    const alg_color ink    = light ? alg_color{30, 30, 36, 255}    : alg_color{238, 238, 238, 255};
    const alg_color bg     = light ? alg_color{236, 236, 242, 255} : alg_color{30, 30, 30, 255};
    const alg_color border = light ? alg_color{210, 210, 218, 255} : alg_color{54, 54, 54, 255};
    const alg_color btn_hv = light ? alg_color{220, 220, 228, 255} : alg_color{54, 54, 54, 255};
    alg_widget_set_style_color_all(bar, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color_all(bar, ALG_STYLE_BORDER_COLOR, border);
    alg_widget_set_style_number(bar, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-height", 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-button-width", 42.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-button-inset", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-icon-margin", 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-x", 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-height", 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-shrink", 1.0f, ALG_STYLE_ANY_STATE);

    alg_widget_set_font_size(label, 12.5f);
    alg_widget_set_style_number(label, ALG_STYLE_FONT_WEIGHT, 600.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(label, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(label, ALG_STYLE_BACKGROUND, {0, 0, 0, 0});
    alg_widget_set_style_color_all(label, ALG_STYLE_BORDER_COLOR, {0, 0, 0, 0});

    for (int part = ALG_TITLE_MINIMIZE; part <= ALG_TITLE_CLOSE; ++part) {
        auto btn = alg_window_title_part(win, part);
        if (!btn) continue;
        const alg_color hover = (part == ALG_TITLE_CLOSE) ? alg_color{196, 43, 28, 255} : btn_hv;
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, ink);
        if (part == ALG_TITLE_CLOSE) {
            alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_HOVER);
            alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_PRESSED);
        }
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, hover);
    }

    auto slot = alg_window_title_part(win, ALG_TITLE_ICON);
    if (!slot) return 0;
    const alg_rect box = alg_widget_get_bounds(slot);
    const alg_rect icon_box{box.x, box.y + (box.h - 16.0f) * 0.5f, 16.0f, 16.0f};
    auto icon = alg_widget_create_ex(slot, ALGUI_CLASS_IMAGE_VIEW, &icon_box);
    auto img = alg_image_load_memory(engine, kTitleIcon, sizeof(kTitleIcon));
    if (icon && img) {
        algui_image_view_set(icon, img);
        alg_widget_set_enabled(icon, 0);
        return img;
    }
    if (img) alg_image_destroy(img);
    return 0;
}

inline std::unique_ptr<DialogSession> create_modal_dialog_shell(alg_engine engine, alg_window owner,
                                                                const char* title, int32_t w, int32_t h,
                                                                bool resizable = false) {
    auto sess = std::make_unique<DialogSession>();
    sess->engine = engine;
    sess->owner = owner;

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.title_utf8 = title ? title : "对话框";
    wd.width = w;
    wd.height = h;
    wd.flags = ALG_WINDOW_MODAL | (resizable ? ALG_WINDOW_RESIZABLE : ALG_WINDOW_FIXED_SIZE);
    wd.owner = owner;
    sess->win = alg_window_create(engine, &wd);
    if (!sess->win) return nullptr;

    const bool lt = active_light_theme();
    alg_window_set_background_color(
        sess->win, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    sess->title_icon = configure_dialog_title(sess->win, engine, lt);
    return sess;
}

inline void finalize_and_show_dialog(std::unique_ptr<DialogSession> sess, bool show) {
    if (!sess || !sess->win) return;
    if (show) {
        DialogSession* raw = sess.release();
        raw->self_owned = true;
        alg_window_on_close(raw->win, &dialog_host_on_win_close, raw);
        alg_window_show(raw->win);
    }
}

/// 打开内嵌 JSON+CSS 模态对话框（show=false 时仅构造不显示）
inline std::unique_ptr<DialogSession> open_json_dialog(
    alg_engine engine, alg_window owner, const char* dialog_name, const char* title,
    int32_t width, int32_t height, bool resizable,
    std::function<void(DialogSession&)> on_setup,
    std::function<void(DialogSession&, const char*, const char*)> on_command,
    bool show = true, bool* out_zero_diag = nullptr) {
    const char* json = find_dialog_json(dialog_name);
    if (!json) {
        std::fprintf(stderr, "[easycore_ide] dialog JSON not found: %s\n", dialog_name ? dialog_name : "");
        return nullptr;
    }
    auto sess = create_modal_dialog_shell(engine, owner, title, width, height, resizable);
    if (!sess) return nullptr;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(engine, root, json, current_theme_css());
    if (out_zero_diag) *out_zero_diag = sess->decl_doc.ok() && sess->decl_doc.warning_count() == 0;
    if (!sess->decl_doc.ok()) return nullptr;

    sess->on_command = std::move(on_command);
    DialogSession* raw_ptr = sess.get();
    alg_decl_bind_commands(
        sess->decl_doc.handle(),
        [](alg_widget, const char* cmd, const char* id, void* u) {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || !cmd) return;
            if (s->on_command) {
                s->on_command(*s, cmd, id ? id : "");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                s->request_close();
            }
        },
        raw_ptr);

    // 统一对话框快捷键：Esc 取消关闭（下拉弹层打开时先放给弹层）；Enter 触发 ok（多行编辑框与按钮除外）
    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || s->closing) return 0;
            if (algui_popup_top() != 0) return 0; // 让下拉框先消化 Esc/Enter
            if (key == ALG_KEY_ESCAPE) {
                if (s->on_command) s->on_command(*s, "cancel", "");
                else s->request_close();
                return 1;
            }
            if (key == ALG_KEY_ENTER) {
                alg_widget foc = alg_window_focused_widget(s->win);
                if (foc != 0) {
                    const int32_t k = alg_widget_kind_of(foc);
                    if (k == ALG_WIDGET_BUTTON) return 0; // 聚焦在按钮上时让按钮自己激活
                    if (k == ALG_WIDGET_EDIT_BOX &&
                        alg_widget_style_number(foc, ALGUI_STYLE_MULTILINE, 0.0f, ALG_STYLE_ANY_STATE) > 0.5f) {
                        return 0; // 多行编辑框保留回车换行
                    }
                }
                if (s->on_command) {
                    s->on_command(*s, "ok", "");
                    return 1;
                }
            }
            return 0;
        },
        raw_ptr);

    if (on_setup) on_setup(*sess);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

/// 复用型可过滤复选列表数据模型（供 DLG 321 支持库配置 / DLG 295 接口程序集 / DLG 301 独立编译依赖共用）
struct CheckedListItem {
    bool        checked = false;
    std::string col1;
    std::string col2;
    std::string col3;
    std::string detail;
    std::string col4;
    std::string search_pinyin; // 预计算拼音首字母 + 全拼（用于支持库配置等按拼音实时筛选）
    bool        check_locked = false;
};

struct CheckedListModel {
    std::vector<CheckedListItem>    all_items;
    std::vector<int32_t>            visible_idx;
    alg_widget                      list =  0;
    std::function<void()>                            on_changed;
    std::function<bool(size_t)>                      extra_filter;
    std::function<bool(size_t, const std::string&)>  extra_match;

    static bool contains_icase(const std::string& hay, const std::string& needle) {
        if (needle.empty()) return true;
        if (needle.size() > hay.size()) return false;
        auto low = [](unsigned char c) -> unsigned char {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
        };
        for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
            bool ok = true;
            for (size_t j = 0; j < needle.size(); ++j) {
                if (low(static_cast<unsigned char>(hay[i + j])) !=
                    low(static_cast<unsigned char>(needle[j]))) {
                    ok = false;
                    break;
                }
            }
            if (ok) return true;
        }
        return false;
    }

    void rebuild_filter(const std::string& q) {
        visible_idx.clear();
        for (int32_t i = 0; i < static_cast<int32_t>(all_items.size()); ++i) {
            if (extra_filter && !extra_filter(static_cast<size_t>(i))) continue;
            const auto& it = all_items[static_cast<size_t>(i)];
            if (!q.empty() &&
                !contains_icase(it.col1, q) &&
                !contains_icase(it.col2, q) &&
                !contains_icase(it.col3, q) &&
                !contains_icase(it.col4, q) &&
                !contains_icase(it.detail, q) &&
                !contains_icase(it.search_pinyin, q) &&
                !(extra_match && extra_match(static_cast<size_t>(i), q))) {
                continue;
            }
            visible_idx.push_back(i);
        }
        if (list) algui_list_view_notify(list, 0, static_cast<int32_t>(visible_idx.size()));
    }

    int32_t checked_count() const {
        int32_t n = 0;
        for (const auto& it : all_items) if (it.checked) ++n;
        return n;
    }

    static int32_t ALG_CALL cb_rows(void* u) {
        auto* m = static_cast<CheckedListModel*>(u);
        return m ? static_cast<int32_t>(m->visible_idx.size()) : 0;
    }

    static int32_t ALG_CALL cb_text(void* u, int32_t id, int32_t col, char* buf, int32_t cap) {
        auto* m = static_cast<CheckedListModel*>(u);
        if (!m || id < 0 || id >= static_cast<int32_t>(m->visible_idx.size())) return 0;
        const auto& it = m->all_items[static_cast<size_t>(m->visible_idx[static_cast<size_t>(id)])];
        const std::string* s = nullptr;
        if (col == 1) s = &it.col1;
        else if (col == 2) s = &it.col2;
        else if (col == 3) s = &it.col3;
        else if (col == 4) s = &it.col4;
        if (!s) return 0;
        if (buf && cap > static_cast<int32_t>(s->size())) std::memcpy(buf, s->c_str(), s->size() + 1);
        return static_cast<int32_t>(s->size());
    }

    static int32_t ALG_CALL cb_is_checked(void* u, int32_t id) {
        auto* m = static_cast<CheckedListModel*>(u);
        if (!m || id < 0 || id >= static_cast<int32_t>(m->visible_idx.size())) return 0;
        return m->all_items[static_cast<size_t>(m->visible_idx[static_cast<size_t>(id)])].checked ? 1 : 0;
    }

    static int32_t ALG_CALL cb_editable(void* u, int32_t id, int32_t col) {
        auto* m = static_cast<CheckedListModel*>(u);
        if (!m || id < 0 || id >= static_cast<int32_t>(m->visible_idx.size())) return 0;
        return col != 0 || !m->all_items[static_cast<size_t>(m->visible_idx[static_cast<size_t>(id)])].check_locked;
    }

    static void ALG_CALL cb_set_checked(void* u, int32_t id, int32_t on) {
        auto* m = static_cast<CheckedListModel*>(u);
        if (!cb_editable(m, id, 0)) return;
        m->all_items[static_cast<size_t>(m->visible_idx[static_cast<size_t>(id)])].checked = (on != 0);
        if (m->list) algui_list_view_notify(m->list, id, 1);
        if (m->on_changed) m->on_changed();
    }

    void bind(alg_widget lv, const alg_list_column* cols, int32_t col_count) {
        list = lv;
        if (!lv) return;
        algui_list_view_set_column_defs(lv, cols, col_count);
        alg_item_model im{};
        im.struct_size = sizeof(im);
        im.user = this;
        im.row_count = &cb_rows;
        im.cell_text = &cb_text;
        im.is_checked = &cb_is_checked;
        im.set_checked = &cb_set_checked;
        im.cell_editable = &cb_editable;
        algui_list_view_set_model(lv, &im);
        rebuild_filter("");
    }

    void unbind() {
        if (list) algui_list_view_set_model(list, nullptr);
        list = 0;
    }
};

} // namespace easycore_ide
