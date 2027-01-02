#pragma once

// Internal shared declarations for the split ui_dsl translation units.

#include "easy_lang/ui_dsl.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang::ui_dsl_detail {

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

// Defined in ui_dsl_dom.cpp
std::string_view strip_utf8_bom(std::string_view s) noexcept;
std::string serialize_json(const JsonValue& root, bool pretty);
bool parse_jsonc_dom(std::string_view jsonc, JsonValue& out, std::string* error = nullptr);
bool json_equal_impl(const JsonValue& a, const JsonValue& b, std::string_view path, std::string* diff);

std::string map_prop_to_json(std::string_view key, bool is_menu);
std::string map_prop_to_eui(std::string_view key, bool is_menu);
bool validate_ref_string_if_needed(std::string_view val, bool validate_paths, std::string& err);
bool validate_all_paths_in_dom(const JsonValue& v, std::string& err);
bool canonicalize_ui_dom(JsonValue& root, const UiConvertOptions& opts, std::string& err);

// *.ui.ez Recursive-Descent Parser
// Lexical & literal/value methods defined in ui_dsl_parser.cpp;
// Top-level directives & AST block builder defined in ui_dsl_ast.cpp.
class EuiParser {
public:
    EuiParser(std::string_view src, const UiConvertOptions& opts)
        : src_(strip_utf8_bom(src)), opts_(opts) {}

    bool parse(JsonValue& out_root, std::string& err, uint32_t& err_line, uint32_t& err_col);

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

    bool fail(std::string msg, std::string& err, uint32_t& err_line, uint32_t& err_col) const;
    void advance(size_t n = 1) noexcept;
    void skip_horiz_ws() noexcept;
    void skip_ws_and_comments() noexcept;
    void consume_colon() noexcept;
    void consume_comma() noexcept;
    bool is_colon_next() const noexcept;

    std::string read_ident();
    std::string read_key_token();
    bool parse_string_literal(std::string& out, std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_raw_css_block(std::vector<std::string>& out_lines,
                             std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_at_ref_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_number_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_array_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_raw_object_block(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col);
    bool parse_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col);

    bool parse_node_block(JsonValue& node,
                          bool is_root,
                          bool is_menu,
                          JsonValue* root_menus_out,
                          std::string& err,
                          uint32_t& err_line,
                          uint32_t& err_col);
};

} // namespace easy_lang::ui_dsl_detail
