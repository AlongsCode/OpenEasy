#include "ui_dsl_internal.hpp"

#include <algorithm>
#include <iterator>
#include <optional>

namespace easy_lang {

namespace ui_dsl_detail {

// *.ui.ez Top-Level Directives & AST/DOM Node Builder

bool EuiParser::parse(JsonValue& out_root, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    int64_t version = 1;
    std::string backend;
    std::string assembly;
    std::vector<std::string> using_libs;
    std::optional<JsonValue> style_css;

    skip_ws_and_comments();
    while (!eof() && peek() == '@') {
        advance(); // '@'
        std::string dir = read_ident();
        if (dir.empty()) {
            return fail("缺少 '@' 指令名称", err, err_line, err_col);
        }
        skip_horiz_ws();
        if (!eof() && (peek() == ':' || starts_with("："))) {
            consume_colon();
            skip_horiz_ws();
        }

        if (dir == "版本") {
            JsonValue v;
            if (!parse_value(v, err, err_line, err_col)) return false;
            if (v.kind != JsonValue::Kind::Int) {
                return fail("@版本 必须为整数", err, err_line, err_col);
            }
            version = v.int_val;
        } else if (dir == "后端") {
            std::string val;
            if (!eof() && (peek() == '"' || starts_with("“"))) {
                if (!parse_string_literal(val, err, err_line, err_col)) return false;
            } else {
                val = read_ident();
            }
            if (val != "algui" && val != "win32") {
                return fail("不支持的 @后端 值: \"" + val + "\"（应为 algui 或 win32）", err, err_line, err_col);
            }
            backend = std::move(val);
        } else if (dir == "程序集") {
            std::string val;
            if (!eof() && (peek() == '"' || starts_with("“"))) {
                if (!parse_string_literal(val, err, err_line, err_col)) return false;
            } else {
                val = read_ident();
            }
            if (val.empty()) return fail("@程序集 缺少名称", err, err_line, err_col);
            assembly = std::move(val);
        } else if (dir == "使用") {
            // Parse comma-separated library names on this directive line.
            while (!eof()) {
                skip_horiz_ws();
                if (eof() || peek() == '\n' || peek() == '\r' || starts_with("//") || starts_with("/*")) break;
                std::string lib;
                if (peek() == '"' || starts_with("“")) {
                    if (!parse_string_literal(lib, err, err_line, err_col)) return false;
                } else {
                    lib = read_key_token();
                }
                if (lib.empty()) {
                    return fail("@使用 列表包含无效库名", err, err_line, err_col);
                }
                using_libs.push_back(std::move(lib));
                skip_horiz_ws();
                if (!eof() && (peek() == ',' || starts_with("，"))) {
                    consume_comma();
                    continue;
                }
                break;
            }
        } else if (dir == "样式") {
            skip_ws_and_comments();
            if (!eof() && peek() == '{') {
                // Raw balanced CSS block -> string array of lines
                std::vector<std::string> css_lines;
                if (!parse_raw_css_block(css_lines, err, err_line, err_col)) return false;
                JsonValue arr = JsonValue::make_array();
                for (auto& ln : css_lines) {
                    arr.arr_val.push_back(JsonValue::make_string(std::move(ln)));
                }
                style_css = std::move(arr);
            } else {
                JsonValue v;
                if (!parse_value(v, err, err_line, err_col)) return false;
                style_css = std::move(v);
            }
        } else {
            return fail("未知的顶层指令: @" + dir, err, err_line, err_col);
        }
        skip_ws_and_comments();
    }

    // Expect root block: 窗口 <Name> { ... } or 页面 <Name> { ... }
    std::string root_kw = read_ident();
    bool is_page = false;
    if (root_kw == "窗口") {
        is_page = false;
    } else if (root_kw == "页面") {
        is_page = true;
    } else {
        return fail("期望顶层 '窗口' 或 '页面' 声明，实际遇到: \"" + root_kw + "\"", err, err_line, err_col);
    }

    skip_ws_and_comments();
    std::string win_name;
    if (!eof() && peek() != '{') {
        if (peek() == '"' || starts_with("“")) {
            if (!parse_string_literal(win_name, err, err_line, err_col)) return false;
        } else {
            win_name = read_ident();
        }
        skip_ws_and_comments();
    }

    if (eof() || peek() != '{') {
        return fail("期望 '{' 开启窗口体", err, err_line, err_col);
    }

    if (backend.empty()) {
        backend = opts_.default_backend.empty() ? "algui" : opts_.default_backend;
    }
    if (backend == "win32" && is_page) {
        return fail("Win32 后端不支持 '页面' 根节点，请使用 '窗口'", err, err_line, err_col);
    }

    JsonValue win_obj = JsonValue::make_object();
    JsonValue menus_arr = JsonValue::make_array();
    if (!parse_node_block(win_obj, /*is_root=*/true, /*is_menu=*/false, &menus_arr, err, err_line, err_col)) {
        return false;
    }

    skip_ws_and_comments();
    if (!eof()) {
        return fail("窗口块后存在多余内容", err, err_line, err_col);
    }

    JsonValue root = JsonValue::make_object();
    root.set("version", JsonValue::make_int(version));
    root.set("backend", JsonValue::make_string(backend));
    root.set("kind", JsonValue::make_string(
        backend == "win32" ? "win32_form" : (is_page ? "algui_page" : "algui_window")));
    if (!win_name.empty()) {
        root.set("name", JsonValue::make_string(std::move(win_name)));
    }
    if (!assembly.empty()) {
        root.set("assembly", JsonValue::make_string(std::move(assembly)));
    }
    if (!using_libs.empty()) {
        JsonValue us = JsonValue::make_array();
        for (auto& lib : using_libs) {
            us.arr_val.push_back(JsonValue::make_string(std::move(lib)));
        }
        root.set("using", std::move(us));
    }
    root.set("window", std::move(win_obj));
    if (!menus_arr.arr_val.empty()) {
        root.set("menus", std::move(menus_arr));
    }
    if (style_css.has_value()) {
        root.set("styleCss", std::move(*style_css));
    }

    if (!canonicalize_ui_dom(root, opts_, err)) {
        err_line = line_;
        err_col = col();
        return false;
    }
    out_root = std::move(root);
    return true;
}

bool EuiParser::parse_node_block(JsonValue& node,
                                 bool is_root,
                                 bool is_menu,
                                 JsonValue* root_menus_out,
                                 std::string& err,
                                 uint32_t& err_line,
                                 uint32_t& err_col) {
    if (eof() || peek() != '{') return fail("期望 '{'", err, err_line, err_col);
    advance(); // '{'

    JsonValue children = JsonValue::make_array();
    std::optional<JsonValue> rect_l, rect_t, rect_w, rect_h;
    size_t first_rect_pos = std::string::npos;

    skip_ws_and_comments();
    while (!eof() && peek() != '}') {
        // Skip stray separators
        if (peek() == ',' || starts_with("，") || peek() == ';' || starts_with("；")) {
            if (peek() == ',' || peek() == ';') ++pos_;
            else pos_ += 3;
            skip_ws_and_comments();
            continue;
        }

        // Read leading token (could be quoted string key/type, @私有数据, or identifier/qualified type)
        std::string first;
        bool first_was_quoted = false;
        if (peek() == '"' || starts_with("“")) {
            first_was_quoted = true;
            if (!parse_string_literal(first, err, err_line, err_col)) return false;
        } else {
            first = read_key_token();
        }
        if (first.empty()) {
            return fail("块内遇到无效记号", err, err_line, err_col);
        }
        skip_ws_and_comments();

        // Case 1: Property `key: value`
        if (is_colon_next()) {
            consume_colon();
            skip_ws_and_comments();
            JsonValue val;
            if (!parse_value(val, err, err_line, err_col)) return false;

            const std::string mapped = first_was_quoted ? first : map_prop_to_json(first, is_menu);
            if (!is_menu && (mapped == "left" || mapped == "top" || mapped == "width" || mapped == "height")) {
                if (first_rect_pos == std::string::npos) first_rect_pos = node.obj_val.size();
                if (mapped == "left") rect_l = std::move(val);
                else if (mapped == "top") rect_t = std::move(val);
                else if (mapped == "width") rect_w = std::move(val);
                else rect_h = std::move(val);
            } else {
                node.set(mapped, std::move(val));
            }
            skip_ws_and_comments();
            continue;
        }

        // Case 2: Raw object sub-blocks `样式 { ... }` and `属性 { ... }`
        if (!first_was_quoted && !is_menu && (first == "样式" || first == "属性") && !eof() && peek() == '{') {
            JsonValue sub;
            if (!parse_raw_object_block(sub, err, err_line, err_col)) return false;
            node.set(first == "样式" ? "style" : "properties", std::move(sub));
            skip_ws_and_comments();
            continue;
        }

        // Case 3: Win32 Menu blocks (`菜单`, `菜单项`, `分隔条`)
        if (!first_was_quoted && (is_root || is_menu) &&
            (first == "菜单" || first == "菜单项" || first == "分隔条")) {
            JsonValue menu_node = JsonValue::make_object();
            std::string mname;
            if (!eof() && peek() != '{') {
                if (peek() == '"' || starts_with("“")) {
                    if (!parse_string_literal(mname, err, err_line, err_col)) return false;
                } else {
                    mname = read_ident();
                }
                skip_ws_and_comments();
            }
            if (!mname.empty()) {
                menu_node.set("name", JsonValue::make_string(std::move(mname)));
            }
            if (eof() || peek() != '{') {
                return fail("菜单声明 '" + first + "' 缺少 '{'", err, err_line, err_col);
            }
            if (!parse_node_block(menu_node, /*is_root=*/false, /*is_menu=*/true, nullptr, err, err_line, err_col)) {
                return false;
            }
            if (first == "分隔条" && !menu_node.find("caption")) {
                menu_node.set("caption", JsonValue::make_string("-"));
            }
            if (is_root && root_menus_out) {
                root_menus_out->arr_val.push_back(std::move(menu_node));
            } else {
                children.arr_val.push_back(std::move(menu_node));
            }
            skip_ws_and_comments();
            continue;
        }

        // Case 4: Child control `<WidgetType> [<ControlName>] { ... }`
        if (is_menu) {
            return fail("菜单块内仅允许属性或嵌套 菜单/菜单项/分隔条，意外遇到: \"" + first + "\"",
                        err, err_line, err_col);
        }

        std::string child_name;
        if (!eof() && peek() != '{') {
            if (peek() == '"' || starts_with("“")) {
                if (!parse_string_literal(child_name, err, err_line, err_col)) return false;
            } else {
                child_name = read_ident();
            }
            skip_ws_and_comments();
        }
        if (eof() || peek() != '{') {
            return fail("控件声明 '" + first + "' 后期望 ':' 或 '{'", err, err_line, err_col);
        }

        JsonValue child = JsonValue::make_object();
        child.set("type", JsonValue::make_string(std::move(first)));
        if (!child_name.empty()) {
            child.set("name", JsonValue::make_string(std::move(child_name)));
        }
        if (!parse_node_block(child, /*is_root=*/false, /*is_menu=*/false, nullptr, err, err_line, err_col)) {
            return false;
        }
        children.arr_val.push_back(std::move(child));
        skip_ws_and_comments();
    }

    if (eof() || peek() != '}') return fail("块缺少闭合 '}'", err, err_line, err_col);
    advance(); // '}'

    // Fold (left, top, width, height) -> "rect": [l, t, w, h] when all 4 are present.
    if (!is_menu && first_rect_pos != std::string::npos) {
        std::vector<std::pair<std::string, JsonValue>> inserted;
        if (rect_l && rect_t && rect_w && rect_h && !node.find("rect")) {
            JsonValue r = JsonValue::make_array();
            r.arr_val.push_back(std::move(*rect_l));
            r.arr_val.push_back(std::move(*rect_t));
            r.arr_val.push_back(std::move(*rect_w));
            r.arr_val.push_back(std::move(*rect_h));
            inserted.emplace_back("rect", std::move(r));
        } else {
            if (rect_l) inserted.emplace_back("left", std::move(*rect_l));
            if (rect_t) inserted.emplace_back("top", std::move(*rect_t));
            if (rect_w) inserted.emplace_back("width", std::move(*rect_w));
            if (rect_h) inserted.emplace_back("height", std::move(*rect_h));
        }
        const size_t insert_idx = std::min(first_rect_pos, node.obj_val.size());
        node.obj_val.insert(node.obj_val.begin() + static_cast<std::ptrdiff_t>(insert_idx),
                            std::make_move_iterator(inserted.begin()),
                            std::make_move_iterator(inserted.end()));
    }

    if (!children.arr_val.empty()) {
        node.set("children", std::move(children));
    }
    return true;
}

} // namespace ui_dsl_detail

UiConvertResult eui_to_json(std::string_view eui_utf8, const UiConvertOptions& opts) {
    using namespace ui_dsl_detail;
    UiConvertResult res;
    EuiParser parser(eui_utf8, opts);
    JsonValue dom;
    if (!parser.parse(dom, res.error, res.error_line, res.error_col)) {
        res.ok = false;
        return res;
    }
    res.output = serialize_json(dom, opts.pretty);
    return res;
}

} // namespace easy_lang
