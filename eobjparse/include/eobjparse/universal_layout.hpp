#pragma once

#include "eobjparse/universal_controls.hpp"

namespace eobjparse::universal {

// 仅 initialPage 立即创建页面，普通导航允许重入同一设计页。
class InitialPages {
    std::unordered_map<std::string, std::vector<std::string>> parents_;
public:
    void link(const std::string& owner, const std::string& target) {
        if (!target.empty()) parents_[target].push_back(owner);
    }

    // A new edge from owner to any of these pages would close a cycle.
    // Keep the next hop so the compiler and designer can show the full path.
    auto ancestors(const std::string& owner) const {
        std::unordered_map<std::string, std::string> next{{owner, {}}};
        std::vector<std::string> pending{owner};
        while (!pending.empty()) {
            auto page = std::move(pending.back());
            pending.pop_back();
            auto it = parents_.find(page);
            if (it == parents_.end()) continue;
            for (const auto& parent : it->second)
                if (next.emplace(parent, page).second) pending.push_back(parent);
        }
        return next;
    }

    std::string cycle(const std::string& owner, const std::string& target) const {
        if (target.empty()) return {};
        const auto next = ancestors(owner);
        if (!next.contains(target)) return {};
        std::string path = "初始页面循环引用：" + owner;
        for (auto page = target; !page.empty(); page = next.at(page))
            path += " → " + page;
        return path;
    }
};

inline std::string layout_mode(yyjson_mut_val* node, bool window = false) {
    const auto text = [](yyjson_mut_val* obj, const char* key) -> std::string_view {
        const char* s = yyjson_mut_get_str(yyjson_mut_obj_get(obj, key));
        return s ? s : "";
    };
    auto mode = text(node, "layout");
    if (mode == "column" || mode == "row" || mode == "grid" || mode == "anchor" || mode == "free")
        return std::string(mode);
    if (!window) {
        auto type = text(node, "type");
        if (type == "column" || type == "row" || type == "grid" || type == "anchor")
            return std::string(type);
    }
    auto* style = yyjson_mut_obj_get(node, "style");
    auto display = text(style, "display");
    if (display == "grid") return "grid";
    if (display == "relative" || display == "anchor") return "anchor";
    if (display == "flex") {
        auto dir = text(style, "flex-direction");
        const auto number = yyjson_mut_get_sint(yyjson_mut_obj_get(style, "flex-direction"));
        return dir == "column" || dir == "column-reverse" || dir == "1" || dir == "3" ||
               number == 1 || number == 3 ? "column" : "row";
    }
    return "free";
}

// The designer stores child rects relative to the parent. AlGUI consumes
// surface coordinates. Convert a disposable preview/compile copy only.
struct LayoutOrigin {
    double x = 0, y = 0;

    LayoutOrigin place(yyjson_mut_val* node, std::string_view parentMode) const {
        if (parentMode != "free" && parentMode != "anchor") return *this;
        auto* rect = yyjson_mut_obj_get(node, "rect");
        if (yyjson_mut_arr_size(rect) != 4) return *this;
        auto* left = yyjson_mut_arr_get(rect, 0);
        auto* top = yyjson_mut_arr_get(rect, 1);
        if (!yyjson_mut_is_num(left) || !yyjson_mut_is_num(top)) return *this;
        LayoutOrigin child{x + yyjson_mut_get_num(left), y + yyjson_mut_get_num(top)};
        if (x != 0) yyjson_mut_set_real(left, child.x);
        if (y != 0) yyjson_mut_set_real(top, child.y);
        return child;
    }
};

} // namespace eobjparse::universal
