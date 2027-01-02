#include "ide_designer_provider.hpp"
#include "ide_designer_internal.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace easycore_ide {

void populate_fne_property_grid(IdeApp& app, size_t unit_index) {
    auto& designer = active_designer(app);
    if (!app.prop_grid || !app.fne_host.core_loaded()) return;
    const auto& live = designer.units(app);
    if (unit_index >= live.size()) return;

    auto& ds = ensure_designer_subsystem(app);
    const std::string prev_unit_name =
        (!app.live_props.empty() && app.live_props.front().name == "名称")
            ? app.live_props.front().value_utf8
            : std::string{};
    const size_t prev_unit_index = app.selected_live_unit;
    const bool prev_multi_mode = app.prop_grid_multi_mode;
    const int32_t prev_scroll_row = algui_prop_grid_scroll_row(app.prop_grid);
    const int32_t prev_sel_row = algui_prop_grid_selected(app.prop_grid);
    const char* prev_sel_cstr = (prev_sel_row >= 0) ? algui_prop_grid_row_name(app.prop_grid, prev_sel_row) : nullptr;
    const std::string prev_sel_name = prev_sel_cstr ? std::string(prev_sel_cstr) : std::string{};

    app.selected_live_unit = unit_index;
    app.live_props.clear();
    ds.live_prop_bindings.clear();

    // 收集当前多选有效子组件列表（>= 2 项时进入多选公共属性批量编辑模式）
    std::vector<size_t> multi_units;
    if (app.selected_live_units.size() >= 2u) {
        for (size_t idx : app.selected_live_units) {
            if (idx > 0 && idx < live.size() &&
                std::find(multi_units.begin(), multi_units.end(), idx) == multi_units.end()) {
                multi_units.push_back(idx);
            }
        }
    }
    app.prop_grid_multi_mode = (multi_units.size() >= 2u);

    if (app.prop_grid_multi_mode) {
        std::vector<std::vector<FnePropertyItem>> all_raw;
        if (designer.kind() == DesignerKind::Win32 && app.fne_host.is_bridged()) {
            if (!app.fne_host.read_units_properties_batch(multi_units, all_raw) ||
                all_raw.size() != multi_units.size()) {
                return;
            }
        } else {
            all_raw.reserve(multi_units.size());
            for (size_t uidx : multi_units) {
                std::vector<FnePropertyItem> props;
                if (!designer.read_properties(app, uidx, props)) return;
                all_raw.push_back(std::move(props));
            }
        }
        std::vector<std::vector<fne_codec::MultiPropInput>> all_in;
        all_in.reserve(all_raw.size());
        for (const auto& props : all_raw) {
            std::vector<fne_codec::MultiPropInput> in_row;
            in_row.reserve(props.size());
            for (const auto& p : props) {
                in_row.push_back(fne_codec::MultiPropInput{
                    p.index, p.kind, p.name, p.value_utf8, p.color_argb, p.is_customize, p.is_readonly
                });
            }
            all_in.push_back(std::move(in_row));
        }
        const auto common = fne_codec::intersect_multi_unit_properties(multi_units, all_in);
        app.live_props.reserve(common.size());
        ds.live_prop_bindings.reserve(common.size());
        for (const auto& row : common) {
            FnePropertyItem disp = all_raw.front()[row.primary_prop_pos];
            // 仅当全部选中组件均为只读时才将公共行置只读
            disp.is_readonly = !row.any_editable;
            if (row.mixed) {
                disp.extra_utf8.clear();
            }
            PropGridRowBinding bind{};
            bind.item = disp;
            bind.mixed = row.mixed;
            bind.targets = row.targets;
            app.live_props.push_back(disp);
            ds.live_prop_bindings.push_back(std::move(bind));
        }
    } else {
        std::vector<FnePropertyItem> props;
        if (!designer.read_properties(app, unit_index, props)) {
            algui_prop_grid_clear(app.prop_grid);
            return;
        }
        app.live_props.reserve(props.size());
        ds.live_prop_bindings.reserve(props.size());
        for (auto& p : props) {
            PropGridRowBinding bind{};
            bind.item = p;
            bind.mixed = false;
            bind.targets.emplace_back(unit_index, p.index);
            app.live_props.push_back(std::move(p));
            ds.live_prop_bindings.push_back(std::move(bind));
        }
    }

    namespace abi = edk::abi;
    algui_prop_grid_clear(app.prop_grid);
    for (const auto& bind : ds.live_prop_bindings) {
        const auto& p = bind.item;
        algui_prop_row_desc rd{};
        rd.struct_size = sizeof(rd);
        rd.name_utf8 = p.name.c_str();
        std::string val_disp = p.value_utf8;
        rd.description_utf8 = p.description.c_str();
        std::string opts_joined;
        bool editable_kind = EdkFneHost::is_property_kind_editable(p.kind) ||
                             EdkFneHost::is_property_kind_blob_editable(p.kind);

        switch (p.kind) {
            case abi::PropertyKind::Customize:
                rd.kind = ALGUI_PROP_ELLIPSIS;
                editable_kind = true;
                break;
            case abi::PropertyKind::Font:
            case abi::PropertyKind::Pic:
            case abi::PropertyKind::Icon:
            case abi::PropertyKind::Music:
            case abi::PropertyKind::ImageList:
                rd.kind = ALGUI_PROP_ELLIPSIS;
                editable_kind = true;
                if (bind.mixed) val_disp = "(多个值)";
                break;
            case abi::PropertyKind::FileName:
                rd.kind = ALGUI_PROP_TEXT_ELLIPSIS;
                editable_kind = true;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Cursor:
                if (!p.choices.empty()) {
                    for (size_t i = 0; i < p.choices.size(); ++i) {
                        if (i) opts_joined.push_back('\n');
                        opts_joined += p.choices[i];
                    }
                    rd.kind = ALGUI_PROP_ENUM;
                    rd.options_utf8 = opts_joined.c_str();
                    if (bind.mixed) val_disp.clear();
                } else {
                    rd.kind = ALGUI_PROP_ELLIPSIS;
                    if (bind.mixed) val_disp = "(多个值)";
                }
                editable_kind = true;
                break;
            case abi::PropertyKind::Bool:
                rd.kind = ALGUI_PROP_BOOL;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Int:
                rd.kind = ALGUI_PROP_INT;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Double:
            case abi::PropertyKind::DateTime:
                rd.kind = ALGUI_PROP_TEXT;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::PickInt:
            case abi::PropertyKind::PickSpecInt:
            case abi::PropertyKind::PickText:
            case abi::PropertyKind::EditPickText:
                if (!p.choices.empty()) {
                    for (size_t i = 0; i < p.choices.size(); ++i) {
                        if (i) opts_joined.push_back('\n');
                        opts_joined += p.choices[i];
                    }
                    rd.kind = ALGUI_PROP_ENUM;
                    rd.options_utf8 = opts_joined.c_str();
                    if (bind.mixed) val_disp.clear();
                } else if (is_prop_multiline_text_ellipsis(p)) {
                    const bool has_multiline_or_long = !bind.mixed &&
                        (p.value_utf8.find('\n') != std::string::npos ||
                         p.value_utf8.find('\r') != std::string::npos ||
                         p.value_utf8.size() > 512u);
                    rd.kind = has_multiline_or_long ? ALGUI_PROP_ELLIPSIS : ALGUI_PROP_TEXT_ELLIPSIS;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                } else {
                    rd.kind = ALGUI_PROP_TEXT;
                    if (bind.mixed) val_disp.clear();
                }
                break;
            case abi::PropertyKind::Color:
            case abi::PropertyKind::ColorTrans:
            case abi::PropertyKind::ColorBack:
                rd.kind = ALGUI_PROP_COLOR;
                rd.color_argb = bind.mixed ? ALGUI_PROP_COLOR_UNSET : p.color_argb;
                if (bind.mixed) val_disp = "(多个值)";
                if (p.kind == abi::PropertyKind::ColorTrans) {
                    rd.flags |= ALGUI_PROP_FLAG_COLOR_ALLOW_DEFAULT | ALGUI_PROP_FLAG_COLOR_TRANSPARENT;
                } else if (p.kind == abi::PropertyKind::ColorBack) {
                    rd.flags |= ALGUI_PROP_FLAG_COLOR_ALLOW_DEFAULT;
                }
                break;
            case abi::PropertyKind::Text:
            case abi::PropertyKind::QueryText:
            case abi::PropertyKind::QuerySql:
                if (is_prop_multiline_text_ellipsis(p)) {
                    const bool has_multiline_or_long = !bind.mixed &&
                        (p.value_utf8.find('\n') != std::string::npos ||
                         p.value_utf8.find('\r') != std::string::npos ||
                         p.value_utf8.size() > 512u);
                    rd.kind = has_multiline_or_long ? ALGUI_PROP_ELLIPSIS : ALGUI_PROP_TEXT_ELLIPSIS;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                } else {
                    rd.kind = ALGUI_PROP_TEXT;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                }
                break;
            default:
                rd.kind = ALGUI_PROP_TEXT;
                if (bind.mixed) val_disp.clear();
                else val_disp = format_prop_single_line_preview(p.value_utf8, 256u);
                break;
        }

        rd.value_utf8 = val_disp.c_str();
        if (is_debug_readonly(app) || p.is_readonly || !editable_kind) rd.flags |= ALGUI_PROP_FLAG_READ_ONLY;
        if (abi::HasFlag(p.state, abi::PropertyState::HasIndent)) rd.indent = 1;
        if (abi::HasFlag(p.state, abi::PropertyState::GroupLine)) rd.flags |= ALGUI_PROP_FLAG_GROUP_LINE;
        algui_prop_grid_add_row(app.prop_grid, &rd);
    }
    const bool same_target_refresh =
        (prev_unit_index == unit_index && prev_multi_mode == app.prop_grid_multi_mode &&
         (app.prop_grid_multi_mode || (!prev_unit_name.empty() && prev_unit_name == live[unit_index].name)));
    if (same_target_refresh) {
        int32_t restore_sel = -1;
        if (!prev_sel_name.empty()) {
            for (size_t i = 0; i < ds.live_prop_bindings.size(); ++i) {
                if (ds.live_prop_bindings[i].item.name == prev_sel_name) {
                    restore_sel = static_cast<int32_t>(i);
                    break;
                }
            }
        }
        if (restore_sel >= 0) {
            algui_prop_grid_set_selected(app.prop_grid, restore_sel);
        }
        if (prev_scroll_row > 0) {
            algui_prop_grid_set_scroll_row(app.prop_grid, prev_scroll_row);
        }
    }
    refresh_prop_event_combo(app);
}

void refresh_fne_property_grid_geometry(IdeApp& app) {
    auto& ds = ensure_designer_subsystem(app);
    if (!app.prop_grid || !app.fne_host.core_loaded() || ds.live_prop_bindings.empty()) {
        populate_fne_property_grid(app, app.selected_live_unit);
        return;
    }
    const auto& live = active_designer(app).units(app);
    bool updated_any = false;
    for (size_t row = 0; row < ds.live_prop_bindings.size(); ++row) {
        auto& bind = ds.live_prop_bindings[row];
        const int32_t pidx = bind.item.index;
        if (pidx < 0 || pidx > 3 || bind.targets.empty()) continue;
        bool valid_all = true;
        bool mixed = false;
        int32_t first_val = 0;
        for (size_t ti = 0; ti < bind.targets.size(); ++ti) {
            const size_t uidx = bind.targets[ti].first;
            if (uidx >= live.size()) {
                valid_all = false;
                break;
            }
            const auto& u = live[uidx];
            const int32_t val = (pidx == 0) ? u.left
                              : (pidx == 1) ? u.top
                              : (pidx == 2) ? u.width
                                            : u.height;
            if (ti == 0) first_val = val;
            else if (val != first_val) mixed = true;
        }
        if (!valid_all) {
            populate_fne_property_grid(app, app.selected_live_unit);
            return;
        }
        bind.mixed = mixed;
        const std::string text = mixed ? std::string() : std::to_string(first_val);
        if (!mixed) {
            bind.item.value_utf8 = text;
            if (row < app.live_props.size()) app.live_props[row].value_utf8 = text;
        }
        algui_prop_grid_set_value(app.prop_grid, static_cast<int32_t>(row), text.c_str());
        updated_any = true;
    }
    if (!updated_any) {
        populate_fne_property_grid(app, app.selected_live_unit);
    }
}

CompIcon guess_extra_unit_icon(const std::string& name) {
    if (name.find("容器") != std::string::npos || name.find("画板") != std::string::npos) return CompIcon::Canvas;
    if (name.find("分组") != std::string::npos) return CompIcon::GroupBox;
    if (name.find("选择框") != std::string::npos || name.find("复选") != std::string::npos) return CompIcon::CheckBox;
    if (name.find("开关") != std::string::npos) return CompIcon::HScroll;
    if (name.find("单选") != std::string::npos) return CompIcon::Radio;
    if (name.find("组合") != std::string::npos) return CompIcon::ComboBox;
    if (name.find("数字") != std::string::npos) return CompIcon::VScroll;
    if (name.find("树") != std::string::npos) return CompIcon::LibCatFlow;
    if (name.find("工具条") != std::string::npos || name.find("菜单") != std::string::npos) return CompIcon::Button;
    if (name.find("状态条") != std::string::npos) return CompIcon::HScroll;
    if (name.find("停靠") != std::string::npos || name.find("工作区") != std::string::npos || name.find("选择夹") != std::string::npos) return CompIcon::Tab;
    if (name.find("表格") != std::string::npos) return CompIcon::CheckList;
    if (name.find("列表") != std::string::npos) return CompIcon::ListBox;
    if (name.find("标签") != std::string::npos || name.find("链接") != std::string::npos) return CompIcon::Label;
    if (name.find("按钮") != std::string::npos) return CompIcon::Button;
    if (name.find("编辑") != std::string::npos) return CompIcon::EditBox;
    if (name.find("进度") != std::string::npos) return CompIcon::Progress;
    if (name.find("滑块") != std::string::npos) return CompIcon::Slider;
    if (name.find("调节") != std::string::npos || name.find("滚动") != std::string::npos) return CompIcon::VScroll;
    if (name.find("对话框") != std::string::npos || name.find("打印") != std::string::npos) return CompIcon::FileBox;
    if (name.find("时钟") != std::string::npos) return CompIcon::LibCatTime;
    if (name.find("日") != std::string::npos || name.find("月") != std::string::npos) return CompIcon::DatePicker;
    if (name.find("数据") != std::string::npos || name.find("提供者") != std::string::npos) return CompIcon::LibDbCat;
    if (name.find("客户") != std::string::npos || name.find("服务") != std::string::npos || name.find("端口") != std::string::npos || name.find("数据报") != std::string::npos) return CompIcon::LibCatNet;
    if (name.find("媒体") != std::string::npos || name.find("影像") != std::string::npos) return CompIcon::Video;
    if (name.find("图") != std::string::npos || name.find("动画") != std::string::npos) return CompIcon::PictureBox;
    if (name.find("颜色") != std::string::npos) return CompIcon::ColorPicker;
    if (name.find("外形") != std::string::npos) return CompIcon::Shape;
    return CompIcon::Tab;
}

void refresh_prop_event_combo(IdeApp& app) {
    auto& designer = active_designer(app);
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if (portable) universal::refresh_source(app);
    auto& ds = ensure_designer_subsystem(app);
    if (!ds.prop_event) return;
    if (designer.kind() == DesignerKind::MobileNative) {
        ds.prop_event_syncing = true;
        ds.prop_event_labels.clear();
        ds.prop_event_options.clear();
        alg_widget_set_style_number(ds.prop_event, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        ds.prop_event_labels.push_back("双击画布控件跳转 .win.ez 事件");
        const alg_item_model m = make_string_vec_model(&ds.prop_event_labels);
        algui_combo_box_set_model(ds.prop_event, &m);
        algui_combo_box_set_selected(ds.prop_event, 0);
        ds.prop_event_syncing = false;
        return;
    }
    ds.prop_event_syncing = true;
    ds.prop_event_labels.clear();
    ds.prop_event_options.clear();
    if (is_project_windowless(app)) {
        alg_widget_set_style_number(ds.prop_event, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        ds.prop_event_labels.push_back(app.empty_workspace ? "(未打开工程)" : "(当前工程无窗口组件)");
        const alg_item_model m = make_string_vec_model(&ds.prop_event_labels);
        algui_combo_box_set_model(ds.prop_event, &m);
        algui_combo_box_set_selected(ds.prop_event, 0);
        ds.prop_event_syncing = false;
        return;
    }
    alg_widget_set_style_number(ds.prop_event, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
    if (app.prop_grid_multi_mode) {
        ds.prop_event_labels.push_back("多选状态（请单选组件编辑事件）");
        const alg_item_model m = make_string_vec_model(&ds.prop_event_labels);
        algui_combo_box_set_model(ds.prop_event, &m);
        algui_combo_box_set_selected(ds.prop_event, 0);
        ds.prop_event_syncing = false;
        return;
    }
    const auto& units = designer.units(app);
    size_t handled_count = 0;
    if ((portable || app.fne_host.core_loaded()) && app.selected_live_unit < units.size()) {
        ds.prop_event_options = designer.unit_events(app, app.selected_live_unit);
        for (const auto& ev : ds.prop_event_options) {
            if (!ev.is_separator && ev.handled) ++handled_count;
        }
    }
    if (handled_count > 0) {
        ds.prop_event_labels.push_back(
            "选择加入事件 (已存在 " + std::to_string(handled_count) + ")");
    } else {
        ds.prop_event_labels.push_back("选择加入事件处理子程序...");
    }
    for (const auto& ev : ds.prop_event_options) {
        if (ev.is_separator) {
            ds.prop_event_labels.push_back(ev.name);
        } else {
            ds.prop_event_labels.push_back((ev.handled ? "√ " : "   ") + ev.name);
        }
    }
    const alg_item_model m = make_string_vec_model(&ds.prop_event_labels);
    algui_combo_box_set_model(ds.prop_event, &m);
    algui_combo_box_set_selected(ds.prop_event, 0);
    ds.prop_event_syncing = false;
}

} // namespace easycore_ide
