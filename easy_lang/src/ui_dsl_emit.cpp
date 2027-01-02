#include "ui_dsl_internal.hpp"
#include "easy_lang/lexer.hpp"

#include <algorithm>
#include <sstream>

namespace easy_lang {

namespace {

using ui_dsl_detail::JsonValue;
using ui_dsl_detail::map_prop_to_eui;
using ui_dsl_detail::map_prop_to_json;

// *.ui.json -> *.ui.ez Formatting & Emitter

std::string escape_eui_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (const char ch : s) {
        const auto uc = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (uc < 0x20u) {
                    static constexpr char kHex[] = "0123456789ABCDEF";
                    out += "\\u00";
                    out.push_back(kHex[(uc >> 4u) & 0xFu]);
                    out.push_back(kHex[uc & 0xFu]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

bool is_unquoted_eui_ident(std::string_view s, bool allow_hyphen, bool allow_coloncolon) {
    if (s.empty()) return false;
    size_t i = 0;
    if (s[0] == '@') i = 1;
    if (i >= s.size() || !is_ident_start_utf8(s, i)) return false;
    while (i < s.size()) {
        if (is_ident_continue_utf8(s, i)) {
            const size_t len = utf8_char_length(static_cast<unsigned char>(s[i]));
            i += (i + len <= s.size()) ? len : (s.size() - i);
        } else if (allow_hyphen && s[i] == '-' && i + 1 < s.size() && is_ident_continue_utf8(s, i + 1)) {
            ++i;
        } else if (allow_coloncolon && s.substr(i).starts_with("::") &&
                   i + 2 < s.size() && is_ident_start_utf8(s, i + 2)) {
            i += 2;
        } else {
            return false;
        }
    }
    return true;
}

std::string format_eui_key(std::string_view key) {
    if (key.starts_with('@')) {
        if (is_unquoted_eui_ident(key, false, false)) return std::string(key);
        return escape_eui_string(key);
    }
    if (is_unquoted_eui_ident(key, /*allow_hyphen=*/true, /*allow_coloncolon=*/false)) {
        return std::string(key);
    }
    return escape_eui_string(key);
}

std::string format_eui_type(std::string_view type) {
    if (type != "样式" && type != "属性" && type != "菜单" && type != "菜单项" && type != "分隔条" &&
        !type.starts_with('@') &&
        is_unquoted_eui_ident(type, /*allow_hyphen=*/true, /*allow_coloncolon=*/true)) {
        return std::string(type);
    }
    return escape_eui_string(type);
}

std::string format_eui_name(std::string_view name) {
    if (!name.starts_with('@') && is_unquoted_eui_ident(name, /*allow_hyphen=*/false, /*allow_coloncolon=*/false)) {
        return std::string(name);
    }
    return escape_eui_string(name);
}

std::string format_number_double(double d) {
    std::ostringstream oss;
    oss.precision(15);
    oss << d;
    std::string s = oss.str();
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos && s.find('E') == std::string::npos) {
        s += ".0";
    }
    return s;
}

std::string format_eui_value(const JsonValue& v);

std::string format_eui_inline_object(const JsonValue& obj) {
    if (obj.obj_val.empty()) return "{}";
    std::string out = "{ ";
    for (size_t i = 0; i < obj.obj_val.size(); ++i) {
        if (i > 0) out += ", ";
        out += format_eui_key(obj.obj_val[i].first);
        out += ": ";
        out += format_eui_value(obj.obj_val[i].second);
    }
    out += " }";
    return out;
}

std::string format_eui_value(const JsonValue& v) {
    switch (v.kind) {
        case JsonValue::Kind::Null:
            return "空";
        case JsonValue::Kind::Bool:
            return v.bool_val ? "真" : "假";
        case JsonValue::Kind::Int:
            return std::to_string(v.int_val);
        case JsonValue::Kind::UInt:
            return std::to_string(v.uint_val);
        case JsonValue::Kind::Double:
            return format_number_double(v.double_val);
        case JsonValue::Kind::String:
            if (v.str_val.starts_with("@asset:")) {
                return "@资源(" + escape_eui_string(v.str_val.substr(7)) + ")";
            }
            if (v.str_val.starts_with("@file:")) {
                return "@文件(" + escape_eui_string(v.str_val.substr(6)) + ")";
            }
            return escape_eui_string(v.str_val);
        case JsonValue::Kind::Array: {
            std::string out = "[";
            for (size_t i = 0; i < v.arr_val.size(); ++i) {
                if (i > 0) out += ", ";
                out += format_eui_value(v.arr_val[i]);
            }
            out.push_back(']');
            return out;
        }
        case JsonValue::Kind::Object:
            return format_eui_inline_object(v);
    }
    return "空";
}

class EuiEmitter {
public:
    explicit EuiEmitter(const UiConvertOptions& opts) : opts_(opts) {}

    std::string emit(const JsonValue& root) {
        out_.clear();

        const JsonValue* ver = root.find("version");
        if (ver && ver->kind == JsonValue::Kind::Int && ver->int_val != 1) {
            out_ += "@版本: " + std::to_string(ver->int_val) + "\n";
        }

        const std::string backend =
            (root.find("backend") && root.find("backend")->kind == JsonValue::Kind::String)
                ? root.find("backend")->str_val
                : "algui";
        const std::string kind =
            (root.find("kind") && root.find("kind")->kind == JsonValue::Kind::String)
                ? root.find("kind")->str_val
                : (backend == "win32" ? "win32_form" : "algui_window");

        out_ += "@后端: " + backend + "\n";

        if (const JsonValue* assembly = root.find("assembly");
            assembly && assembly->kind == JsonValue::Kind::String && !assembly->str_val.empty()) {
            out_ += "@程序集: " + format_eui_name(assembly->str_val) + "\n";
        }

        if (const JsonValue* us = root.find("using");
            us && us->kind == JsonValue::Kind::Array && !us->arr_val.empty()) {
            out_ += "@使用 ";
            for (size_t i = 0; i < us->arr_val.size(); ++i) {
                if (i > 0) out_ += ", ";
                if (us->arr_val[i].kind == JsonValue::Kind::String) {
                    out_ += format_eui_name(us->arr_val[i].str_val);
                }
            }
            out_ += "\n";
        }

        if (const JsonValue* css = root.find("styleCss")) {
            if (css->kind == JsonValue::Kind::Array) {
                out_ += "@样式: [\n";
                for (size_t i = 0; i < css->arr_val.size(); ++i) {
                    indent(1);
                    out_ += format_eui_value(css->arr_val[i]);
                    if (i + 1 < css->arr_val.size()) out_ += ",";
                    out_ += "\n";
                }
                out_ += "]\n";
            } else {
                out_ += "@样式: " + format_eui_value(*css) + "\n";
            }
        }

        out_ += "\n";

        const std::string root_kw = (kind == "algui_page") ? "页面" : "窗口";
        out_ += root_kw;
        if (const JsonValue* name = root.find("name");
            name && name->kind == JsonValue::Kind::String && !name->str_val.empty()) {
            out_ += " " + format_eui_name(name->str_val);
        }
        out_ += " {\n";

        const JsonValue* win = root.find("window");
        const JsonValue* menus = root.find("menus");
        if (win && win->kind == JsonValue::Kind::Object) {
            emit_node_body(*win, 1, /*is_menu=*/false, menus);
        }

        out_ += "}\n";
        return out_;
    }

private:
    const UiConvertOptions& opts_;
    std::string out_;

    void indent(int depth) {
        const int spaces = std::max(1, opts_.indent_spaces) * depth;
        out_.append(static_cast<size_t>(spaces), ' ');
    }

    void emit_named_object_block(std::string_view block_kw, const JsonValue& obj, int depth) {
        indent(depth);
        if (obj.obj_val.empty()) {
            out_ += std::string(block_kw) + " {}\n";
            return;
        }
        out_ += std::string(block_kw) + " {\n";
        for (const auto& [k, v] : obj.obj_val) {
            indent(depth + 1);
            out_ += format_eui_key(k) + ": " + format_eui_value(v) + "\n";
        }
        indent(depth);
        out_ += "}\n";
    }

    void emit_menu_node(const JsonValue& menu, int depth, bool is_top_menu) {
        const JsonValue* name = menu.find("name");
        const JsonValue* cap = menu.find("caption");
        const JsonValue* ch = menu.find("children");
        const bool has_children = ch && ch->kind == JsonValue::Kind::Array && !ch->arr_val.empty();
        const bool is_separator =
            !has_children &&
            (!name || (name->kind == JsonValue::Kind::String && name->str_val.empty())) &&
            cap && cap->kind == JsonValue::Kind::String && cap->str_val == "-" &&
            menu.obj_val.size() == 1;

        indent(depth);
        if (is_separator) {
            out_ += "分隔条 {}\n";
            return;
        }

        out_ += (is_top_menu || has_children) ? "菜单" : "菜单项";
        if (name && name->kind == JsonValue::Kind::String && !name->str_val.empty()) {
            out_ += " " + format_eui_name(name->str_val);
        }
        out_ += " {\n";
        emit_node_body(menu, depth + 1, /*is_menu=*/true, nullptr);
        indent(depth);
        out_ += "}\n";
    }

    void emit_control_node(const JsonValue& ctrl, int depth) {
        const std::string type =
            (ctrl.find("type") && ctrl.find("type")->kind == JsonValue::Kind::String)
                ? ctrl.find("type")->str_val
                : "container";
        const JsonValue* name = ctrl.find("name");

        indent(depth);
        out_ += format_eui_type(type);
        if (name && name->kind == JsonValue::Kind::String && !name->str_val.empty()) {
            out_ += " " + format_eui_name(name->str_val);
        }
        out_ += " {\n";
        emit_node_body(ctrl, depth + 1, /*is_menu=*/false, nullptr);
        indent(depth);
        out_ += "}\n";
    }

    void emit_node_body(const JsonValue& node, int depth, bool is_menu, const JsonValue* root_menus) {
        // 1. Rect shorthand if present
        if (!is_menu) {
            if (const JsonValue* rect = node.find("rect");
                rect && rect->kind == JsonValue::Kind::Array && rect->arr_val.size() == 4) {
                indent(depth);
                out_ += "左: " + format_eui_value(rect->arr_val[0]) +
                        ", 顶: " + format_eui_value(rect->arr_val[1]) +
                        ", 宽: " + format_eui_value(rect->arr_val[2]) +
                        ", 高: " + format_eui_value(rect->arr_val[3]) + "\n";
            }
        }

        // 2. Scalar / array / inline properties
        for (const auto& [k, v] : node.obj_val) {
            if (k == "type" || k == "name" || k == "children" || k == "style" ||
                k == "properties" || k == "legacyBlob" || k == "opaqueBlob") {
                continue;
            }
            if (!is_menu && k == "rect" && v.kind == JsonValue::Kind::Array && v.arr_val.size() == 4) {
                continue;
            }
            indent(depth);
            const std::string eui_key = map_prop_to_eui(k, is_menu);
            // If an unmapped English key would collide with a canonical Chinese alias after reverse mapping,
            // quote it so parsing preserves the exact original key verbatim.
            if (eui_key == k && map_prop_to_json(eui_key, is_menu) != k) {
                out_ += escape_eui_string(k);
            } else {
                out_ += format_eui_key(eui_key);
            }
            out_ += ": " + format_eui_value(v) + "\n";
        }

        // 3. @私有数据 (legacyBlob / opaqueBlob)
        if (!is_menu) {
            if (const JsonValue* blob = node.find("legacyBlob")) {
                indent(depth);
                out_ += "@私有数据: " + format_eui_value(*blob) + "\n";
            } else if (const JsonValue* ob = node.find("opaqueBlob")) {
                indent(depth);
                out_ += "@私有数据: " + format_eui_value(*ob) + "\n";
            }
        }

        // 4. Structured 样式 { ... } and 属性 { ... } blocks
        if (!is_menu) {
            if (const JsonValue* style = node.find("style"); style && style->kind == JsonValue::Kind::Object) {
                emit_named_object_block("样式", *style, depth);
            }
            if (const JsonValue* props = node.find("properties"); props && props->kind == JsonValue::Kind::Object) {
                emit_named_object_block("属性", *props, depth);
            }
        }

        // 5. Top-level Win32 menus inside root window
        if (root_menus && root_menus->kind == JsonValue::Kind::Array && !root_menus->arr_val.empty()) {
            out_ += "\n";
            for (const auto& m : root_menus->arr_val) {
                if (m.kind == JsonValue::Kind::Object) {
                    emit_menu_node(m, depth, /*is_top_menu=*/true);
                }
            }
        }

        // 6. Nested children (menu items or child controls)
        if (const JsonValue* children = node.find("children");
            children && children->kind == JsonValue::Kind::Array && !children->arr_val.empty()) {
            if (!is_menu) out_ += "\n";
            for (const auto& ch : children->arr_val) {
                if (ch.kind != JsonValue::Kind::Object) continue;
                if (is_menu) {
                    emit_menu_node(ch, depth, /*is_top_menu=*/false);
                } else {
                    emit_control_node(ch, depth);
                }
            }
        }
    }
};

} // namespace

UiConvertResult json_to_eui(std::string_view jsonc_utf8, const UiConvertOptions& opts) {
    using namespace ui_dsl_detail;
    UiConvertResult res;
    JsonValue dom;
    if (!parse_jsonc_dom(jsonc_utf8, dom, &res.error)) {
        res.ok = false;
        return res;
    }
    if (!canonicalize_ui_dom(dom, opts, res.error)) {
        res.ok = false;
        return res;
    }
    EuiEmitter emitter(opts);
    res.output = emitter.emit(dom);
    return res;
}

} // namespace easy_lang
