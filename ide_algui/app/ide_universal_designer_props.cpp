#include "ide_universal_designer_internal.hpp"
#include "ide_core/ide_completion.hpp"

#include <eobjparse/universal_events.hpp>
#include <algui/algui_color.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide {
namespace universal {
namespace detail {

bool parse_css_color_rgb(std::string_view s, uint32_t& out_rgb) {
    if (s.empty()) return false;
    alg_color c{};
    std::string copy(s);
    if (!algui_color_parse(copy.c_str(), &c)) return false;
    out_rgb = (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | uint32_t(c.b);
    return true;
}

std::string format_rgb_hex(uint32_t rgb) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
        unsigned((rgb >> 16) & 0xFFu), unsigned((rgb >> 8) & 0xFFu), unsigned(rgb & 0xFFu));
    return buf;
}

const alg_prop_meta* find_reflected_prop(const IdeApp& app, std::string_view tag, std::string_view key) {
    alg_widget_class_meta m{};
    const std::string_view lookup_tag = (tag == "window" || tag.empty()) ? std::string_view("container") : tag;
    if (!lookup_widget_meta(app, lookup_tag, m) || !m.props || m.prop_count <= 0) return nullptr;
    for (int32_t i = 0; i < m.prop_count; ++i) {
        if (m.props[i].key_utf8 && key == m.props[i].key_utf8) return &m.props[i];
    }
    return nullptr;
}

std::string choice_to_label(const IdeApp& app, std::string_view tag,
                            std::string_view key, std::string_view raw) {
    if (key == "layout") return layout_mode_to_zh(raw);
    const alg_prop_meta* pm = find_reflected_prop(app, tag, key);
    if (!pm || !pm->choices_utf8 || !*pm->choices_utf8) return std::string(raw);
    std::string effective(raw);
    if (effective.empty()) {
        if (pm->default_utf8 && *pm->default_utf8) {
            effective = pm->default_utf8;
        } else {
            std::string_view ch(pm->choices_utf8);
            const size_t bar = ch.find('|');
            const std::string_view first = ch.substr(0, bar);
            const size_t eq = first.find('=');
            return std::string(eq == std::string_view::npos ? first : first.substr(0, eq));
        }
    }
    char buf[128] = {};
    const int32_t n = alg_prop_choice_to_label(pm->choices_utf8, effective.c_str(), buf, static_cast<int32_t>(sizeof(buf)));
    return n > 0 ? std::string(buf, static_cast<size_t>(std::min<int32_t>(n, 127))) : effective;
}

std::string choice_to_value(const IdeApp& app, std::string_view tag,
                            std::string_view key, std::string_view label) {
    if (key == "layout") return layout_zh_to_mode(label);
    const alg_prop_meta* pm = find_reflected_prop(app, tag, key);
    if (!pm || !pm->choices_utf8 || !*pm->choices_utf8) return std::string(label);
    std::string copy(label);
    char buf[128] = {};
    const int32_t n = alg_prop_choice_to_value(pm->choices_utf8, copy.c_str(), buf, static_cast<int32_t>(sizeof(buf)));
    return n > 0 ? std::string(buf, static_cast<size_t>(std::min<int32_t>(n, 127))) : copy;
}

} // namespace detail

std::vector<core::UnitEventOption> unit_events(IdeApp& app, size_t index) {
    const auto& units = app.universal.units;
    if (index >= units.size()) return {};
    const auto source = active_form_assembly_source_utf8(app);
    const auto& unit = units[index];
    if (index != 0) {
        if (!unit.data_type) return {};
        return core::collect_unit_events(app.sdk_meta, unit.data_type, unit.name, source);
    }
    const auto* form = active_form(app);
    if (!form) return {};
    const bool page = eobjparse::universal::is_page(*form);
    std::vector<core::UnitEventOption> options;
    for (const auto& ev : eobjparse::universal::form_events(page)) {
        auto& option = options.emplace_back();
        option.name = ev.name;
        option.event_index = static_cast<int32_t>(options.size() - 1);
        if (ev.veto) {
            option.return_type = edk::abi::sdt_bool;
            option.explain = page ? "返回假可阻止本次页面切换" : "返回假可取消关闭窗口";
        } else if (ev.key == "ready") {
            option.explain = page ? "创建页面组件后触发" : "窗口创建并显示完成后自动触发";
        } else if (ev.key == "will-show") option.explain = "进入或返回此页面前触发";
        else if (ev.key == "did-show") option.explain = "此页面显示完成后触发";
        else if (ev.key == "will-destroy") option.explain = "销毁页面组件前触发";
        option.handled = core::source_has_subprogram(source, core::event_handler_name(unit.name, option.name));
    }
    return options;
}

// 按 EDK 元数据与反射描述读写组件属性（支持颜色、布尔、枚举、数值、布局与内联样式）
bool apply_property(IdeApp& app, int row, const std::string& value, uint32_t color_argb) {
    const auto* ds = find_designer_subsystem(app);
    if (!detail::editable(app) || !ds || row < 0 || static_cast<size_t>(row) >= ds->live_prop_bindings.size()) return false;
    const auto bind = ds->live_prop_bindings[static_cast<size_t>(row)];
    if (bind.item.is_readonly || bind.targets.empty()) return false;
    const std::string& prop_key = bind.item.extra_utf8;
    const auto kind = bind.item.kind;
    auto& u = app.universal;
    Layout tree(u.json);
    if (!tree.valid()) return false;

    uint32_t renamed_id = 0;
    std::string renamed_old_name;
    for (auto [i, ignored_idx] : bind.targets) {
        (void)ignored_idx;
        if (i >= u.units.size()) return false;
        const auto* node = (i > 0) ? tree.find(u.ids[i]) : nullptr;
        auto* obj = node ? node->object : tree.window;
        const bool is_window = (node == nullptr);

        const std::string cur_tag = u.tags[i];
        if (prop_key == "name") {
            if (is_window) {
                if (app.active_form_index <= 0) return false;
                std::string error;
                if (apply_rename_form(app, app.active_form_index, value, &error)) return true;
                return detail::fail(app, error);
            }
            if (!identifier(value) || bind.targets.size() > 1 ||
                std::ranges::any_of(u.units, [&](const auto& other) { return other.id != u.units[i].id && other.name == value; }))
                return detail::fail(app, "组件名称无效或重复");
            renamed_old_name = u.units[i].name;
            tree.set(obj, "name", value);
            renamed_id = u.units[i].id;
        } else if ((is_window || cur_tag == "page_host") && prop_key == "initialPage") {
            if (value.empty() || value == "(无)") {
                tree.remove(obj, "initialPage");
            } else {
                const auto& forms = app.project_doc.raw.resource.forms;
                if (std::ranges::none_of(forms, [&](const auto& f) {
                        return f.name == value && eobjparse::universal::is_page(f);
                    })) return detail::fail(app, "请先在项目中新建页面");
                tree.set(obj, "initialPage", value);
            }
        } else if (prop_key == "left" || prop_key == "top" || prop_key == "width" || prop_key == "height") {
            int n{};
            auto parsed = std::from_chars(value.data(), value.data() + value.size(), n);
            const bool is_size = (prop_key == "width" || prop_key == "height");
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                n < (is_size ? (is_window ? 80 : 1) : 0) || n > 8192)
                return detail::fail(app, "请输入有效的位置或尺寸");
            if (is_window) {
                tree.number(obj, prop_key.c_str(), n);
            } else {
                auto r = detail::rect_of_node(obj);
                if (prop_key == "left") r.x = float(n);
                else if (prop_key == "top") r.y = float(n);
                else if (prop_key == "width") r.w = float(n);
                else r.h = float(n);
                tree.rect(obj, r);
            }
        } else if (prop_key == "layout") {
            tree.set_layout_mode(obj, is_window, layout_zh_to_mode(value));
        } else if (prop_key == "lunar-year" || prop_key == "lunar-month" ||
                   prop_key == "lunar-day" || prop_key == "lunar-leap") {
            if (u.units[i].widget != 0) {
                std::string raw_v = value;
                if (prop_key == "lunar-leap") {
                    raw_v = (value == "真" || value == "1" || value == "true") ? "1" : "0";
                }
                if (alg_widget_set_prop(u.units[i].widget, prop_key.c_str(), raw_v.c_str())) {
                    char dbuf[32] = {};
                    const int32_t dn = alg_widget_get_prop(u.units[i].widget, "date", dbuf, sizeof(dbuf));
                    if (dn > 0) tree.set(obj, "date", std::string(dbuf, static_cast<size_t>(std::min<int32_t>(dn, 31))));
                }
            }
        } else if (prop_key == "title" || prop_key == "text" || prop_key == "class") {
            const char* json_key = (is_window && prop_key == "text") ? "title" : prop_key.c_str();
            if (value.empty() && prop_key == "class") tree.remove(obj, "class");
            else tree.set(obj, json_key, value);
        } else if (prop_key == "items" && cur_tag == "combo_box") {
            auto* arr = tree.array();
            size_t pos = 0;
            while (pos <= value.size()) {
                size_t end = value.find_first_of("|\n", pos);
                if (end == value.npos) end = value.size();
                const auto seg = trim(std::string_view(value).substr(pos, end - pos));
                if (!seg.empty()) tree.arr_push_str(arr, seg);
                if (end == value.size()) break;
                pos = end + 1;
            }
            tree.set(obj, "items", arr);
        } else if (prop_key.starts_with("style.")) {
            const std::string css_key = prop_key.substr(6);
            if (kind == edk::abi::PropertyKind::Color || kind == edk::abi::PropertyKind::ColorBack ||
                kind == edk::abi::PropertyKind::ColorTrans) {
                if (color_argb == ALGUI_PROP_COLOR_DEFAULT || color_argb == ALGUI_PROP_COLOR_UNSET ||
                    value == "默认" || value == "(默认 / 继承CSS)" || value.empty()) {
                    tree.remove_style(obj, css_key.c_str());
                } else {
                    tree.set_style_str(obj, css_key.c_str(), detail::format_rgb_hex(color_argb & 0x00FFFFFFu));
                }
            } else if (kind == edk::abi::PropertyKind::Bool) {
                const bool on = (value == "真" || value == "1" || value == "true");
                tree.set_style_num(obj, css_key.c_str(), on ? 1.0 : 0.0);
            } else if (kind == edk::abi::PropertyKind::Int || kind == edk::abi::PropertyKind::Double) {
                if (value.empty()) {
                    tree.remove_style(obj, css_key.c_str());
                } else {
                    char* end = nullptr;
                    const double d = std::strtod(value.c_str(), &end);
                    if (end == value.c_str() || *end != '\0') return detail::fail(app, "请输入有效数值");
                    tree.set_style_num(obj, css_key.c_str(), d);
                }
            } else if (kind == edk::abi::PropertyKind::PickText) {
                const std::string mapped = detail::choice_to_value(app, cur_tag, prop_key, value);
                char* end = nullptr;
                const double d = std::strtod(mapped.c_str(), &end);
                if (end != mapped.c_str() && *end == '\0') tree.set_style_num(obj, css_key.c_str(), d);
                else tree.set_style_str(obj, css_key.c_str(), mapped);
            } else {
                tree.set_style_str(obj, css_key.c_str(), value);
            }
        } else if (kind == edk::abi::PropertyKind::Color || kind == edk::abi::PropertyKind::ColorBack ||
                   kind == edk::abi::PropertyKind::ColorTrans) {
            if (color_argb == ALGUI_PROP_COLOR_DEFAULT || color_argb == ALGUI_PROP_COLOR_UNSET ||
                value == "默认" || value == "(默认 / 继承CSS)" || value.empty()) {
                tree.remove(obj, prop_key.c_str());
            } else {
                tree.set(obj, prop_key.c_str(), detail::format_rgb_hex(color_argb & 0x00FFFFFFu));
            }
        } else if (kind == edk::abi::PropertyKind::Bool) {
            const bool on = (value == "真" || value == "1" || value == "true");
            tree.boolean(obj, prop_key.c_str(), on);
        } else if (kind == edk::abi::PropertyKind::Int) {
            int n{};
            auto parsed = std::from_chars(value.data(), value.data() + value.size(), n);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
                return detail::fail(app, "请输入有效整数");
            if ((is_window || cur_tag == "page_host") && prop_key == "duration" && (n < 0 || n > 5000))
                return detail::fail(app, "动效时长须在 0 到 5000 毫秒之间");
            tree.number(obj, prop_key.c_str(), n);
        } else if (kind == edk::abi::PropertyKind::Double) {
            char* end = nullptr;
            const double d = std::strtod(value.c_str(), &end);
            if (end == value.c_str() || *end != '\0') return detail::fail(app, "请输入有效数值");
            tree.real(obj, prop_key.c_str(), d);
        } else if (kind == edk::abi::PropertyKind::PickText) {
            const auto tag = is_window && prop_key == "transition" ? "page_host" : cur_tag;
            tree.set(obj, prop_key.c_str(), detail::choice_to_value(app, tag, prop_key, value));
        } else {
            tree.set(obj, prop_key.c_str(), value);
        }
    }

    if (!detail::commit_layout(app, tree.serialize(), "修改属性", nullptr, nullptr, renamed_id, value)) return false;
    if (renamed_id) {
        if (app.active_form_index >= 0 && !renamed_old_name.empty() && renamed_old_name != value) {
            (void)synchronize_renamed_form_unit(
                app, static_cast<size_t>(app.active_form_index), renamed_id, renamed_old_name, value);
        }
        refresh_prop_target_combo(app, app.selected_live_unit);
        refresh_prop_event_combo(app);
    }
    else populate_fne_property_grid(app, app.selected_live_unit);
    refresh_locate_toolbar(app);
    return true;
}

} // namespace universal

bool designer_properties(IdeApp& app, size_t index, std::vector<FnePropertyItem>& out) {
    if (!using_universal(app)) return app.fne_host.read_unit_properties(index, out);
    using namespace universal;
    namespace abi = edk::abi;
    auto& u = app.universal;
    if (index >= u.units.size()) return false;
    const auto& item = u.units[index];
    Layout tree(u.json);
    if (!tree.valid()) return false;
    const bool ro = !detail::editable(app);

    int32_t seq = 0;
    auto push = [&](const char* name, std::string key, abi::PropertyKind kind,
                    std::string val, std::string desc = {}, bool readonly = false,
                    uint16_t state = 0, std::vector<std::string> choices = {},
                    uint32_t color_argb = ALGUI_PROP_COLOR_DEFAULT) {
        auto& p = out.emplace_back();
        p.index = seq++;
        p.kind = kind;
        p.state = state;
        p.name = name;
        p.description = std::move(desc);
        p.value_utf8 = std::move(val);
        p.color_argb = color_argb;
        p.choices = std::move(choices);
        p.is_readonly = readonly || ro;
        p.extra_utf8 = std::move(key);
    };

    constexpr uint16_t kGroup = static_cast<uint16_t>(abi::PropertyState::GroupLine);

    auto navigation = [](std::string_view key) {
        return key == "initialPage" || key == "autoBack" || key == "transition" ||
               key == "duration" || key == "cachePages" || key == "swipeBack";
    };
    auto push_navigation = [&](Val* obj) {
        const auto* host = detail::component(app, "page_host");
        if (!host) return;
        for (const auto& p : host->properties) {
            const auto& key = p.english;
            if (!navigation(key)) continue;
            const auto kind = static_cast<abi::PropertyKind>(p.prop_kind);
            auto value = prop_any(obj, key.c_str());
            if (key == "initialPage") {
                std::vector<std::string> choices{"(无)"};
                const auto* model = active_form(app);
                std::unordered_map<std::string, std::string> blocked;
                if (model && eobjparse::universal::is_page(*model))
                    blocked = detail::initial_pages(app).ancestors(model->name);
                for (const auto& form : app.project_doc.raw.resource.forms)
                    if (eobjparse::universal::is_page(form) && !blocked.contains(form.name)) choices.push_back(form.name);
                push(p.name.c_str(), key, abi::PropertyKind::PickText, value.empty() ? "(无)" : value,
                     "使用插入菜单新建页面，然后在这里选择初始页面", false, kGroup, std::move(choices));
                continue;
            }
            if (const auto* meta = detail::find_reflected_prop(app, "page_host", key);
                value.empty() && meta && meta->default_utf8) value = meta->default_utf8;
            if (kind == abi::PropertyKind::Bool) value = (value == "1" || value == "true") ? "真" : "假";
            std::vector<std::string> opts = p.pick_options;
            if (kind == abi::PropertyKind::PickText) {
                value = detail::choice_to_label(app, "page_host", key, value);
                if (opts.empty()) {
                    if (const auto* meta = detail::find_reflected_prop(app, "page_host", key);
                        meta && meta->choices_utf8 && *meta->choices_utf8) {
                        std::string_view ch(meta->choices_utf8);
                        size_t pos = 0;
                        while (pos <= ch.size()) {
                            size_t bar = ch.find('|', pos);
                            if (bar == std::string_view::npos) bar = ch.size();
                            const std::string_view opt_item = ch.substr(pos, bar - pos);
                            const size_t eq = opt_item.find('=');
                            const std::string_view lbl = (eq == std::string_view::npos) ? opt_item : opt_item.substr(0, eq);
                            if (!lbl.empty()) opts.emplace_back(lbl);
                            if (bar == ch.size()) break;
                            pos = bar + 1;
                        }
                    }
                }
            }
            push(p.name.c_str(), key, kind, std::move(value), p.explain, false, p.prop_state, std::move(opts));
        }
    };

    if (index == 0) {
        const auto* model = active_form(app);
        const bool page = model && eobjparse::universal::is_page(*model);
        const std::string mode = layout_mode_of(tree.window, true);
        push("名称", "name", abi::PropertyKind::Text, item.name, page ? "页面名称" : "窗口名称", app.active_form_index == 0);
        if (!page) push("标题", "title", abi::PropertyKind::Text, prop(tree.window, "title"), "桌面窗口标题栏文字");
        push("宽度", "width", abi::PropertyKind::Int, std::to_string(item.width), page ? "页面设计宽度" : "桌面窗口默认逻辑宽度");
        push("高度", "height", abi::PropertyKind::Int, std::to_string(item.height), page ? "页面设计高度" : "桌面窗口默认逻辑高度");
        if (!page) push_navigation(tree.window);

        push("布局方式", "layout", abi::PropertyKind::PickText, layout_mode_to_zh(mode),
             "选择窗口子组件排布方式：自由定位 / 纵向 / 横向 / 网格 / 锚点", false, kGroup,
             {"自由定位", "纵向排列", "横向排列", "网格布局", "锚点停靠"});
        if (mode != "free") {
            push("子项间距", "style.gap", abi::PropertyKind::Int, style_val(tree.window, "gap"), "子组件间距（像素）");
            push("内边距", "style.padding", abi::PropertyKind::Text, style_val(tree.window, "padding"), "窗口四周留白（如 14 或 12 16）");
            if (mode == "column" || mode == "row") {
                push("主轴对齐", "style.justify-content", abi::PropertyKind::PickText,
                     detail::choice_to_label(app, "window", "style.justify-content", style_val(tree.window, "justify-content")),
                     "主轴方向对齐方式", false, 0, {"起始", "居中", "末尾", "两端分散", "均匀分布"});
                push("交叉对齐", "style.align-items", abi::PropertyKind::PickText,
                     detail::choice_to_label(app, "window", "style.align-items", style_val(tree.window, "align-items")),
                     "交叉轴方向对齐方式", false, 0, {"拉伸", "起始", "居中", "末尾"});
                push("允许换行", "style.flex-wrap", abi::PropertyKind::PickText,
                     detail::choice_to_label(app, "window", "style.flex-wrap", style_val(tree.window, "flex-wrap")),
                     "子项超宽时是否自动换行", false, 0, {"不换行", "换行"});
            }
            if (mode == "grid") {
                push("网格列数", "style.grid-columns", abi::PropertyKind::Int,
                     style_val(tree.window, "grid-columns").empty() ? "2" : style_val(tree.window, "grid-columns"),
                     "网格每行列数");
            }
        }
        uint32_t bg_rgb = ALGUI_PROP_COLOR_DEFAULT;
        const std::string bg_css = style_val(tree.window, "background-color");
        const bool has_bg = detail::parse_css_color_rgb(bg_css, bg_rgb);
        push("背景颜色", "style.background-color", abi::PropertyKind::ColorBack,
             has_bg ? bg_css : "(默认 / 继承CSS)", "窗口背景颜色（默认继承样式表）",
             false, kGroup, {}, has_bg ? bg_rgb : ALGUI_PROP_COLOR_DEFAULT);
        push("样式类", "class", abi::PropertyKind::Text, prop(tree.window, "class"), "匹配 CSS 样式表的类名");
        return true;
    }

    const auto* node = tree.find(u.ids[index]);
    if (!node) return false;
    const std::string parent_mode = tree.parent_layout_of(node);
    const bool auto_pos = (parent_mode == "column" || parent_mode == "row" || parent_mode == "grid");
    const std::string self_layout = layout_mode_of(node->object, false);

    push("名称", "name", abi::PropertyKind::Text, item.name, "代码中引用该组件与命名事件的唯一标识符");
    push(auto_pos ? "左边 (自动)" : "左边", "left", abi::PropertyKind::Int, std::to_string(item.left),
         auto_pos ? "由父容器自动布局计算" : "组件左边界坐标（像素）", auto_pos);
    push(auto_pos ? "顶边 (自动)" : "顶边", "top", abi::PropertyKind::Int, std::to_string(item.top),
         auto_pos ? "由父容器自动布局计算" : "组件顶边界坐标（像素）", auto_pos);
    push("宽度", "width", abi::PropertyKind::Int, std::to_string(item.width), "组件宽度（像素）");
    push("高度", "height", abi::PropertyKind::Int, std::to_string(item.height), "组件高度（像素）");

    const std::string node_tag = prop(node->object, "type");
    const auto* type = app.sdk_meta.find_type_by_id(item.data_type);
    if (!type) return true;
    if (type->english == "page_host") push_navigation(node->object);
    for (const auto& pm : type->properties) {
        if (pm.is_element || pm.english == "name" || pm.english == "onClick" || pm.english.starts_with("event.")) continue;
        const std::string& key = pm.english;
        if (type->english == "page_host" && navigation(key)) continue;
        if (!auto_pos && (key == "style.flex-grow" || key == "style.align-self")) continue;
        if (self_layout == "free" && (key == "style.gap" || key == "style.justify-content" ||
            key == "style.align-items" || key == "style.flex-wrap" || key == "style.grid-columns")) continue;
        if (self_layout != "grid" && key == "style.grid-columns") continue;

        const auto kind = static_cast<abi::PropertyKind>(pm.prop_kind);
        std::string disp;
        uint32_t col_argb = ALGUI_PROP_COLOR_DEFAULT;

        if (key == "layout") {
            disp = layout_mode_to_zh(self_layout);
        } else if (key == "items") {
            auto* arr = yyjson_mut_obj_get(node->object, "items");
            if (yyjson_mut_is_arr(arr)) {
                size_t ai, ac;
                Val* elem;
                yyjson_mut_arr_foreach(arr, ai, ac, elem) {
                    if (const char* s = yyjson_mut_get_str(elem)) {
                        if (!disp.empty()) disp += "|";
                        disp += s;
                    }
                }
            } else {
                disp = prop_any(node->object, "items");
            }
        } else if (key.starts_with("style.")) {
            const std::string css_key = key.substr(6);
            const std::string raw = style_val(node->object, css_key.c_str());
            if (kind == abi::PropertyKind::Color || kind == abi::PropertyKind::ColorBack ||
                kind == abi::PropertyKind::ColorTrans) {
                uint32_t rgb = 0;
                if (detail::parse_css_color_rgb(raw, rgb)) {
                    col_argb = rgb;
                    disp = raw;
                } else {
                    col_argb = ALGUI_PROP_COLOR_DEFAULT;
                    disp = "(默认 / 继承CSS)";
                }
            } else if (kind == abi::PropertyKind::Bool) {
                const alg_prop_meta* rp = detail::find_reflected_prop(app, node_tag, key);
                const bool def_on = (rp && rp->default_utf8 && std::string_view(rp->default_utf8) == "1");
                const bool on = raw.empty() ? def_on : (raw != "0" && raw != "false");
                disp = on ? "真" : "假";
            } else if (kind == abi::PropertyKind::PickText) {
                disp = detail::choice_to_label(app, node_tag, key, raw);
            } else {
                disp = raw;
            }
        } else if (kind == abi::PropertyKind::Color || kind == abi::PropertyKind::ColorBack ||
                   kind == abi::PropertyKind::ColorTrans) {
            const std::string raw = prop(node->object, key.c_str());
            uint32_t rgb = 0;
            if (detail::parse_css_color_rgb(raw, rgb)) {
                col_argb = rgb;
                disp = raw;
            } else {
                col_argb = ALGUI_PROP_COLOR_DEFAULT;
                disp = "(默认 / 继承CSS)";
            }
        } else if (kind == abi::PropertyKind::Bool) {
            const alg_prop_meta* rp = detail::find_reflected_prop(app, node_tag, key);
            const bool def_on = (rp && rp->default_utf8 && std::string_view(rp->default_utf8) == "1") ||
                                (key == "visible" || key == "enabled");
            disp = prop_bool(node->object, key.c_str(), def_on) ? "真" : "假";
        } else if (kind == abi::PropertyKind::PickText) {
            disp = detail::choice_to_label(app, node_tag, key, prop_any(node->object, key.c_str()));
        } else {
            disp = prop_any(node->object, key.c_str());
        }

        const bool is_ro = abi::HasFlag(static_cast<abi::PropertyState>(pm.prop_state), abi::PropertyState::ReadOnly);
        const bool is_lunar_derived = (key == "lunar-year" || key == "lunar-month" || key == "lunar-day" ||
                                       key == "lunar-leap" || key == "format-text" || key == "date");
        if (item.widget != 0 && (is_ro || (is_lunar_derived && !yyjson_mut_obj_get(node->object, key.c_str())))) {
            char lbuf[256] = {};
            const int32_t ln = alg_widget_get_prop(item.widget, key.c_str(), lbuf, static_cast<int32_t>(sizeof(lbuf)));
            if (ln >= 0) {
                const std::string live_val(lbuf, static_cast<size_t>(std::min<int32_t>(ln, 255)));
                if (kind == abi::PropertyKind::Bool) {
                    disp = (live_val == "1" || live_val == "true" || live_val == "真") ? "真" : "假";
                } else {
                    disp = live_val;
                }
            }
        }
        push(pm.name.c_str(), key, kind, std::move(disp), pm.explain, is_ro, pm.prop_state, pm.pick_options, col_argb);
    }
    return true;
}

} // namespace easycore_ide
