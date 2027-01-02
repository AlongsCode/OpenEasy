#include "ide_chrome_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide {

namespace chrome_detail {

void build_property_panel(IdeApp& app) {
    // 左侧属性面板（对象下拉 + 属性表 + 事件下拉，同步 .fne 属性）
    auto& d_prop = mount_ide_decl_panel(app, app.slot_prop, kPropertyPanelJson);
    app.prop_target = d_prop.find("prop_target");
    app.prop_grid = d_prop.find("prop_grid");
    auto& ds = ensure_designer_subsystem(app);
    ds.prop_event = d_prop.find("prop_event");
    if (ds.prop_event) {
        alg_widget_set_style_number(ds.prop_event, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(ds.prop_event, ALGUI_STYLE_COMBO_POPUP_ITEMS, 12.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(ds.prop_event, ALGUI_STYLE_COMBO_POPUP_H, 320.0f, ALG_STYLE_ANY_STATE);
        algui_combo_box_on_dropdown(ds.prop_event, [](alg_widget, void* u) -> int32_t {
            refresh_prop_event_combo(*static_cast<IdeApp*>(u));
            return 0;
        }, &app);
        algui_combo_box_on_change(ds.prop_event, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto& ads = ensure_designer_subsystem(a);
            if (ads.prop_event_syncing || idx <= 0) return;
            const size_t ev_i = static_cast<size_t>(idx - 1);
            if (ev_i < ads.prop_event_options.size()) {
                const auto ev = ads.prop_event_options[ev_i];
                if (!ev.is_separator) {
                    (void)open_or_create_unit_event(a, a.selected_live_unit, ev);
                }
            }
            ads.prop_event_syncing = true;
            algui_combo_box_set_selected(ads.prop_event, 0);
            ads.prop_event_syncing = false;
        }, &app);
    }
    if (app.fne_host.core_loaded()) {
        algui_combo_box_on_change(app.prop_target, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (!a.prop_target_syncing && !is_project_windowless(a) && idx >= 0) {
                if (const auto* ads = find_designer_subsystem(a); ads && ads->prop_target_has_multi_header) {
                    if (idx == 0) return; // 保持当前多选公共属性视图
                    const size_t uidx = static_cast<size_t>(idx - 1);
                    if (uidx == 0) select_designer_units(a, {}, 0);
                    else select_designer_units(a, {uidx}, uidx);
                    return;
                }
                const size_t uidx = static_cast<size_t>(idx);
                if (uidx == 0) a.selected_live_units.clear();
                else a.selected_live_units = {uidx};
                populate_fne_property_grid(a, uidx);
                const auto& units = active_designer(a).units(a);
                if (uidx < units.size()) {
                    const auto& lu = units[uidx];
                    show_unit_type_hint(a, lu.data_type, lu.type_name);
                }
                if (is_active_tab_form(a)) refresh_locate_toolbar(a);
                sync_toolbar_state(a);
                sync_statusbar_context_only(a);
                if (a.designer_canvas) alg_widget_invalidate(a.designer_canvas);
            }
        }, &app);
        algui::PropertyGrid(app.prop_grid).vs2026_dark_theme().row_height(20.0f).name_width(82.0f)
            .on_change([](alg_widget, int32_t row, const char* val, uint32_t col, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                (void)apply_prop_grid_value_change(a, row, val ? std::string(val) : std::string{}, col);
            }, &app);
        algui_prop_grid_on_select(app.prop_grid, [](alg_widget, int32_t row, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (row < 0 || static_cast<size_t>(row) >= a.live_props.size()) return;
            const auto& p = a.live_props[static_cast<size_t>(row)];
            const auto& designer = active_designer(a);
            const auto& units = designer.units(a);
            std::string hint;
            const core::SdkTypeMeta* hint_tm = nullptr;
            const core::SdkPropertyMeta* hint_sp = nullptr;
            if (p.index < 0 && p.name == "名称") {
                hint = "    属性“名称”：\n    当前组件在程序代码中引用的唯一标识符名称。\n";
            } else if (a.selected_live_unit < units.size()) {
                const auto& lu = units[a.selected_live_unit];
                const core::SdkTypeMeta* tm = a.sdk_meta.find_type_by_id(lu.data_type);
                if (!tm && !lu.type_name.empty()) tm = a.sdk_meta.find_type_by_name(lu.type_name);
                if (tm) {
                    for (const auto& sp : tm->properties) {
                        if (designer.kind() == DesignerKind::Win32 && !sp.is_element &&
                            sp.member_id == static_cast<uint32_t>(p.index + 1)) {
                            hint = core::format_lib_property_hint(*tm, sp, a.sdk_meta);
                            hint_tm = tm;
                            hint_sp = &sp;
                            break;
                        }
                    }
                    if (hint.empty()) {
                        for (const auto& sp : tm->properties) {
                            if (!sp.is_element && sp.name == p.name) {
                                hint = core::format_lib_property_hint(*tm, sp, a.sdk_meta);
                                hint_tm = tm;
                                hint_sp = &sp;
                                break;
                            }
                        }
                    }
                }
            }
            if (hint.empty() && !p.description.empty()) {
                hint = "    属性“" + p.name + "”：\n    " + p.description + "\n";
            }
            if (hint.empty() && !p.name.empty()) {
                static const std::pair<const char*, const char*> kHostPropHints[] = {
                    {"左边", "组件左边界相对于父容器客户区左边界的水平距离（单位：像素）。"},
                    {"顶边", "组件顶边界相对于父容器客户区顶边界的垂直距离（单位：像素）。"},
                    {"宽度", "组件的显示宽度（单位：像素）。"},
                    {"高度", "组件的显示高度（单位：像素）。"},
                    {"标记", "供用户在程序运行期间自由存取的附加文本信息。"},
                    {"可视", "指定组件在程序运行时是否可见。"},
                    {"禁止", "指定组件在程序运行时是否禁止响应用户输入事件。"},
                    {"鼠标指针", "指定鼠标移动到组件上方时显示的光标样式。"},
                };
                for (const auto& [pn, desc] : kHostPropHints) {
                    if (p.name == pn) {
                        hint = "    属性“" + p.name + "”：\n    " + desc + "\n";
                        break;
                    }
                }
            }
            if (!hint.empty()) {
                if (hint_tm && hint_sp) {
                    show_ide_hint_doc(a, hint, core::build_lib_property_table(*hint_tm, *hint_sp, a.sdk_meta),
                                      /*activate_tab=*/false, /*update_status=*/false);
                } else {
                    show_ide_hint(a, hint, /*activate_tab=*/false, /*update_status=*/false);
                }
            }
            if (is_debug_readonly(a)) {
                sync_status_and_title(a, "当前处于调试只读模式，结束调试后可修改属性");
            } else if (designer.kind() == DesignerKind::Universal && !designer.is_editable(a) && a.universal.preview) {
                sync_status_and_title(a, "当前处于预览模式（属性只读）· 点击画布左上「设计」即可直接编辑属性");
            }
        }, &app);
        algui_prop_grid_on_action(app.prop_grid, [](alg_widget, int32_t row, void* u) {
            handle_prop_grid_action(*static_cast<IdeApp*>(u), row);
        }, &app);
        refresh_prop_target_combo(app, 0);
    } else {
        algui::ComboBox(app.prop_target).add("_启动窗口 (窗口)").add("窗口程序集_启动窗口").select(0);
        if (ds.prop_event) algui::ComboBox(ds.prop_event).add("选择加入事件处理子程序...").select(0);
        algui::PropertyGrid(app.prop_grid).vs2026_dark_theme().row_height(20.0f).name_width(78.0f)
            .on_change([](alg_widget, int32_t row, const char* val, uint32_t col, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                const std::string v = val ? val : "";
                if (is_debug_readonly(a)) return;
                if (row == 2) a.form_title = v;
                else if (row == 3) a.form_x = std::clamp(std::atoi(v.c_str()), 4, 240);
                else if (row == 4) a.form_y = std::clamp(std::atoi(v.c_str()), 4, 180);
                else if (row == 5) a.form_w = std::clamp(std::atoi(v.c_str()), 180, 4096);
                else if (row == 6) a.form_h = std::clamp(std::atoi(v.c_str()), 120, 4096);
                else if (row == 8 && col != ALGUI_PROP_COLOR_DEFAULT) ensure_designer_subsystem(a).form_bg_rgb = col & 0xFFFFFFu;
                else if (row == 12) {
                    a.show_grid = (v == "真");
                    if (a.code_editor) algui::CodeEditor(a.code_editor).show_grid(a.show_grid);
                }
                sync_native_form(a);
                log_out(a, ALG_CONSOLE_INFO, "属性更新 [行 " + std::to_string(row) + "] → " + v);
            }, &app);
    }
    if (app.prop_grid) {
        algui_prop_grid_on_context_menu(
            app.prop_grid,
            [](alg_widget, int32_t row, float wx, float wy, void* u) -> int32_t {
                return show_prop_grid_context_menu(*static_cast<IdeApp*>(u), row, wx, wy);
            },
            &app);
    }
}

} // namespace chrome_detail

// ---- 属性表交互与读写助手 --------------------------------------------------

bool read_binary_file_bytes(const std::string& path_utf8, std::vector<uint8_t>& out,
                            size_t max_bytes) {
    out.clear();
    if (path_utf8.empty()) return false;
    std::ifstream ifs(core::utf8_to_fs_path(path_utf8), std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    const std::streamoff sz = ifs.tellg();
    if (sz < 0 || static_cast<size_t>(sz) > max_bytes) return false;
    out.resize(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(out.data()), sz)) {
        out.clear();
        return false;
    }
    return true;
}

bool apply_prop_grid_blob_change(IdeApp& app, int32_t row, const std::vector<uint8_t>& blob,
                                 const char* verb_utf8) {
    if (is_debug_readonly(app)) return false;
    const auto* ds = find_designer_subsystem(app);
    if (!ds || row < 0 || static_cast<size_t>(row) >= ds->live_prop_bindings.size()) return false;
    const auto bind = ds->live_prop_bindings[static_cast<size_t>(row)];
    if (bind.targets.empty()) return false;
    const auto& p = bind.item;

    const std::string action_lbl = (bind.targets.size() > 1u ? "批量" : "") +
        std::string(verb_utf8 && verb_utf8[0] ? verb_utf8 : "修改属性 ") + p.name;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, action_lbl.c_str(), before_st);

    size_t applied = 0;
    bool recreated_any = false;
    std::string last_tip;
    for (const auto& [uidx, pidx] : bind.targets) {
        std::string tip;
        bool rec = false;
        if (app.fne_host.set_unit_property_blob(uidx, pidx, blob, &tip, &rec)) {
            ++applied;
            recreated_any = recreated_any || rec;
            if (!tip.empty()) last_tip = tip;
        }
    }
    if (applied == 0u) {
        log_out(app, ALG_CONSOLE_WARN, "属性 [" + p.name + "] 二进制写入被拒绝");
        return false;
    }
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    refresh_designer_frame(app);
    populate_fne_property_grid(app, app.selected_live_unit);
    const std::string summary = blob.empty()
        ? "(无)"
        : fne_codec::format_binary_prop_summary(blob.data(), blob.size(), p.kind);
    std::string msg = (applied > 1u ? ("已批量更新 " + std::to_string(applied) + " 个组件属性 [")
                                    : std::string("属性写回 [")) + p.name + "] -> " + summary;
    if (recreated_any) msg += " (已重建控件)";
    if (!last_tip.empty()) msg += " 提示: " + last_tip;
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}

bool is_prop_multiline_text_ellipsis(const FnePropertyItem& p) {
    namespace abi = edk::abi;
    if (p.is_readonly) return false;
    if (p.index == -1 || p.name == "名称" || p.extra_utf8 == "name") return false;
    if (p.extra_utf8 == "class" || p.extra_utf8 == "style.padding" || p.extra_utf8 == "style.margin") {
        return false;
    }
    if (p.kind == abi::PropertyKind::Text ||
        p.kind == abi::PropertyKind::QueryText ||
        p.kind == abi::PropertyKind::QuerySql) {
        return true;
    }
    if (p.kind == abi::PropertyKind::EditPickText && p.choices.empty()) {
        return true;
    }
    return false;
}

std::string format_prop_single_line_preview(std::string_view raw, size_t max_bytes) {
    if (raw.find('\n') == std::string_view::npos &&
        raw.find('\r') == std::string_view::npos &&
        raw.size() <= max_bytes) {
        return std::string(raw);
    }
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), max_bytes) + 8u);
    bool truncated = false;
    for (size_t i = 0; i < raw.size();) {
        if (raw[i] == '\r' || raw[i] == '\n') {
            if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') i += 2;
            else ++i;
            static constexpr std::string_view kNlMarker = " ↵ ";
            if (out.size() + kNlMarker.size() > max_bytes) {
                truncated = true;
                break;
            }
            out.append(kNlMarker);
            continue;
        }
        const unsigned char lead = static_cast<unsigned char>(raw[i]);
        size_t clen = 1u;
        if ((lead & 0xE0u) == 0xC0u) clen = 2u;
        else if ((lead & 0xF0u) == 0xE0u) clen = 3u;
        else if ((lead & 0xF8u) == 0xF0u) clen = 4u;
        if (i + clen > raw.size()) clen = raw.size() - i;
        if (out.size() + clen > max_bytes) {
            truncated = true;
            break;
        }
        out.append(raw.substr(i, clen));
        i += clen;
    }
    if (truncated) out += "...";
    return out;
}

std::string normalize_prop_text_newlines(std::string_view text, bool use_crlf) {
    std::string out;
    out.reserve(text.size() + (use_crlf ? 16u : 0u));
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (use_crlf) out += "\r\n";
            else out.push_back('\n');
        } else if (text[i] == '\n') {
            if (use_crlf) out += "\r\n";
            else out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

bool apply_prop_grid_value_change(IdeApp& app, int32_t row, const std::string& v, uint32_t col) {
    return active_designer(app).apply_property(app, row, v, col);
}

void invoke_unit_customize_property(IdeApp& app, size_t uidx, int32_t prop_index, const std::string& prop_name) {
    if (is_debug_readonly(app)) return;
    if (uidx >= app.fne_host.live_units().size()) return;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, ("定制属性 " + prop_name).c_str(), before_st);
    bool modified = false;
    const uintptr_t owner_hwnd = app.window
        ? reinterpret_cast<uintptr_t>(alg_window_native_handle(app.window))
        : 0u;
    if (app.fne_host.invoke_customize_dialog(uidx, prop_index, modified, owner_hwnd)) {
        if (modified && has_before) push_captured_designer_undo(app, std::move(before_st));
        if (modified) mark_active_form_tab_unsaved(app);
        const uint8_t bits = app.fne_host.bridge_bitness();
        log_out(app, ALG_CONSOLE_INFO,
                "已触发 " + (bits ? (std::to_string(bits) + " 位") : std::string("独立")) +
                "沙盒自定义属性弹窗 [" + prop_name + "] modified=" + (modified ? "true" : "false"));
        if (modified) sync_native_form(app);
        else refresh_designer_frame(app);
        populate_fne_property_grid(app, app.selected_live_unit);
        sync_status_and_title(app);
    } else {
        log_out(app, ALG_CONSOLE_WARN, "该支持库组件暂未提供自定义属性对话框 [" + prop_name + "]");
        sync_status_and_title(app, ("该组件暂未提供 [" + prop_name + "] 自定义设置对话框").c_str());
    }
}

void handle_prop_grid_action(IdeApp& app, int32_t row) {
    if (is_debug_readonly(app)) return;
    const auto* ds = find_designer_subsystem(app);
    if (!ds || row < 0 || static_cast<size_t>(row) >= ds->live_prop_bindings.size()) return;
    const auto bind = ds->live_prop_bindings[static_cast<size_t>(row)];
    if (bind.targets.empty()) return;
    const auto& p = bind.item;
    namespace abi = edk::abi;

    // 1) 支持库自定义模态对话框（UD_CUSTOMIZE，仅单选模式）
    // 延后到下一轮 UI 帧执行，避免在 WM_LBUTTONDOWN（SetCapture 持有期间）内同步进入
    // call_raw_modal 嵌套消息泵并重建 prop_grid 行表导致重入异常。
    if (p.is_customize) {
        if (bind.targets.size() != 1u) return;
        const auto [uidx, pidx] = bind.targets.front();
        std::string prop_name = p.name;
        defer_ui_task(app, [&app, uidx, pidx, prop_name = std::move(prop_name)]() {
            invoke_unit_customize_property(app, uidx, pidx, prop_name);
        });
        return;
    }

    // 2) 字体属性（UD_FONT -> 跨平台字体对话框，支持单选与多选批量设字体）
    if (p.kind == abi::PropertyKind::Font) {
        fne_codec::UnitFontSpec init_spec{};
        if (!bind.mixed && !p.extra_utf8.empty()) {
            (void)fne_codec::decode_unit_font_spec(p.extra_utf8, init_spec);
        }
        const std::string title = bind.targets.size() > 1u
            ? ("批量设置字体 (" + std::to_string(bind.targets.size()) + " 个组件)")
            : ("选择字体 - " + p.name);
        open_unit_font_dialog(
            app, title, init_spec,
            [&app, row](const fne_codec::UnitFontSpec& chosen) {
                (void)apply_prop_grid_value_change(
                    app, row, fne_codec::encode_unit_font_spec(chosen), ALGUI_PROP_COLOR_UNSET);
            },
            true);
        return;
    }

    // 2.5) 颜色属性（点击调色板底部“其它颜色...”触发自定义颜色选择器）
    if (p.kind == abi::PropertyKind::Color || p.kind == abi::PropertyKind::ColorBack ||
        p.kind == abi::PropertyKind::ColorTrans) {
        const std::string title = bind.targets.size() > 1u
            ? ("批量设置颜色 (" + std::to_string(bind.targets.size()) + " 个组件)")
            : ("选择颜色 - " + p.name);
        const uint32_t init_rgb = bind.mixed ? ALGUI_PROP_COLOR_UNSET : p.color_argb;
        open_ide_custom_color_dialog(
            app, title, init_rgb,
            [&app, row](uint32_t rgb, const std::string& hex_utf8) {
                (void)apply_prop_grid_value_change(app, row, hex_utf8, rgb);
            },
            true);
        return;
    }

    // 3) 文件名属性（UD_FILE_NAME -> 文本 + ... 文件选择框）
    if (p.kind == abi::PropertyKind::FileName) {
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_OPEN, ("选择文件 - " + p.name).c_str(),
            "所有文件 (*.*)|*.*",
            [&app, row](const std::string& path) {
                (void)apply_prop_grid_value_change(app, row, path, ALGUI_PROP_COLOR_UNSET);
            },
            true);
        return;
    }

    // 3.5) 文本型属性（UD_TEXT / QueryText / QuerySql / 无候选 EditPickText -> 弹出“请输入文本:”多行对话框）
    if (is_prop_multiline_text_ellipsis(p)) {
        const std::string init_txt = bind.mixed ? std::string{} : p.value_utf8;
        const DesignerKind dk = active_designer(app).kind();
        const std::string title = bind.targets.size() > 1u
            ? ("请输入文本: (批量 " + std::to_string(bind.targets.size()) + " 个组件)")
            : std::string("请输入文本:");
        const std::string prompt = bind.targets.size() > 1u
            ? ("批量编辑 " + std::to_string(bind.targets.size()) + " 个组件的属性「" + p.name + "」（支持回车换行与导入文本）：")
            : ("编辑属性「" + p.name + "」文本内容（支持回车换行与导入文本）：");
        open_long_text_dialog(
            app, true, nullptr, init_txt,
            [&app, row, dk](const std::string& lf_txt) {
                if (active_designer(app).kind() != dk) return;
                const std::string payload = normalize_prop_text_newlines(lf_txt, dk == DesignerKind::Win32);
                (void)apply_prop_grid_value_change(app, row, payload, ALGUI_PROP_COLOR_UNSET);
            },
            title, prompt);
        return;
    }

    // 4) 图片 / 图标 / 声音 / 组件光标 / 图片组（空时一步选文件，已有数据时弹“替换/清除”菜单）
    if (EdkFneHost::is_property_kind_blob_editable(p.kind)) {
        const char* dlg_title = "选择数据文件";
        const char* filters = "所有文件 (*.*)|*.*";
        switch (p.kind) {
            case abi::PropertyKind::Pic:
                dlg_title = "选择图片文件";
                filters = "图片文件 (*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.ico)|*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.ico|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Icon:
                dlg_title = "选择图标文件 (.ico)";
                filters = "图标文件 (*.ico)|*.ico|图片文件 (*.png;*.bmp)|*.png;*.bmp|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Cursor:
                dlg_title = "选择光标文件 (.cur / .ani)";
                filters = "光标文件 (*.cur;*.ani)|*.cur;*.ani|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Music:
                dlg_title = "选择声音文件";
                filters = "声音文件 (*.wav;*.mid;*.mp3;*.ogg)|*.wav;*.mid;*.mp3;*.ogg|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::ImageList:
                dlg_title = "选择图片组文件";
                filters = "图片文件 (*.bmp;*.png;*.jpg;*.gif;*.ico)|*.bmp;*.png;*.jpg;*.gif;*.ico|所有文件 (*.*)|*.*";
                break;
            default:
                break;
        }
        auto pick_file = [&app, row, dlg_title, filters]() {
            open_ide_file_dialog(
                app, ALGUI_FILE_DLG_OPEN, dlg_title, filters,
                [&app, row](const std::string& path) {
                    std::vector<uint8_t> bytes;
                    if (!read_binary_file_bytes(path, bytes) || bytes.empty()) {
                        log_out(app, ALG_CONSOLE_WARN, "读取属性文件失败: " + path);
                        return;
                    }
                    (void)apply_prop_grid_blob_change(app, row, bytes, "载入属性 ");
                },
                true);
        };
        const bool has_existing = bind.mixed || (!p.extra_utf8.empty() && p.extra_utf8 != "0");
        if (!has_existing) {
            pick_file();
            return;
        }
        alg_widget m = prepare_context_menu(app);
        if (!m) { pick_file(); return; }
        ctx_menu_add(app, -1, "从文件加载替换...", "", 0, pick_file);
        ctx_menu_add(app, -1, "清除当前内容 (无)", "", 0, [&app, row]() {
            (void)apply_prop_grid_blob_change(app, row, {}, "清除属性 ");
        });
        const alg_rect gb = alg_widget_get_bounds(app.prop_grid);
        const float px = gb.x + std::max(40.0f, gb.w - 28.0f);
        const float py = gb.y + std::clamp(static_cast<float>(row + 1) * 20.0f, 20.0f, std::max(24.0f, gb.h - 24.0f));
        (void)algui_menu_popup(m, px, py);
    }
}

} // namespace easycore_ide
