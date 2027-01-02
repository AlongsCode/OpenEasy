// ============================================================================
// AlGUI 桌面扩展：通用跨平台对话框、农历换算与扩展对象类型登记
//
// 关联拆分模块：
//   - desktop_tray_menu.cpp ：系统托盘、桌面组件辅助命令（113..120）与弹出菜单对象（121..132）
//   - desktop_subwindow.cpp ：子窗口对象（133..152, 161..162）与多窗口设计器运行时（157..160）
// ============================================================================

#include "desktop_ext_internal.hpp"

#include <algui/algui_desktop.h>
#include <algui/algui_dialogs.h>
#include <algui/algui_popup.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace algui_lib::detail {

namespace {

// ============================================================================
// 农历与文件/字体/消息对话框全局命令实现（槽位 107..112, 153..155）
// ============================================================================

// 107: 公历转农历(年, 月, 日, [格式]) -> 文本型
void cmd_solar_to_lunar(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t y = arg_int(args, count, 0, 2026);
    const int32_t m = arg_int(args, count, 1, 1);
    const int32_t d = arg_int(args, count, 2, 1);
    const int32_t fmt = arg_int(args, count, 3, 0);
    alg_lunar_date ld{};
    if (!algui_date_to_lunar(y, m, d, &ld)) {
        out->m_pText = edk::host::clone_text("");
        return;
    }
    std::string res;
    switch (fmt) {
    case 1: {
        const char* sp = std::strchr(ld.full_label_utf8, ' ');
        res = sp ? std::string(sp + 1) : std::string(ld.day_label_utf8);
        break;
    }
    case 2:
        res = ld.day_label_utf8;
        break;
    case 3:
        res = std::string(ld.ganzhi_utf8) + ld.zodiac_utf8 + "年";
        break;
    case 4: {
        char buf[640];
        std::snprintf(buf, sizeof(buf),
            "{\"lunarYear\":%d,\"lunarMonth\":%d,\"lunarDay\":%d,\"isLeap\":%s,"
            "\"weekday\":%d,\"monthDays\":%d,\"yearDays\":%d,"
            "\"solarTerm\":%d,\"solarTermName\":\"%s\",\"isFestival\":%s,\"festival\":\"%s\","
            "\"ganzhi\":\"%s\",\"zodiac\":\"%s\",\"monthLabel\":\"%s\",\"lunarDayText\":\"%s\","
            "\"dayLabel\":\"%s\",\"fullLabel\":\"%s\"}",
            ld.lunar_year, ld.lunar_month, ld.lunar_day, ld.is_leap ? "true" : "false",
            ld.weekday, ld.month_days, ld.year_days,
            ld.solar_term, ld.solar_term_utf8, ld.is_festival ? "true" : "false", ld.festival_utf8,
            ld.ganzhi_utf8, ld.zodiac_utf8, ld.month_label_utf8, ld.lunar_day_utf8,
            ld.day_label_utf8, ld.full_label_utf8);
        res = buf;
        break;
    }
    default:
        res = ld.full_label_utf8;
        break;
    }
    out->m_pText = edk::host::clone_text(res);
}

// 153: 农历转公历(农历年, 农历月, 农历日, [是否闰月]) -> 文本型 ("YYYY-MM-DD"，无效返回空)
void cmd_lunar_to_solar(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t ly = arg_int(args, count, 0, 2026);
    const int32_t lm = arg_int(args, count, 1, 1);
    const int32_t ld = arg_int(args, count, 2, 1);
    const int32_t is_leap = arg_bool(args, count, 3, false) ? 1 : 0;
    int32_t y = 0, m = 0, d = 0;
    if (!algui_lunar_to_date(ly, lm, ld, is_leap, &y, &m, &d)) {
        out->m_pText = edk::host::clone_text("");
        return;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
    out->m_pText = edk::host::clone_text(buf);
}

// 154: 取农历闰月(农历年) -> 整数型 (1..12，无闰月返回 0)
void cmd_lunar_leap_month(Value* out, int count, Value* args) {
    if (!out) return;
    out->m_int = algui_lunar_leap_month(arg_int(args, count, 0, 2026));
}

// 155: 取农历月天数(农历年, 农历月, [是否闰月]) -> 整数型 (29 或 30，无效返回 0)
void cmd_lunar_month_days(Value* out, int count, Value* args) {
    if (!out) return;
    const int32_t ly = arg_int(args, count, 0, 2026);
    const int32_t lm = arg_int(args, count, 1, 1);
    const int32_t is_leap = arg_bool(args, count, 2, false) ? 1 : 0;
    out->m_int = algui_lunar_month_days(ly, lm, is_leap);
}

// 内部通用文件/保存/目录对话框实现（基于 algui.file_dialog + 独立模态窗口）
std::string run_file_dialog_common(int32_t mode, const char* title, const char* init_dir,
                                   const char* filters, const char* init_file, const char* def_ext) {
    auto rt = acquire_canvas_rt();
    if (!rt) return {};

    struct FileDlgResultBox {
        std::string path;
        alg_window win = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<FileDlgResultBox>();

    const std::string s_title = (title && *title)
        ? std::string(title)
        : (mode == ALGUI_FILE_DLG_SAVE ? "保存文件"
           : (mode == ALGUI_FILE_DLG_FOLDER ? "选择文件夹" : "打开文件"));
    const std::string s_dir = init_dir ? init_dir : "";
    const std::string s_filters = filters ? filters : "";
    const std::string s_file = init_file ? init_file : "";
    const std::string s_ext = def_ext ? def_ext : "";

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        uint32_t ofn_flags = ALG_OFN_HIDEREADONLY;
        if (mode == ALGUI_FILE_DLG_OPEN) ofn_flags |= ALG_OFN_FILEMUSTEXIST;
        else if (mode == ALGUI_FILE_DLG_SAVE) ofn_flags |= ALG_OFN_OVERWRITEPROMPT;
        else ofn_flags |= ALG_OFN_PATHMUSTEXIST;

        int32_t w = 680, h = 440;
        algui_file_dialog_measure(ofn_flags, &w, &h);
        w = std::clamp(w, 560, 820);
        h = std::clamp(h, 380, 560);

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = s_title.c_str();
        wd.width = w;
        wd.height = h;
        wd.flags = ALG_WINDOW_RESIZABLE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{245, 247, 250, 255});

        alg_widget root = alg_window_root(dwin);
        alg_file_dialog_desc fdd{};
        fdd.struct_size = sizeof(fdd);
        fdd.mode = mode;
        fdd.flags = ofn_flags;
        fdd.title_utf8 = s_title.c_str();
        fdd.initial_dir_utf8 = s_dir.empty() ? nullptr : s_dir.c_str();
        fdd.initial_file_utf8 = s_file.empty() ? nullptr : s_file.c_str();
        fdd.filters_utf8 = s_filters.empty() ? nullptr : s_filters.c_str();
        fdd.filter_index = 0;
        fdd.default_ext_utf8 = s_ext.empty() ? nullptr : s_ext.c_str();
        fdd.view_mode = -1;

        auto* box_ptr = new std::shared_ptr<FileDlgResultBox>(box);
        alg_widget fd = algui_file_dialog_create(
            root, &fdd,
            [](alg_widget, const alg_file_dialog_result* res, void* u) {
                auto* holder = static_cast<std::shared_ptr<FileDlgResultBox>*>(u);
                if (!holder || !*holder) return;
                auto b = *holder;
                if (res && res->accepted && res->path_utf8[0] != '\0') {
                    b->path = res->path_utf8;
                }
                if (!b->finished) {
                    b->finished = true;
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            box_ptr);
        if (!fd) {
            delete box_ptr;
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, alg_color{245, 247, 250, 255});
        alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, alg_color{24, 28, 36, 255});
        alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, alg_color{208, 214, 224, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_SURFACE, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_BUTTON_BG, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_ACCENT, alg_color{37, 99, 235, 255});
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_widget_set_bounds(fd, &rb);
        alg_window_on_resize(
            dwin,
            [](alg_window w, float, float, void* u) {
                if (alg_widget dlg = alg_widget_from_user(u)) {
                    const alg_rect r = alg_widget_get_bounds(alg_window_root(w));
                    alg_widget_set_bounds(dlg, &r);
                }
            },
            alg_widget_to_user(fd));
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* holder = static_cast<std::shared_ptr<FileDlgResultBox>*>(u);
                if (holder) {
                    auto b = *holder;
                    delete holder;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->finish) b->finish();
                    }
                }
            },
            box_ptr);
        alg_window_show(dwin);
        return true;
    });
    return box->path;
}

// 108: 打开文件框([标题], [初始目录], [过滤器], [默认文件名]) -> 文本型
void cmd_open_file_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_OPEN,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        arg_cstr(args, count, 2),
        arg_cstr(args, count, 3),
        nullptr);
    out->m_pText = edk::host::clone_text(p);
}

// 109: 保存文件框([标题], [初始目录], [过滤器], [默认文件名], [默认后缀]) -> 文本型
void cmd_save_file_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_SAVE,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        arg_cstr(args, count, 2),
        arg_cstr(args, count, 3),
        arg_cstr(args, count, 4));
    out->m_pText = edk::host::clone_text(p);
}

// 110: 选择目录框([标题], [初始目录]) -> 文本型
void cmd_select_folder_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    const std::string p = run_file_dialog_common(
        ALGUI_FILE_DLG_FOLDER,
        arg_cstr(args, count, 0),
        arg_cstr(args, count, 1),
        nullptr, nullptr, nullptr);
    out->m_pText = edk::host::clone_text(p);
}

// 111: 选择字体框([初始字体], [初始字号], [粗体], [斜体]) -> 文本型 ("字体名|字号|粗体|斜体|#RRGGBB")
void cmd_select_font_dialog(Value* out, int count, Value* args) {
    if (!out) return;
    auto rt = acquire_canvas_rt();
    if (!rt) { out->m_pText = edk::host::clone_text(""); return; }

    const char* init_fam = arg_cstr(args, count, 0);
    const int32_t init_pt = arg_int(args, count, 1, 12);
    const bool init_bold = arg_bool(args, count, 2, false);
    const bool init_italic = arg_bool(args, count, 3, false);

    struct FontBox {
        std::string result;
        alg_window win = 0;
        alg_widget popup = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<FontBox>();

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        int32_t fw = 480, fh = 380;
        algui_font_dialog_measure(&fw, &fh);
        fw = std::max(fw, 440);
        fh = std::max(fh, 340);

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = "选择字体";
        wd.width = fw;
        wd.height = fh;
        wd.flags = ALG_WINDOW_FIXED_SIZE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{245, 247, 250, 255});

        alg_widget root = alg_window_root(dwin);
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_popup_desc pd{};
        pd.struct_size = sizeof(pd);
        pd.owner = root;
        pd.x = rb.x; pd.y = rb.y;
        pd.w = rb.w;
        pd.h = rb.h;
        pd.close_on_outside = 0;
        alg_widget panel = algui_popup_open(&pd);
        if (!panel) {
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, alg_color{0, 0, 0, 0});
        box->popup = panel;

        alg_font_desc fd{};
        fd.struct_size = sizeof(fd);
        if (init_fam && *init_fam) {
            const size_t n = std::min(sizeof(fd.family_utf8) - 1, std::strlen(init_fam));
            std::memcpy(fd.family_utf8, init_fam, n);
        }
        fd.point_size10 = std::clamp(init_pt, 6, 144) * 10;
        fd.weight = init_bold ? 700 : 400;
        fd.italic = init_italic ? 1 : 0;
        fd.color = alg_color{24, 28, 36, 255};
        fd.flags = ALG_FONT_EFFECTS | ALG_FONT_CHINESE_SIZE;

        auto* holder = new std::shared_ptr<FontBox>(box);
        alg_widget dlg = algui_font_dialog_create(
            panel, &fd,
            [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
                auto* h = static_cast<std::shared_ptr<FontBox>*>(u);
                if (!h || !*h) return;
                auto b = *h;
                if (ev == ALGUI_FONT_DIALOG_OK && res) {
                    char buf[256];
                    std::snprintf(buf, sizeof(buf), "%s|%d|%d|%d|#%02X%02X%02X",
                                  res->family_utf8,
                                  std::max(1, res->point_size10 / 10),
                                  res->weight >= 600 ? 1 : 0,
                                  res->italic ? 1 : 0,
                                  unsigned(res->color.r), unsigned(res->color.g), unsigned(res->color.b));
                    b->result = buf;
                }
                if (ev != ALGUI_FONT_DIALOG_APPLY && !b->finished) {
                    b->finished = true;
                    if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            holder);
        if (!dlg) {
            delete holder;
            algui_popup_close(panel);
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_bounds(dlg, &rb);
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* h = static_cast<std::shared_ptr<FontBox>*>(u);
                if (h) {
                    auto b = *h;
                    delete h;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                        if (b->finish) b->finish();
                    }
                }
            },
            holder);
        alg_window_show(dwin);
        return true;
    });
    out->m_pText = edk::host::clone_text(box->result);
}

// 112: 弹出消息框(主标题, [正文内容], [窗口标题], [按钮组合], [展开详情], [勾选提示]) -> 整数型
void cmd_message_dialog(Value* out, int count, Value* args) {
    int32_t clicked = 0;
    auto rt = acquire_canvas_rt();
    const char* instruction = arg_cstr(args, count, 0);
    const char* content = arg_cstr(args, count, 1);
    const char* title = arg_cstr(args, count, 2);
    const int32_t btn_preset = arg_int(args, count, 3, 1);
    const char* expanded = arg_cstr(args, count, 4);
    const char* verify = arg_cstr(args, count, 5);

    int32_t common_btns = ALG_MDLG_BUTTON_OK;
    int32_t cancel_id = ALG_MDLG_BUTTON_OK;
    switch (btn_preset) {
    case 0:
    case 1: common_btns = ALG_MDLG_BUTTON_OK; cancel_id = ALG_MDLG_BUTTON_OK; break;
    case 2: common_btns = ALG_MDLG_BUTTON_OK | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    case 3: common_btns = ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO; cancel_id = ALG_MDLG_BUTTON_NO; break;
    case 4: common_btns = ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    case 5: common_btns = ALG_MDLG_BUTTON_RETRY | ALG_MDLG_BUTTON_CANCEL; cancel_id = ALG_MDLG_BUTTON_CANCEL; break;
    default:
        common_btns = btn_preset;
        cancel_id = (btn_preset & ALG_MDLG_BUTTON_CANCEL) ? ALG_MDLG_BUTTON_CANCEL : 0;
        break;
    }

    struct MsgBox {
        int32_t button_id = 0;
        alg_window win = 0;
        alg_widget popup = 0;
        std::function<void()> finish;
        bool finished = false;
    };
    auto box = std::make_shared<MsgBox>();

    const std::string s_inst = instruction ? instruction : "提示";
    const std::string s_body = content ? content : "";
    const std::string s_title = (title && *title) ? title : "提示";
    const std::string s_exp = expanded ? expanded : "";
    const std::string s_ver = verify ? verify : "";

    run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
        box->finish = std::move(finish);
        const int32_t dw = 400;
        int32_t dh = (!s_exp.empty() || !s_ver.empty()) ? 216 : (!s_body.empty() ? 160 : 108);
        if (!s_body.empty()) {
            int32_t lines = 1;
            for (char ch : s_body) if (ch == '\n') ++lines;
            if (lines > 3) dh = std::clamp(dh + (lines - 3) * 20, dh, 460);
        }

        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.title_utf8 = s_title.c_str();
        wd.width = dw;
        wd.height = dh;
        wd.flags = ALG_WINDOW_FIXED_SIZE | ALG_WINDOW_MODAL;
        wd.owner = owner;
        alg_window dwin = alg_window_create(eng, &wd);
        if (!dwin) return false;
        box->win = dwin;
        alg_window_set_background_color(dwin, alg_color{255, 255, 255, 255});

        alg_widget root = alg_window_root(dwin);
        const alg_rect rb = alg_widget_get_bounds(root);
        alg_popup_desc pd{};
        pd.struct_size = sizeof(pd);
        pd.owner = root;
        pd.x = rb.x; pd.y = rb.y;
        pd.w = rb.w;
        pd.h = rb.h;
        pd.close_on_outside = 0;
        alg_widget panel = algui_popup_open(&pd);
        if (!panel) {
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, alg_color{0, 0, 0, 0});
        box->popup = panel;

        alg_message_dialog_desc md{};
        md.struct_size = sizeof(md);
        md.title = nullptr;
        md.instruction = s_inst.c_str();
        md.content = s_body.empty() ? nullptr : s_body.c_str();
        md.common_buttons = common_btns;
        md.cancel_button_id = cancel_id;
        md.expanded_text = s_exp.empty() ? nullptr : s_exp.c_str();
        md.verification_text = s_ver.empty() ? nullptr : s_ver.c_str();

        alg_widget dlg = algui_message_dialog_create(panel, &md);
        if (!dlg) {
            algui_popup_close(panel);
            alg_window_destroy(dwin);
            return false;
        }
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_W, rb.w, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MAX_W, rb.w, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_H, rb.h, ALG_STYLE_ANY_STATE);
        alg_widget_set_bounds(dlg, &rb);
        alg_widget_set_focus(dlg);

        auto* holder = new std::shared_ptr<MsgBox>(box);
        algui_message_dialog_on_result(
            dlg,
            [](alg_widget, int32_t ev, int32_t value, void* u) {
                if (ev != ALG_MDLG_EVENT_BUTTON_CLICKED) return;
                auto* h = static_cast<std::shared_ptr<MsgBox>*>(u);
                if (!h || !*h) return;
                auto b = *h;
                b->button_id = value;
                if (!b->finished) {
                    b->finished = true;
                    b->popup = 0; // mdlg_finish 自动关闭顶层弹层
                    if (b->win) alg_window_request_close(b->win);
                    if (b->finish) b->finish();
                }
            },
            holder);
        alg_window_on_close(
            dwin,
            [](alg_window, void* u) {
                auto* h = static_cast<std::shared_ptr<MsgBox>*>(u);
                if (h) {
                    auto b = *h;
                    delete h;
                    if (b && !b->finished) {
                        b->finished = true;
                        if (b->popup) { algui_popup_close(b->popup); b->popup = 0; }
                        if (b->finish) b->finish();
                    }
                }
            },
            holder);
        alg_window_show(dwin);
        return true;
    });
    clicked = box->button_id;
    if (out) out->m_int = clicked;
}

#ifndef __E_STATIC_LIB
constexpr auto kOptArg = kOpt;
constexpr auto& kHandleElement = kOpaqueHandleField;

constexpr abi::arg_info lunar_args[]{
    arg("公历年", abi::sdt_int, "公历年份（1900..2100）"),
    arg("公历月", abi::sdt_int, "公历月份（1..12）"),
    arg("公历日", abi::sdt_int, "公历日期（1..31）"),
    arg("输出格式", abi::sdt_int, "0=完整农历（默认）, 1=月日, 2=日历副标(含节日节气), 3=干支生肖, 4=JSON", kOptArg),
};

constexpr abi::arg_info lunar_to_solar_args[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
    arg("农历月", abi::sdt_int, "农历月份（1..12）"),
    arg("农历日", abi::sdt_int, "农历日期（1..30）"),
    arg("是否闰月", abi::sdt_bool, "是否按该年对应闰月换算，默认假", kOptArg),
};

constexpr abi::arg_info lunar_year_arg[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
};

constexpr abi::arg_info lunar_month_days_args[]{
    arg("农历年", abi::sdt_int, "农历年份（1900..2100）"),
    arg("农历月", abi::sdt_int, "农历月份（1..12）"),
    arg("是否闰月", abi::sdt_bool, "是否查询闰月天数，默认假", kOptArg),
};

constexpr abi::arg_info open_file_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“打开文件”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
    arg("过滤器", abi::sdt_text, "以 | 分隔，如“文本文件|*.txt|所有文件|*.*”", kOptArg),
    arg("默认文件名", abi::sdt_text, "可省略", kOptArg),
};

constexpr abi::arg_info save_file_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“保存文件”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
    arg("过滤器", abi::sdt_text, "以 | 分隔，如“JSON 文件|*.json|所有文件|*.*”", kOptArg),
    arg("默认文件名", abi::sdt_text, "可省略", kOptArg),
    arg("默认扩展名", abi::sdt_text, "不含前导点，如 json", kOptArg),
};

constexpr abi::arg_info select_folder_args[]{
    arg("对话框标题", abi::sdt_text, "可省略，默认“选择文件夹”", kOptArg),
    arg("初始目录", abi::sdt_text, "可省略，默认当前目录", kOptArg),
};

constexpr abi::arg_info select_font_args[]{
    arg("初始字体", abi::sdt_text, "可省略，使用系统默认字体", kOptArg),
    arg("初始字号", abi::sdt_int, "字号（点），默认 12", kOptArg),
    arg("粗体", abi::sdt_bool, "默认假", kOptArg),
    arg("斜体", abi::sdt_bool, "默认假", kOptArg),
};

constexpr abi::arg_info message_dlg_args[]{
    arg("主标题", abi::sdt_text, "醒目的主提示语句"),
    arg("正文内容", abi::sdt_text, "详细说明文本，可省略", kOptArg),
    arg("窗口标题", abi::sdt_text, "对话框窗口标题，可省略", kOptArg),
    arg("按钮组合", abi::sdt_int, "1=确定, 2=确定+取消, 3=是+否, 4=是+否+取消, 5=重试+取消", kOptArg),
    arg("展开详情", abi::sdt_text, "可折叠的附加详细信息，可省略", kOptArg),
    arg("勾选提示", abi::sdt_text, "底部复选框文字，可省略", kOptArg),
};

constexpr int32_t kPopupMenuMethodIndices[]{121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132};
constexpr int32_t kSubWindowMethodIndices[]{
    133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 161, 162
};
#endif

} // namespace

#ifndef __E_STATIC_LIB
void append_desktop_ext_object_types(std::vector<abi::lib_data_type_info>& out) {
    const auto obj_state = static_cast<abi::DataTypeState>(abi::dt_os(platforms));

    // 类型 4：弹出菜单 (PopupMenu)
    abi::lib_data_type_info dt_menu{};
    dt_menu.m_szName = "弹出菜单";
    dt_menu.m_szEgName = "PopupMenu";
    dt_menu.m_szExplain = "跨平台多级右键/上下文弹出菜单对象（支持快捷键、勾选、禁用、子菜单与同步/异步点选）";
    dt_menu.m_dwState = obj_state;
    dt_menu.m_nCmdCount = static_cast<int32_t>(sizeof(kPopupMenuMethodIndices) / sizeof(kPopupMenuMethodIndices[0]));
    dt_menu.m_pnCmdsIndex = const_cast<int32_t*>(kPopupMenuMethodIndices);
    dt_menu.m_nElementCount = 1;
    dt_menu.m_pElementBegin = const_cast<abi::lib_data_type_element*>(kHandleElement);
    out.push_back(dt_menu);

    // 类型 5：子窗口 (SubWindow)
    abi::lib_data_type_info dt_sub{};
    dt_sub.m_szName = "子窗口";
    dt_sub.m_szEgName = "SubWindow";
    dt_sub.m_szExplain = "跨平台次级窗口与模态弹窗对象（支持 JSON+CSS 声明式界面、组件属性读写、事件绑定与模态等待）";
    dt_sub.m_dwState = obj_state;
    dt_sub.m_nCmdCount = static_cast<int32_t>(sizeof(kSubWindowMethodIndices) / sizeof(kSubWindowMethodIndices[0]));
    dt_sub.m_pnCmdsIndex = const_cast<int32_t*>(kSubWindowMethodIndices);
    dt_sub.m_nElementCount = 1;
    dt_sub.m_pElementBegin = const_cast<abi::lib_data_type_element*>(kHandleElement);
    out.push_back(dt_sub);
}
#endif

} // namespace algui_lib::detail

using namespace algui_lib::detail;

EDK_DEFINE_NAMED_RAW_CMD(Algui, 107, algui_solar_to_lunar, cmd_solar_to_lunar,
    command("公历转农历", "SolarToLunar", "将 1900-2100 年公历日期转换为精确农历、干支生肖、二十四节气与传统节日。", abi::sdt_text, 4, lunar_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 108, algui_open_file_dialog, cmd_open_file_dialog,
    command("打开文件框", "OpenFileDialog", "弹出跨平台打开文件选择对话框，返回选中文件完整路径（取消返回空文本）。", abi::sdt_text, 4, open_file_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 109, algui_save_file_dialog, cmd_save_file_dialog,
    command("保存文件框", "SaveFileDialog", "弹出跨平台保存文件对话框，返回保存目标路径（取消返回空文本）。", abi::sdt_text, 5, save_file_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 110, algui_select_folder_dialog, cmd_select_folder_dialog,
    command("选择目录框", "SelectFolderDialog", "弹出跨平台文件夹选择对话框，返回选中目录路径（取消返回空文本）。", abi::sdt_text, 2, select_folder_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 111, algui_select_font_dialog, cmd_select_font_dialog,
    command("选择字体框", "SelectFontDialog", "弹出跨平台字体选择对话框，确认返回“字体名|字号|粗体|斜体|#RRGGBB”（取消返回空文本）。", abi::sdt_text, 4, select_font_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 112, algui_message_dialog, cmd_message_dialog,
    command("弹出消息框", "MessageDialog", "弹出跨平台增强任务消息框（支持主标题、正文、展开详情与勾选框），返回点击按钮 ID。", abi::sdt_int, 6, message_dlg_args))

EDK_DEFINE_NAMED_RAW_CMD(Algui, 153, algui_lunar_to_solar, cmd_lunar_to_solar,
    command("农历转公历", "LunarToSolar", "将 1900-2100 年间农历日期反向换算为公历日期文本（YYYY-MM-DD），无此日期返回空文本。", abi::sdt_text, 4, lunar_to_solar_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 154, algui_lunar_leap_month_cmd, cmd_lunar_leap_month,
    command("取农历闰月", "GetLunarLeapMonth", "返回指定农历年的闰月月份（1..12），无闰月或越界返回 0。", abi::sdt_int, 1, lunar_year_arg))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 155, algui_lunar_month_days_cmd, cmd_lunar_month_days,
    command("取农历月天数", "GetLunarMonthDays", "返回指定农历年月的天数（29 或 30），无效或无对应闰月返回 0。", abi::sdt_int, 3, lunar_month_days_args))
