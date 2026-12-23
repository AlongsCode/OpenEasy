#pragma once

#include "ide_app.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/universal_layout.hpp"
#include <yyjson.h>
#include <array>
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide::universal {

using Val = yyjson_mut_val;
inline auto* active_form(auto& app) {
    auto& forms = app.project_doc.raw.resource.forms;
    const size_t index = static_cast<size_t>(app.active_form_index);
    return index < forms.size() ? &forms[index] : nullptr;
}

inline std::string prop(Val* v, const char* key) {
    auto* f = yyjson_mut_obj_get(v, key);
    if (!f) return {};
    if (const auto* s = yyjson_mut_get_str(f)) return s;
    return {};
}

inline std::string prop_any(Val* v, const char* key) {
    auto* f = yyjson_mut_obj_get(v, key);
    if (!f) return {};
    if (const auto* s = yyjson_mut_get_str(f)) return s;
    if (yyjson_mut_is_bool(f)) return yyjson_mut_get_bool(f) ? "1" : "0";
    if (yyjson_mut_is_sint(f)) return std::to_string(yyjson_mut_get_sint(f));
    if (yyjson_mut_is_uint(f)) return std::to_string(yyjson_mut_get_uint(f));
    if (yyjson_mut_is_real(f)) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.6g", yyjson_mut_get_real(f));
        return buf;
    }
    return {};
}

inline bool prop_bool(Val* v, const char* key, bool fallback) {
    auto* f = yyjson_mut_obj_get(v, key);
    if (!f) return fallback;
    if (yyjson_mut_is_bool(f)) return yyjson_mut_get_bool(f);
    if (yyjson_mut_is_num(f)) return yyjson_mut_get_num(f) != 0.0;
    if (const auto* s = yyjson_mut_get_str(f)) {
        const std::string_view sv(s);
        return sv == "1" || sv == "true" || sv == "TRUE" || sv == "真";
    }
    return fallback;
}

inline std::string style_val(Val* node, const char* css_key) {
    auto* st = yyjson_mut_obj_get(node, "style");
    if (!yyjson_mut_is_obj(st)) return {};
    return prop_any(st, css_key);
}

inline std::string layout_mode_of(Val* obj, bool is_window = false) {
    return eobjparse::universal::layout_mode(obj, is_window);
}

inline const char* layout_mode_to_zh(std::string_view mode) {
    if (mode == "column") return "纵向排列";
    if (mode == "row")    return "横向排列";
    if (mode == "grid")   return "网格布局";
    if (mode == "anchor") return "锚点停靠";
    return "自由定位";
}

inline std::string layout_zh_to_mode(std::string_view zh) {
    if (zh == "纵向排列" || zh == "column") return "column";
    if (zh == "横向排列" || zh == "row")    return "row";
    if (zh == "网格布局" || zh == "grid")   return "grid";
    if (zh == "锚点停靠" || zh == "anchor") return "anchor";
    return "free";
}

inline bool lookup_widget_meta(const IdeApp& app, std::string_view tag, alg_widget_class_meta& out) {
    if (tag.empty()) return false;
    std::string key(tag);
    if (app.engine && alg_widget_meta_find(app.engine, key.c_str(), &out)) return true;
    return alg_widget_meta_builtin_find(key.c_str(), &out) != 0;
}

struct Node {
    Val* object;
    Val* parent_object; // nullptr 表示直接挂在 window 下
    Val* siblings;
    size_t index;
    int parent_node_index; // -1 表示顶层（window 直接子项）
    std::string id;
};

// Retain unknown properties and nested controls when the inspector changes just one field.
class Layout {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc_{nullptr, yyjson_mut_doc_free};
    std::vector<Node> nodes_;
    std::unordered_set<std::string> names_;
    std::unordered_set<std::string> code_names_;

    bool scan(Val* list, Val* parent_obj, int parent_idx, unsigned depth) {
        if (!list) return true;
        if (!yyjson_mut_is_arr(list) || depth > 64) return false;
        size_t i, count;
        Val* child;
        yyjson_mut_arr_foreach(list, i, count, child) {
            if (!yyjson_mut_is_obj(child)) return false;
            auto id = prop(child, "id");
            if (id.empty()) id = prop(child, "name");
            int cur_idx = parent_idx;
            if (!id.empty()) {
                auto name = prop(child, "name");
                if (!names_.insert(id).second || !code_names_.insert(name.empty() ? id : name).second) return false;
                cur_idx = static_cast<int>(nodes_.size());
                nodes_.push_back({child, parent_obj, list, i, parent_idx, id});
            }
            if (!scan(yyjson_mut_obj_get(child, "children"), child, cur_idx, depth + 1)) return false;
        }
        return true;
    }

public:
    Val* window = nullptr;
    Val* children = nullptr;
    std::string error;

    explicit Layout(const std::string& json) {
        yyjson_read_err err{};
        auto* parsed = yyjson_read_opts(const_cast<char*>(json.data()), json.size(), 0, nullptr, &err);
        if (!parsed) {
            error = "JSON 第 " + std::to_string(err.pos + 1) + " 字节附近格式有误";
            return;
        }
        doc_.reset(yyjson_doc_mut_copy(parsed, nullptr));
        yyjson_doc_free(parsed);
        auto* root = yyjson_mut_doc_get_root(doc_.get());
        window = yyjson_mut_obj_get(root, "window");
        children = yyjson_mut_obj_get(window, "children");
        if (!yyjson_mut_is_arr(children)) error = "布局缺少 window.children 数组";
        else if (auto* version = yyjson_mut_obj_get(root, "version"); version && yyjson_mut_get_int(version) != 1)
            error = "设计器只支持版本 1 的布局，请检查 version";
        else if (!scan(children, nullptr, -1, 0)) error = "请检查重复的控件名称或 ID、子项格式和嵌套层级";
    }
    bool valid() const { return error.empty(); }
    const std::vector<Node>& nodes() const { return nodes_; }
    const Node* find(std::string_view id) const {
        for (const auto& node : nodes_) if (node.id == id) return &node;
        return nullptr;
    }
    std::string parent_layout_of(const Node* node) const {
        if (!node || !node->parent_object) return layout_mode_of(window, true);
        return layout_mode_of(node->parent_object, false);
    }
    Val* object() { return yyjson_mut_obj(doc_.get()); }
    Val* array() { return yyjson_mut_arr(doc_.get()); }
    void arr_push_str(Val* arr, std::string_view s) {
        yyjson_mut_arr_add_strncpy(doc_.get(), arr, s.data(), s.size());
    }
    Val* clone(Val* v) { return yyjson_mut_val_mut_copy(doc_.get(), v); }
    void number(Val* obj, const char* key, int n) { set(obj, key, yyjson_mut_sint(doc_.get(), n)); }
    void real(Val* obj, const char* key, double n) { set(obj, key, yyjson_mut_real(doc_.get(), n)); }
    void boolean(Val* obj, const char* key, bool b) { set(obj, key, yyjson_mut_bool(doc_.get(), b)); }
    void set(Val* obj, const char* key, Val* val) {
        yyjson_mut_obj_put(obj, yyjson_mut_strncpy(doc_.get(), key, std::strlen(key)), val);
    }
    void set(Val* obj, const char* key, const std::string& value) {
        set(obj, key, yyjson_mut_strncpy(doc_.get(), value.data(), value.size()));
    }
    void remove(Val* obj, const char* key) {
        yyjson_mut_obj_remove_key(obj, key);
    }
    Val* ensure_style(Val* obj) {
        auto* st = yyjson_mut_obj_get(obj, "style");
        if (!yyjson_mut_is_obj(st)) {
            st = object();
            set(obj, "style", st);
        }
        return st;
    }
    void set_style_str(Val* obj, const char* css_key, const std::string& value) {
        if (value.empty()) {
            remove_style(obj, css_key);
            return;
        }
        auto* st = ensure_style(obj);
        yyjson_mut_obj_put(st, yyjson_mut_strncpy(doc_.get(), css_key, std::strlen(css_key)),
                           yyjson_mut_strncpy(doc_.get(), value.data(), value.size()));
    }
    void set_style_num(Val* obj, const char* css_key, double value) {
        auto* st = ensure_style(obj);
        Val* v = (std::fabs(value - std::round(value)) < 1e-6)
            ? yyjson_mut_sint(doc_.get(), static_cast<int64_t>(std::llround(value)))
            : yyjson_mut_real(doc_.get(), value);
        yyjson_mut_obj_put(st, yyjson_mut_strncpy(doc_.get(), css_key, std::strlen(css_key)), v);
    }
    void remove_style(Val* obj, const char* css_key) {
        auto* st = yyjson_mut_obj_get(obj, "style");
        if (!yyjson_mut_is_obj(st)) return;
        yyjson_mut_obj_remove_key(st, css_key);
        if (yyjson_mut_obj_size(st) == 0) yyjson_mut_obj_remove_key(obj, "style");
    }
    void rect(Val* obj, alg_rect box) {
        auto* a = array();
        for (float n : {box.x, box.y, box.w, box.h}) yyjson_mut_arr_add_sint(doc_.get(), a, std::lround(n));
        set(obj, "rect", a);
    }
    void set_layout_mode(Val* obj, bool is_window, const std::string& mode) {
        if (mode == "free") {
            remove(obj, "layout");
            remove_style(obj, "display");
            remove_style(obj, "flex-direction");
            if (!is_window) {
                const auto t = prop(obj, "type");
                if (t == "column" || t == "row" || t == "grid" || t == "anchor") {
                    set(obj, "type", std::string("container"));
                }
            }
            return;
        }
        set(obj, "layout", mode);
        remove_style(obj, "display");
        remove_style(obj, "flex-direction");
        if (!is_window) {
            const auto t = prop(obj, "type");
            if (t == "column" || t == "row" || t == "grid" || t == "anchor") {
                set(obj, "type", std::string("container"));
            }
        }
        // 首次切到流式/网格布局时补上舒适默认留白和间距
        if (style_val(obj, "padding").empty()) set_style_num(obj, "padding", 14);
        if (style_val(obj, "gap").empty()) set_style_num(obj, "gap", 10);
        if (mode == "grid" && style_val(obj, "grid-columns").empty()) set_style_num(obj, "grid-columns", 2);
    }
    std::string serialize() const {
        std::unique_ptr<char, decltype(&std::free)> s(yyjson_mut_write(doc_.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr), std::free);
        return s ? std::string(s.get()) : std::string{};
    }
};

inline std::string_view trim(std::string_view s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == s.npos) return {};
    return s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
}

inline bool identifier(std::string_view s) {
    if (s.empty() || (s[0] >= '0' && s[0] <= '9')) return false;
    for (unsigned char c : s)
        if (c < 128 && !std::isalnum(c) && c != '_') return false;
    return s.find("“") == s.npos && s.find("”") == s.npos;
}

inline size_t declaration(std::string_view source, std::string_view name) {
    size_t i = 0;
    while ((i = source.find(".子程序", i)) != source.npos) {
        const auto pos = i;
        i += std::string_view(".子程序").size();
        auto tail = trim(source.substr(i));
        if (tail.substr(0, tail.find_first_of("\t ,\r\n")) == name) return pos;
    }
    return source.npos;
}

// 计算 UTF-8 字节偏移对应的字符簇下标（供 JSON 编辑器选区高亮跳转）
inline int32_t utf8_cluster_index(std::string_view text, size_t byte_offset) {
    const size_t limit = std::min(byte_offset, text.size());
    int32_t clusters = 0;
    for (size_t i = 0; i < limit; ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0u) != 0x80u) ++clusters;
    }
    return clusters;
}

// 定位指定组件在格式化 JSON 文本中的区间 [start_cluster, end_cluster]
inline bool locate_node_in_json(std::string_view json, std::string_view id_or_name,
                                int32_t& out_start, int32_t& out_end) {
    if (json.empty() || id_or_name.empty()) return false;
    const std::string needle1 = "\"name\": \"" + std::string(id_or_name) + "\"";
    const std::string needle2 = "\"id\": \"" + std::string(id_or_name) + "\"";
    size_t hit = json.find(needle1);
    if (hit == json.npos) hit = json.find(needle2);
    if (hit == json.npos) return false;
    // 向上找到当前对象起始 '{'
    int depth = 0;
    size_t obj_start = hit;
    for (size_t i = hit; i > 0; --i) {
        const char ch = json[i - 1];
        if (ch == '}') ++depth;
        else if (ch == '{') {
            if (depth == 0) { obj_start = i - 1; break; }
            --depth;
        }
    }
    // 找到这一行结尾或整个对象的闭合 '}'（高亮整段对象让用户一眼看清属性）
    depth = 0;
    bool in_str = false;
    size_t obj_end = hit;
    for (size_t i = obj_start; i < json.size(); ++i) {
        const char ch = json[i];
        if (ch == '"' && (i == 0 || json[i - 1] != '\\')) in_str = !in_str;
        if (in_str) continue;
        if (ch == '{') ++depth;
        else if (ch == '}') {
            --depth;
            if (depth == 0) { obj_end = i + 1; break; }
        }
    }
    out_start = utf8_cluster_index(json, obj_start);
    out_end = utf8_cluster_index(json, obj_end);
    return out_end > out_start;
}

} // namespace easycore_ide::universal
