#include "easy_lang/ui_dsl.hpp"
#include "easy_lang/lexer.hpp"

#include <yyjson.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <utility>
#include <vector>

namespace easy_lang {

namespace {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

// Ordered JSON Value DOM (exact int64 / uint64 / double / key-order fidelity)

struct JsonValue {
    enum class Kind : uint8_t {
        Null,
        Bool,
        Int,
        UInt,
        Double,
        String,
        Array,
        Object,
    };

    Kind kind = Kind::Null;
    bool bool_val = false;
    int64_t int_val = 0;
    uint64_t uint_val = 0;
    double double_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::vector<std::pair<std::string, JsonValue>> obj_val;

    static JsonValue make_null() { return JsonValue{}; }
    static JsonValue make_bool(bool b) { JsonValue v; v.kind = Kind::Bool; v.bool_val = b; return v; }
    static JsonValue make_int(int64_t x) { JsonValue v; v.kind = Kind::Int; v.int_val = x; return v; }
    static JsonValue make_uint(uint64_t x) { JsonValue v; v.kind = Kind::UInt; v.uint_val = x; return v; }
    static JsonValue make_double(double d) { JsonValue v; v.kind = Kind::Double; v.double_val = d; return v; }
    static JsonValue make_string(std::string s) { JsonValue v; v.kind = Kind::String; v.str_val = std::move(s); return v; }
    static JsonValue make_array() { JsonValue v; v.kind = Kind::Array; return v; }
    static JsonValue make_object() { JsonValue v; v.kind = Kind::Object; return v; }

    JsonValue* find(std::string_view key) noexcept {
        if (kind != Kind::Object) return nullptr;
        for (auto& [k, v] : obj_val) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    const JsonValue* find(std::string_view key) const noexcept {
        if (kind != Kind::Object) return nullptr;
        for (const auto& [k, v] : obj_val) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    void set(std::string key, JsonValue val) {
        if (kind != Kind::Object) {
            kind = Kind::Object;
            obj_val.clear();
        }
        for (auto& [k, v] : obj_val) {
            if (k == key) {
                v = std::move(val);
                return;
            }
        }
        obj_val.emplace_back(std::move(key), std::move(val));
    }

    void erase(std::string_view key) {
        if (kind != Kind::Object) return;
        std::erase_if(obj_val, [&](const auto& kv) { return kv.first == key; });
    }
};

std::string_view strip_utf8_bom(std::string_view s) noexcept {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        return s.substr(3);
    }
    return s;
}

JsonValue from_yyjson(yyjson_val* val) {
    if (!val) return JsonValue::make_null();
    switch (yyjson_get_type(val)) {
        case YYJSON_TYPE_NULL:
            return JsonValue::make_null();
        case YYJSON_TYPE_BOOL:
            return JsonValue::make_bool(yyjson_get_bool(val));
        case YYJSON_TYPE_NUM: {
            const auto sub = yyjson_get_subtype(val);
            if (sub == YYJSON_SUBTYPE_UINT) {
                const uint64_t u = yyjson_get_uint(val);
                if (u <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                    return JsonValue::make_int(static_cast<int64_t>(u));
                }
                return JsonValue::make_uint(u);
            }
            if (sub == YYJSON_SUBTYPE_SINT) {
                return JsonValue::make_int(yyjson_get_sint(val));
            }
            return JsonValue::make_double(yyjson_get_real(val));
        }
        case YYJSON_TYPE_STR: {
            const char* s = yyjson_get_str(val);
            const size_t len = yyjson_get_len(val);
            return JsonValue::make_string(s ? std::string(s, len) : std::string{});
        }
        case YYJSON_TYPE_ARR: {
            JsonValue arr = JsonValue::make_array();
            arr.arr_val.reserve(yyjson_arr_size(val));
            size_t idx = 0, max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(val, idx, max, item) {
                arr.arr_val.push_back(from_yyjson(item));
            }
            return arr;
        }
        case YYJSON_TYPE_OBJ: {
            JsonValue obj = JsonValue::make_object();
            obj.obj_val.reserve(yyjson_obj_size(val));
            size_t idx = 0, max = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(val, idx, max, k, v) {
                const char* ks = yyjson_get_str(k);
                const size_t klen = yyjson_get_len(k);
                obj.obj_val.emplace_back(ks ? std::string(ks, klen) : std::string{}, from_yyjson(v));
            }
            return obj;
        }
        default:
            return JsonValue::make_null();
    }
}

yyjson_mut_val* to_yyjson(yyjson_mut_doc* doc, const JsonValue& v) {
    switch (v.kind) {
        case JsonValue::Kind::Null:
            return yyjson_mut_null(doc);
        case JsonValue::Kind::Bool:
            return yyjson_mut_bool(doc, v.bool_val);
        case JsonValue::Kind::Int:
            return yyjson_mut_sint(doc, v.int_val);
        case JsonValue::Kind::UInt:
            return yyjson_mut_uint(doc, v.uint_val);
        case JsonValue::Kind::Double:
            return yyjson_mut_real(doc, v.double_val);
        case JsonValue::Kind::String:
            return yyjson_mut_strncpy(doc, v.str_val.data(), v.str_val.size());
        case JsonValue::Kind::Array: {
            yyjson_mut_val* arr = yyjson_mut_arr(doc);
            for (const auto& item : v.arr_val) {
                yyjson_mut_arr_append(arr, to_yyjson(doc, item));
            }
            return arr;
        }
        case JsonValue::Kind::Object: {
            yyjson_mut_val* obj = yyjson_mut_obj(doc);
            for (const auto& [k, val] : v.obj_val) {
                yyjson_mut_val* mk = yyjson_mut_strncpy(doc, k.data(), k.size());
                yyjson_mut_obj_add(obj, mk, to_yyjson(doc, val));
            }
            return obj;
        }
    }
    return yyjson_mut_null(doc);
}

std::string serialize_json(const JsonValue& root, bool pretty) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};
    yyjson_mut_val* r = to_yyjson(doc, root);
    yyjson_mut_doc_set_root(doc, r);
    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    size_t len = 0;
    char* raw = yyjson_mut_write(doc, flags, &len);
    std::string out;
    if (raw) {
        out.assign(raw, len);
        std::free(raw);
    }
    yyjson_mut_doc_free(doc);
    if (pretty && !out.empty() && out.back() != '\n') {
        out.push_back('\n');
    }
    return out;
}

bool parse_jsonc_dom(std::string_view jsonc, JsonValue& out, std::string* error = nullptr) {
    const std::string_view clean = strip_utf8_bom(jsonc);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("JSONC 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }
    out = from_yyjson(yyjson_doc_get_root(doc));
    yyjson_doc_free(doc);
    return true;
}

bool json_equal_impl(const JsonValue& a, const JsonValue& b, std::string_view path, std::string* diff) {
    auto numeric_value = [](const JsonValue& v, double& d, bool& is_int, int64_t& iv, uint64_t& uv) -> bool {
        if (v.kind == JsonValue::Kind::Int) {
            is_int = true; iv = v.int_val; uv = v.int_val >= 0 ? static_cast<uint64_t>(v.int_val) : 0;
            d = static_cast<double>(v.int_val);
            return true;
        }
        if (v.kind == JsonValue::Kind::UInt) {
            is_int = true; uv = v.uint_val; iv = 0;
            d = static_cast<double>(v.uint_val);
            return true;
        }
        if (v.kind == JsonValue::Kind::Double) {
            is_int = false; d = v.double_val; iv = 0; uv = 0;
            return true;
        }
        return false;
    };

    double da = 0, db = 0;
    bool ia = false, ib = false;
    int64_t iva = 0, ivb = 0;
    uint64_t uva = 0, uvb = 0;
    if (numeric_value(a, da, ia, iva, uva) && numeric_value(b, db, ib, ivb, uvb)) {
        if (a.kind == JsonValue::Kind::Int && b.kind == JsonValue::Kind::Int) {
            if (iva == ivb) return true;
        } else if (a.kind == JsonValue::Kind::UInt && b.kind == JsonValue::Kind::UInt) {
            if (uva == uvb) return true;
        } else if (a.kind == JsonValue::Kind::Int && b.kind == JsonValue::Kind::UInt) {
            if (iva >= 0 && static_cast<uint64_t>(iva) == uvb) return true;
        } else if (a.kind == JsonValue::Kind::UInt && b.kind == JsonValue::Kind::Int) {
            if (ivb >= 0 && uva == static_cast<uint64_t>(ivb)) return true;
        } else {
            if (std::fabs(da - db) <= 1e-12 * std::max(1.0, std::max(std::fabs(da), std::fabs(db)))) return true;
        }
        if (diff) *diff = "数值不匹配 @" + std::string(path);
        return false;
    }

    if (a.kind != b.kind) {
        if (diff) *diff = "类型不匹配 @" + std::string(path);
        return false;
    }

    switch (a.kind) {
        case JsonValue::Kind::Null:
            return true;
        case JsonValue::Kind::Bool:
            if (a.bool_val != b.bool_val) {
                if (diff) *diff = "布尔值不匹配 @" + std::string(path);
                return false;
            }
            return true;
        case JsonValue::Kind::String:
            if (a.str_val != b.str_val) {
                if (diff) *diff = "字符串不匹配 @" + std::string(path) + ": \"" + a.str_val + "\" vs \"" + b.str_val + "\"";
                return false;
            }
            return true;
        case JsonValue::Kind::Array:
            if (a.arr_val.size() != b.arr_val.size()) {
                if (diff) *diff = "数组长度不匹配 @" + std::string(path);
                return false;
            }
            for (size_t i = 0; i < a.arr_val.size(); ++i) {
                if (!json_equal_impl(a.arr_val[i], b.arr_val[i],
                                     std::string(path) + "[" + std::to_string(i) + "]", diff)) {
                    return false;
                }
            }
            return true;
        case JsonValue::Kind::Object:
            if (a.obj_val.size() != b.obj_val.size()) {
                if (diff) *diff = "对象键数量不匹配 @" + std::string(path);
                return false;
            }
            for (const auto& [k, va] : a.obj_val) {
                const JsonValue* vb = b.find(k);
                if (!vb) {
                    if (diff) *diff = "缺失键 '" + k + "' @" + std::string(path);
                    return false;
                }
                if (!json_equal_impl(va, *vb, std::string(path) + "." + k, diff)) {
                    return false;
                }
            }
            return true;
        default:
            return false;
    }
}

// Bijective Property Alias Tables (.ui.ez Chinese <-> .ui.json English)

struct PropAlias {
    std::string_view cn;
    std::string_view en;
};

constexpr PropAlias kControlAliases[] = {
    {"左",      "left"},
    {"顶",      "top"},
    {"宽",      "width"},
    {"高",      "height"},
    {"标题",    "title"},
    {"文本",    "text"},
    {"可视",    "visible"},
    {"禁止",    "disabled"},
    {"可用",    "enabled"},
    {"选中",    "checked"},
    {"可停留",  "tabStop"},
    {"停留顺序", "tabIndex"},
    {"锁定",    "locked"},
    {"标记",    "tag"},
    {"备注",    "remark"},
    {"鼠标指针", "cursor"},
    {"子夹",    "tabPage"},
    {"布局",    "layout"},
    {"类",      "class"},
    {"快捷键",  "hotKey"},
    {"初始页面", "initialPage"},
    {"样式",    "style"},
    {"属性",    "properties"},
};

constexpr PropAlias kMenuAliases[] = {
    {"标题",    "caption"},
    {"快捷键",  "hotKey"},
    {"选中",    "checked"},
    {"禁止",    "disabled"},
    {"可视",    "visible"},
    {"备注",    "remark"},
};

std::string map_prop_to_json(std::string_view key, bool is_menu) {
    if (key == "@私有数据" || key == "@不透明数据") return "legacyBlob";
    if (is_menu) {
        for (const auto& a : kMenuAliases) {
            if (key == a.cn) return std::string(a.en);
        }
        return std::string(key);
    }
    if (key == "左边") return "left";
    if (key == "顶边") return "top";
    if (key == "宽度") return "width";
    if (key == "高度") return "height";
    for (const auto& a : kControlAliases) {
        if (key == a.cn) return std::string(a.en);
    }
    return std::string(key);
}

std::string map_prop_to_eui(std::string_view key, bool is_menu) {
    if (key == "legacyBlob" || key == "opaqueBlob") return "@私有数据";
    if (is_menu) {
        for (const auto& a : kMenuAliases) {
            if (key == a.en) return std::string(a.cn);
        }
        return std::string(key);
    }
    for (const auto& a : kControlAliases) {
        if (key == a.en) return std::string(a.cn);
    }
    return std::string(key);
}

bool validate_ref_string_if_needed(std::string_view val, bool validate_paths, std::string& err) {
    if (!validate_paths) return true;
    if (val.starts_with("@file:")) {
        const std::string_view p = val.substr(6);
        if (!is_safe_project_rel_path(p)) {
            err = "不安全的 @file 相对路径: \"" + std::string(p) + "\"";
            return false;
        }
    } else if (val.starts_with("@asset:")) {
        const std::string_view p = val.substr(7);
        if (!is_safe_project_rel_path(p)) {
            err = "不安全的 @asset 相对路径: \"" + std::string(p) + "\"";
            return false;
        }
    }
    return true;
}

bool validate_all_paths_in_dom(const JsonValue& v, std::string& err) {
    if (v.kind == JsonValue::Kind::String) {
        return validate_ref_string_if_needed(v.str_val, true, err);
    }
    if (v.kind == JsonValue::Kind::Array) {
        for (const auto& item : v.arr_val) {
            if (!validate_all_paths_in_dom(item, err)) return false;
        }
    } else if (v.kind == JsonValue::Kind::Object) {
        for (const auto& [k, val] : v.obj_val) {
            (void)k;
            if (!validate_all_paths_in_dom(val, err)) return false;
        }
    }
    return true;
}

// Canonicalize UI JSON DOM

void normalize_node_dom(JsonValue& node) {
    if (node.kind != JsonValue::Kind::Object) return;
    // Normalize legacy alias "opaqueBlob" -> "legacyBlob"
    if (JsonValue* ob = node.find("opaqueBlob")) {
        if (!node.find("legacyBlob")) {
            JsonValue copy = std::move(*ob);
            node.erase("opaqueBlob");
            node.set("legacyBlob", std::move(copy));
        } else {
            node.erase("opaqueBlob");
        }
    }
    // Fold separate left/top/width/height into canonical "rect": [l, t, w, h] when all 4 exist.
    if (!node.find("rect") && node.find("left") && node.find("top") && node.find("width") && node.find("height")) {
        JsonValue rect = JsonValue::make_array();
        rect.arr_val.push_back(std::move(*node.find("left")));
        rect.arr_val.push_back(std::move(*node.find("top")));
        rect.arr_val.push_back(std::move(*node.find("width")));
        rect.arr_val.push_back(std::move(*node.find("height")));
        size_t pos = 0;
        for (; pos < node.obj_val.size(); ++pos) {
            const auto& k = node.obj_val[pos].first;
            if (k == "left" || k == "top" || k == "width" || k == "height") break;
        }
        node.erase("left");
        node.erase("top");
        node.erase("width");
        node.erase("height");
        pos = std::min(pos, node.obj_val.size());
        node.obj_val.insert(node.obj_val.begin() + static_cast<std::ptrdiff_t>(pos),
                            std::make_pair(std::string("rect"), std::move(rect)));
    }
    if (JsonValue* children = node.find("children"); children && children->kind == JsonValue::Kind::Array) {
        for (auto& ch : children->arr_val) {
            normalize_node_dom(ch);
        }
    }
}

bool canonicalize_ui_dom(JsonValue& root, const UiConvertOptions& opts, std::string& err) {
    if (root.kind != JsonValue::Kind::Object) {
        err = "UI JSON 根节点必须是对象";
        return false;
    }

    // Version
    int64_t version = 1;
    if (const JsonValue* ver = root.find("version")) {
        if (ver->kind == JsonValue::Kind::Int) version = ver->int_val;
        else if (ver->kind == JsonValue::Kind::UInt) version = static_cast<int64_t>(ver->uint_val);
    }

    // Backend & Kind resolution
    std::string backend;
    std::string kind;
    if (const JsonValue* b = root.find("backend"); b && b->kind == JsonValue::Kind::String) {
        backend = b->str_val;
    }
    if (const JsonValue* k = root.find("kind"); k && k->kind == JsonValue::Kind::String) {
        kind = k->str_val;
    }
    if (backend.empty()) {
        if (kind == "win32_form") backend = "win32";
        else if (kind == "algui_window" || kind == "algui_page") backend = "algui";
        else backend = opts.default_backend.empty() ? "algui" : opts.default_backend;
    }
    if (backend != "algui" && backend != "win32") {
        err = "不支持的 UI 后端: \"" + backend + "\"（仅支持 \"algui\" 或 \"win32\"）";
        return false;
    }
    if (kind.empty()) {
        kind = (backend == "win32") ? "win32_form" : "algui_window";
    }
    if (backend == "win32" && kind != "win32_form") {
        err = "Win32 后端的 kind 必须为 \"win32_form\"";
        return false;
    }
    if (backend == "algui" && kind != "algui_window" && kind != "algui_page") {
        err = "AlGUI 后端的 kind 必须为 \"algui_window\" 或 \"algui_page\"";
        return false;
    }

    if (JsonValue* win = root.find("window")) {
        if (!root.find("name")) {
            if (JsonValue* wn = win->find("name"); wn && wn->kind == JsonValue::Kind::String && !wn->str_val.empty()) {
                root.set("name", *wn);
                win->erase("name");
            }
        }
        normalize_node_dom(*win);
    }

    if (opts.validate_paths && !validate_all_paths_in_dom(root, err)) {
        return false;
    }

    // Rebuild root in canonical field order while preserving any extra fields.
    JsonValue out = JsonValue::make_object();
    out.set("version", JsonValue::make_int(version));
    out.set("backend", JsonValue::make_string(backend));
    out.set("kind", JsonValue::make_string(kind));

    if (const JsonValue* name = root.find("name"); name && name->kind == JsonValue::Kind::String && !name->str_val.empty()) {
        out.set("name", *name);
    }
    if (const JsonValue* assembly = root.find("assembly"); assembly && assembly->kind == JsonValue::Kind::String && !assembly->str_val.empty()) {
        out.set("assembly", *assembly);
    }
    if (const JsonValue* us = root.find("using"); us && us->kind == JsonValue::Kind::Array && !us->arr_val.empty()) {
        out.set("using", *us);
    }
    if (const JsonValue* win = root.find("window")) {
        out.set("window", *win);
    }
    if (const JsonValue* menus = root.find("menus"); menus && menus->kind == JsonValue::Kind::Array && !menus->arr_val.empty()) {
        out.set("menus", *menus);
    }
    if (const JsonValue* css = root.find("styleCss")) {
        out.set("styleCss", *css);
    }
    for (const auto& [k, v] : root.obj_val) {
        if (k == "version" || k == "backend" || k == "kind" || k == "name" ||
            k == "assembly" || k == "using" || k == "window" || k == "menus" || k == "styleCss") {
            continue;
        }
        out.set(k, v);
    }

    root = std::move(out);
    return true;
}

// *.ui.ez Recursive-Descent Parser

class EuiParser {
public:
    EuiParser(std::string_view src, const UiConvertOptions& opts)
        : src_(strip_utf8_bom(src)), opts_(opts) {}

    bool parse(JsonValue& out_root, std::string& err, uint32_t& err_line, uint32_t& err_col) {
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

private:
    std::string_view src_;
    const UiConvertOptions& opts_;
    size_t pos_ = 0;
    uint32_t line_ = 1;
    size_t line_start_ = 0;

    bool eof() const noexcept { return pos_ >= src_.size(); }
    char peek() const noexcept { return eof() ? '\0' : src_[pos_]; }
    uint32_t col() const noexcept { return static_cast<uint32_t>(pos_ - line_start_) + 1u; }
    bool starts_with(std::string_view s) const noexcept { return src_.substr(pos_).starts_with(s); }

    bool fail(std::string msg, std::string& err, uint32_t& err_line, uint32_t& err_col) const {
        err = std::move(msg);
        err_line = line_;
        err_col = col();
        return false;
    }

    void advance(size_t n = 1) noexcept {
        for (size_t k = 0; k < n && pos_ < src_.size(); ++k) {
            if (src_[pos_] == '\n') {
                ++pos_;
                ++line_;
                line_start_ = pos_;
            } else {
                ++pos_;
            }
        }
    }

    void skip_horiz_ws() noexcept {
        while (!eof()) {
            if (peek() == ' ' || peek() == '\t') {
                ++pos_;
            } else if (starts_with("　")) {
                pos_ += 3;
            } else {
                break;
            }
        }
    }

    void skip_ws_and_comments() noexcept {
        while (!eof()) {
            if (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n') {
                advance();
            } else if (starts_with("　")) {
                pos_ += 3;
            } else if (starts_with("//")) {
                pos_ += 2;
                while (!eof() && peek() != '\n') ++pos_;
            } else if (starts_with("/*")) {
                pos_ += 2;
                while (!eof() && !starts_with("*/")) advance();
                if (starts_with("*/")) pos_ += 2;
            } else {
                break;
            }
        }
    }

    void consume_colon() noexcept {
        if (peek() == ':') ++pos_;
        else if (starts_with("：")) pos_ += 3;
    }

    void consume_comma() noexcept {
        if (peek() == ',') ++pos_;
        else if (starts_with("，")) pos_ += 3;
    }

    bool is_colon_next() const noexcept {
        if (eof()) return false;
        if (peek() == ':') return !(pos_ + 1 < src_.size() && src_[pos_ + 1] == ':');
        if (starts_with("：")) return !starts_with("：：");
        return false;
    }

    std::string read_ident() {
        const size_t start = pos_;
        if (eof() || !is_ident_start_utf8(src_, pos_)) return {};
        while (!eof() && is_ident_continue_utf8(src_, pos_)) {
            const size_t len = utf8_char_length(static_cast<unsigned char>(src_[pos_]));
            pos_ += (pos_ + len <= src_.size()) ? len : (src_.size() - pos_);
        }
        return std::string(src_.substr(start, pos_ - start));
    }

    // Reads identifier possibly containing '-' (for CSS keys like background-color)
    // or '::' (for qualified widget types like iext::超级列表框) or leading '@'.
    std::string read_key_token() {
        const size_t start = pos_;
        if (!eof() && peek() == '@') ++pos_;
        if (eof() || !is_ident_start_utf8(src_, pos_)) {
            pos_ = start;
            return {};
        }
        while (!eof()) {
            if (is_ident_continue_utf8(src_, pos_)) {
                const size_t len = utf8_char_length(static_cast<unsigned char>(src_[pos_]));
                pos_ += (pos_ + len <= src_.size()) ? len : (src_.size() - pos_);
            } else if (peek() == '-' && pos_ + 1 < src_.size() && is_ident_continue_utf8(src_, pos_ + 1)) {
                ++pos_;
            } else if (starts_with("::") && pos_ + 2 < src_.size() && is_ident_start_utf8(src_, pos_ + 2)) {
                pos_ += 2;
            } else {
                break;
            }
        }
        return std::string(src_.substr(start, pos_ - start));
    }

    bool parse_string_literal(std::string& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        out.clear();
        if (peek() == '"') {
            ++pos_;
            while (!eof()) {
                const char ch = peek();
                if (ch == '"') {
                    ++pos_;
                    return true;
                }
                if (ch == '\n' || ch == '\r') {
                    return fail("字符串字面量未闭合", err, err_line, err_col);
                }
                if (ch == '\\') {
                    ++pos_;
                    if (eof()) return fail("字符串转义不完整", err, err_line, err_col);
                    const char esc = peek();
                    ++pos_;
                    switch (esc) {
                        case '"':  out.push_back('"');  break;
                        case '\\': out.push_back('\\'); break;
                        case '/':  out.push_back('/');  break;
                        case 'b':  out.push_back('\b'); break;
                        case 'f':  out.push_back('\f'); break;
                        case 'n':  out.push_back('\n'); break;
                        case 'r':  out.push_back('\r'); break;
                        case 't':  out.push_back('\t'); break;
                        case 'u': {
                            if (pos_ + 4 > src_.size()) {
                                return fail("\\u 转义需要 4 位十六进制数字", err, err_line, err_col);
                            }
                            uint32_t cp = 0;
                            for (int k = 0; k < 4; ++k) {
                                const char hc = src_[pos_ + k];
                                int hv = -1;
                                if (hc >= '0' && hc <= '9') hv = hc - '0';
                                else if (hc >= 'a' && hc <= 'f') hv = 10 + (hc - 'a');
                                else if (hc >= 'A' && hc <= 'F') hv = 10 + (hc - 'A');
                                if (hv < 0) return fail("无效的 \\u 十六进制转义", err, err_line, err_col);
                                cp = (cp << 4u) | static_cast<uint32_t>(hv);
                            }
                            pos_ += 4;
                            if (cp <= 0x7Fu) {
                                out.push_back(static_cast<char>(cp));
                            } else if (cp <= 0x7FFu) {
                                out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            } else {
                                out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
                                out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            }
                            break;
                        }
                        default:
                            out.push_back('\\');
                            out.push_back(esc);
                            break;
                    }
                    continue;
                }
                out.push_back(ch);
                ++pos_;
            }
            return fail("字符串字面量缺少闭合双引号", err, err_line, err_col);
        }
        if (starts_with("“")) {
            pos_ += 3;
            int depth = 1;
            while (!eof() && depth > 0) {
                if (starts_with("“")) {
                    ++depth;
                    out += "“";
                    pos_ += 3;
                } else if (starts_with("”")) {
                    --depth;
                    if (depth > 0) out += "”";
                    pos_ += 3;
                } else {
                    out.push_back(peek());
                    advance();
                }
            }
            if (depth != 0) return fail("中文字符串字面量缺少闭合引号 ”", err, err_line, err_col);
            return true;
        }
        return fail("期望字符串字面量", err, err_line, err_col);
    }

    bool parse_raw_css_block(std::vector<std::string>& out_lines,
                             std::string& err, uint32_t& err_line, uint32_t& err_col) {
        if (eof() || peek() != '{') return fail("期望 '{' 开启 @样式 块", err, err_line, err_col);
        advance(); // '{'
        const size_t body_start = pos_;
        int depth = 1;
        while (!eof() && depth > 0) {
            if (peek() == '"') {
                std::string dummy;
                if (!parse_string_literal(dummy, err, err_line, err_col)) return false;
                continue;
            }
            if (peek() == '{') ++depth;
            else if (peek() == '}') {
                --depth;
                if (depth == 0) break;
            }
            advance();
        }
        if (depth != 0) return fail("@样式 块缺少闭合 '}'", err, err_line, err_col);
        const std::string_view raw = src_.substr(body_start, pos_ - body_start);
        advance(); // '}'

        size_t i = 0;
        while (i < raw.size()) {
            size_t nl = raw.find('\n', i);
            if (nl == std::string_view::npos) nl = raw.size();
            std::string_view ln = raw.substr(i, nl - i);
            while (!ln.empty() && (ln.front() == ' ' || ln.front() == '\t' || ln.front() == '\r')) ln.remove_prefix(1);
            while (!ln.empty() && (ln.back() == ' ' || ln.back() == '\t' || ln.back() == '\r')) ln.remove_suffix(1);
            if (!ln.empty()) out_lines.emplace_back(ln);
            i = (nl < raw.size()) ? (nl + 1) : raw.size();
        }
        return true;
    }

    bool parse_at_ref_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        advance(); // '@'
        const std::string kw = read_ident();
        if (kw != "资源" && kw != "文件") {
            return fail("未知的值引用指令: @" + kw + "（仅支持 @资源(...) 与 @文件(...)）", err, err_line, err_col);
        }
        skip_ws_and_comments();
        if (eof() || (peek() != '(' && !starts_with("（"))) {
            return fail("@" + kw + " 后缺少 '('", err, err_line, err_col);
        }
        if (peek() == '(') ++pos_;
        else pos_ += 3;
        skip_ws_and_comments();
        std::string path;
        if (!parse_string_literal(path, err, err_line, err_col)) return false;
        skip_ws_and_comments();
        if (eof() || (peek() != ')' && !starts_with("）"))) {
            return fail("@" + kw + " 缺少闭合 ')'", err, err_line, err_col);
        }
        if (peek() == ')') ++pos_;
        else pos_ += 3;

        if (opts_.validate_paths && !is_safe_project_rel_path(path)) {
            return fail("@" + kw + " 包含不安全的相对路径: \"" + path + "\"", err, err_line, err_col);
        }
        const std::string prefix = (kw == "资源") ? "@asset:" : "@file:";
        out = JsonValue::make_string(prefix + path);
        return true;
    }

    bool parse_number_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        const size_t start = pos_;
        bool neg = false;
        if (peek() == '-') { neg = true; ++pos_; }
        else if (starts_with("－")) { neg = true; pos_ += 3; }
        else if (peek() == '+') { ++pos_; }
        else if (starts_with("＋")) { pos_ += 3; }

        if (eof() || !(peek() >= '0' && peek() <= '9')) {
            return fail("无效的数字字面量", err, err_line, err_col);
        }

        // Hex integer literal
        if (peek() == '0' && pos_ + 1 < src_.size() && (src_[pos_ + 1] == 'x' || src_[pos_ + 1] == 'X')) {
            pos_ += 2;
            std::string hex;
            while (!eof()) {
                const char ch = peek();
                if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) {
                    hex.push_back(ch);
                    ++pos_;
                } else if (ch == '_') {
                    ++pos_;
                } else {
                    break;
                }
            }
            if (hex.empty()) return fail("无效的十六进制数字", err, err_line, err_col);
            uint64_t uv = 0;
            const auto res = std::from_chars(hex.data(), hex.data() + hex.size(), uv, 16);
            if (res.ec != std::errc{}) return fail("十六进制数字溢出", err, err_line, err_col);
            if (neg) {
                out = JsonValue::make_int(-static_cast<int64_t>(uv));
            } else if (uv <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                out = JsonValue::make_int(static_cast<int64_t>(uv));
            } else {
                out = JsonValue::make_uint(uv);
            }
            return true;
        }

        std::string digits;
        if (neg) digits.push_back('-');
        bool is_float = false;
        while (!eof()) {
            const char ch = peek();
            if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; }
            else if (ch == '_') { ++pos_; }
            else break;
        }
        if (!eof() && peek() == '.' && pos_ + 1 < src_.size() &&
            src_[pos_ + 1] >= '0' && src_[pos_ + 1] <= '9') {
            is_float = true;
            digits.push_back('.');
            ++pos_;
            while (!eof()) {
                const char ch = peek();
                if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; }
                else if (ch == '_') { ++pos_; }
                else break;
            }
        }
        if (!eof() && (peek() == 'e' || peek() == 'E')) {
            is_float = true;
            digits.push_back('e');
            ++pos_;
            if (!eof() && (peek() == '+' || peek() == '-')) {
                digits.push_back(peek());
                ++pos_;
            }
            size_t exp_digits = 0;
            while (!eof()) {
                const char ch = peek();
                if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; ++exp_digits; }
                else if (ch == '_') { ++pos_; }
                else break;
            }
            if (exp_digits == 0) return fail("无效的科学计数法指数", err, err_line, err_col);
        }

        (void)start;
        if (is_float) {
            char* endp = nullptr;
            const double d = std::strtod(digits.c_str(), &endp);
            if (!endp || *endp != '\0') return fail("无效的浮点数字面量", err, err_line, err_col);
            out = JsonValue::make_double(d);
            return true;
        }
        if (!neg) {
            uint64_t uv = 0;
            const auto res = std::from_chars(digits.data(), digits.data() + digits.size(), uv, 10);
            if (res.ec == std::errc{} && res.ptr == digits.data() + digits.size()) {
                if (uv <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                    out = JsonValue::make_int(static_cast<int64_t>(uv));
                } else {
                    out = JsonValue::make_uint(uv);
                }
                return true;
            }
        } else {
            int64_t iv = 0;
            const auto res = std::from_chars(digits.data(), digits.data() + digits.size(), iv, 10);
            if (res.ec == std::errc{} && res.ptr == digits.data() + digits.size()) {
                out = JsonValue::make_int(iv);
                return true;
            }
        }
        char* endp = nullptr;
        const double d = std::strtod(digits.c_str(), &endp);
        if (!endp || *endp != '\0') return fail("数字字面量解析失败", err, err_line, err_col);
        out = JsonValue::make_double(d);
        return true;
    }

    bool parse_array_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        advance(); // '['
        out = JsonValue::make_array();
        skip_ws_and_comments();
        while (!eof() && peek() != ']') {
            JsonValue elem;
            if (!parse_value(elem, err, err_line, err_col)) return false;
            out.arr_val.push_back(std::move(elem));
            skip_ws_and_comments();
            if (!eof() && (peek() == ',' || starts_with("，"))) {
                consume_comma();
                skip_ws_and_comments();
                continue;
            }
            break;
        }
        if (eof() || peek() != ']') return fail("数组缺少闭合 ']'", err, err_line, err_col);
        advance(); // ']'
        return true;
    }

    bool parse_raw_object_block(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        if (eof() || peek() != '{') return fail("期望 '{' 开启对象", err, err_line, err_col);
        advance(); // '{'
        out = JsonValue::make_object();
        skip_ws_and_comments();
        while (!eof() && peek() != '}') {
            std::string key;
            if (peek() == '"' || starts_with("“")) {
                if (!parse_string_literal(key, err, err_line, err_col)) return false;
            } else {
                key = read_key_token();
            }
            if (key.empty()) return fail("对象属性缺少键名", err, err_line, err_col);
            skip_ws_and_comments();
            if (!is_colon_next()) return fail("对象属性键 \"" + key + "\" 后缺少 ':'", err, err_line, err_col);
            consume_colon();
            skip_ws_and_comments();
            JsonValue val;
            if (!parse_value(val, err, err_line, err_col)) return false;
            out.set(std::move(key), std::move(val));
            skip_ws_and_comments();
            while (!eof() && (peek() == ',' || starts_with("，") || peek() == ';' || starts_with("；"))) {
                if (peek() == ',' || peek() == ';') ++pos_;
                else pos_ += 3;
                skip_ws_and_comments();
            }
        }
        if (eof() || peek() != '}') return fail("对象缺少闭合 '}'", err, err_line, err_col);
        advance(); // '}'
        return true;
    }

    bool parse_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
        skip_ws_and_comments();
        if (eof()) return fail("期望属性值，但到达文件末尾", err, err_line, err_col);

        if (peek() == '@') {
            return parse_at_ref_value(out, err, err_line, err_col);
        }
        if (peek() == '"' || starts_with("“")) {
            std::string s;
            if (!parse_string_literal(s, err, err_line, err_col)) return false;
            if (!validate_ref_string_if_needed(s, opts_.validate_paths, err)) {
                err_line = line_;
                err_col = col();
                return false;
            }
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (peek() == '[') {
            return parse_array_value(out, err, err_line, err_col);
        }
        if (peek() == '{') {
            return parse_raw_object_block(out, err, err_line, err_col);
        }
        if ((peek() >= '0' && peek() <= '9') || peek() == '-' || peek() == '+' ||
            starts_with("－") || starts_with("＋")) {
            return parse_number_value(out, err, err_line, err_col);
        }

        const std::string word = read_ident();
        if (word == "真" || word == "true") {
            out = JsonValue::make_bool(true);
            return true;
        }
        if (word == "假" || word == "false") {
            out = JsonValue::make_bool(false);
            return true;
        }
        if (word == "空" || word == "null") {
            out = JsonValue::make_null();
            return true;
        }
        if (!word.empty()) {
            out = JsonValue::make_string(word);
            return true;
        }
        return fail("期望属性值", err, err_line, err_col);
    }

    bool parse_node_block(JsonValue& node,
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
};

// *.ui.json -> *.ui.ez Emitter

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

bool is_safe_project_rel_path(std::string_view path) noexcept {
    if (path.empty()) return false;
    // Reject leading slash, backslash drive prefix, or Windows drive letters (e.g. C:/)
    if (path.front() == '/' || path.front() == '\\') return false;
    if (path.size() >= 2 &&
        ((path[0] >= 'a' && path[0] <= 'z') || (path[0] >= 'A' && path[0] <= 'Z')) &&
        path[1] == ':') {
        return false;
    }
    // Reject control characters and NUL bytes
    for (const char ch : path) {
        if (static_cast<unsigned char>(ch) < 0x20u) return false;
    }
    // Check path segments for '..' traversal
    int depth = 0;
    size_t i = 0;
    while (i < path.size()) {
        size_t sep = path.find_first_of("/\\", i);
        if (sep == std::string_view::npos) sep = path.size();
        const std::string_view seg = path.substr(i, sep - i);
        if (seg == "..") {
            return false;
        }
        if (!seg.empty() && seg != ".") {
            ++depth;
        }
        i = (sep < path.size()) ? (sep + 1) : path.size();
    }
    return depth > 0;
}

UiConvertResult eui_to_json(std::string_view eui_utf8, const UiConvertOptions& opts) {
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

UiConvertResult json_to_eui(std::string_view jsonc_utf8, const UiConvertOptions& opts) {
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

UiConvertResult canonicalize_ui_json(std::string_view jsonc_utf8, const UiConvertOptions& opts) {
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
    res.output = serialize_json(dom, opts.pretty);
    return res;
}

bool ui_json_structurally_equal(std::string_view jsonc_a,
                                std::string_view jsonc_b,
                                std::string* diff_error) {
    JsonValue a, b;
    if (!parse_jsonc_dom(jsonc_a, a, diff_error)) return false;
    if (!parse_jsonc_dom(jsonc_b, b, diff_error)) return false;
    return json_equal_impl(a, b, "$", diff_error);
}

} // namespace easy_lang
