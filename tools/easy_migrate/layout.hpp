#pragma once
#include "migration.hpp"

namespace migrate {

// 独立于常规转换，仅投影已知几何尺寸的旧核心控件，不改动原工程。
inline Result draft_layouts(const Project& project, const Environment& old, Report& report) {
    if (project.resource.forms.empty()) return std::unexpected("没有可提取的传统窗体。");
    auto* doc = report.doc.get();
    auto* forms = report.array("layouts");
    for (const auto& form : project.resource.forms) {
        if (form.units.empty() || !form.units.front().complete)
            return std::unexpected("无法读取窗体根组件：" + form.name);
        const auto& root = form.units.front();
        auto* record = report.append(forms);
        report.put(record, "form", form.name);
        report.put(record, "formId", form.id);
        auto* draft = yyjson_mut_obj_add_obj(doc, record, "layout");
        report.put(draft, "version", 1);
        auto* window = yyjson_mut_obj_add_obj(doc, draft, "window");
        auto* nodes = yyjson_mut_obj_add_arr(doc, window, "children");
        auto* review = yyjson_mut_obj_add_arr(doc, record, "review");
        auto note = [&](const sec::FormUnit& unit, std::string_view reason) {
            auto* issue = report.append(review);
            report.put(issue, "unitId", unit.id);
            report.put(issue, "name", unit.name);
            report.put(issue, "dataType", unit.dataType);
            report.put(issue, "reason", reason);
        };
        if (!form.menus.empty()) note(root, "菜单需重新设计");
        for (const auto& unit : form.units) {
            if (!unit.events.empty()) {
                note(unit, "核对原事件、子程序签名和平台消息，未自动绑定");
                auto* events = yyjson_mut_obj_add_arr(doc, yyjson_mut_arr_get_last(review), "events");
                for (auto& source : unit.events) {
                    auto* item = report.append(events);
                    yyjson_mut_obj_add_sint(doc, item, "index", source.eventIndex);
                    report.put(item, "handlerId", source.handlerId);
                }
            }
            if (&unit == &root) continue;
            if (!unit.complete || unit.width <= 0 || unit.height <= 0 || unit.cloneSourceUnitId ||
                (unit.parent != 0 && unit.parent != root.id)) {
                note(unit, "嵌套、复制或不完整组件，保留在原窗体");
                continue;
            }
            const auto* type = old.sdk.find_type_by_id(unit.dataType);
            const char* tag = nullptr;
            if (type && type->library_slot == 0 && type->is_window_unit) {
                if (type->name == "按钮") tag = "button";
                if (type->name == "标签") tag = "label";
                if (type->name == "编辑框") tag = "edit_box";
            }
            if (!tag) {
                note(unit, "未确认等价的组件类型，需手工处理原生窗口及自定义消息");
                continue;
            }
            auto* node = report.append(nodes);
            report.put(node, "type", tag);
            report.put(node, "id", "u" + std::to_string(unit.id));
            report.put(node, "name", unit.name);
            auto* rect = yyjson_mut_obj_add_arr(doc, node, "rect");
            for (const auto value : {unit.left, unit.top, unit.width, unit.height})
                yyjson_mut_arr_add_sint(doc, rect, value);
            note(unit, "已提取类型与位置。标题、字体、私有属性及焦点顺序需复核");
        }
        if (yyjson_mut_arr_size(review)) report.needs_repair = true;
    }
    return {};
}
} // namespace migrate
