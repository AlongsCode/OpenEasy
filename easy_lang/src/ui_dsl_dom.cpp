#include "ui_dsl_internal.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace easy_lang {

namespace ui_dsl_detail {

namespace {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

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

} // namespace

std::string_view strip_utf8_bom(std::string_view s) noexcept {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        return s.substr(3);
    }
    return s;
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

bool parse_jsonc_dom(std::string_view jsonc, JsonValue& out, std::string* error) {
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

bool canonicalize_ui_dom(JsonValue& root, const UiConvertOptions& opts, std::string& err) {
    if (root.kind != JsonValue::Kind::Object) {
        err = "UI JSON 根节点必须是对象";
        return false;
    }

    int64_t version = 1;
    if (const JsonValue* ver = root.find("version")) {
        if (ver->kind == JsonValue::Kind::Int) version = ver->int_val;
        else if (ver->kind == JsonValue::Kind::UInt) version = static_cast<int64_t>(ver->uint_val);
    }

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

} // namespace ui_dsl_detail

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

UiConvertResult canonicalize_ui_json(std::string_view jsonc_utf8, const UiConvertOptions& opts) {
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
    res.output = serialize_json(dom, opts.pretty);
    return res;
}

bool ui_json_structurally_equal(std::string_view jsonc_a,
                                std::string_view jsonc_b,
                                std::string* diff_error) {
    using namespace ui_dsl_detail;
    JsonValue a, b;
    if (!parse_jsonc_dom(jsonc_a, a, diff_error)) return false;
    if (!parse_jsonc_dom(jsonc_b, b, diff_error)) return false;
    return json_equal_impl(a, b, "$", diff_error);
}

} // namespace easy_lang
