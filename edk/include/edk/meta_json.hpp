#pragma once

// 将内存中的 edk::abi::lib_info 及相关 NotifyLib 扩展（14/15/16/1040/1055）导出为 EDK v2 lib.meta.json。

#if !defined(__cplusplus) || (__cplusplus < 202002L && (!defined(_MSVC_LANG) || _MSVC_LANG < 202002L))
#error "edk/meta_json.hpp requires C++20 (/std:c++20 or -std=c++20)."
#endif

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace edk::meta {

inline constexpr std::uint32_t kMetaSchemaVersion = 2u;

struct ExportMetaOptions {
    std::string_view             file_stem{};
    std::span<const char* const> cmd_syms{};
    std::string_view             ide_contributes_raw_json{};
    bool                         pretty = true;
};

namespace detail {

[[nodiscard]] inline constexpr bool is_plausible_ptr(abi::notify_ret_t raw) noexcept {
    constexpr abi::notify_ret_t kMinAddr = 0x10000u;
    constexpr abi::notify_ret_t kMaxAddr = (~abi::notify_ret_t{0}) - 0x10000u;
    return raw != 0u && raw != abi::nr_err && raw >= kMinAddr && raw <= kMaxAddr;
}

[[nodiscard]] inline std::string_view cstr_view(const char* s) noexcept {
    return s ? std::string_view(s) : std::string_view{};
}

[[nodiscard]] inline std::string_view trim_json_ws(std::string_view sv) noexcept {
    auto is_ws = [](char c) noexcept {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (!sv.empty() && is_ws(sv.front())) sv.remove_prefix(1);
    while (!sv.empty() && is_ws(sv.back())) sv.remove_suffix(1);
    return sv;
}

// Strict RFC 8259 JSON syntax validator (used to validate `ide_contributes_raw_json`).
class JsonValidator {
public:
    explicit constexpr JsonValidator(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] bool validate() noexcept {
        skip_ws();
        if (!parse_value(0)) return false;
        skip_ws();
        return pos_ == src_.size();
    }

private:
    static constexpr int kMaxDepth = 256;

    std::string_view src_;
    std::size_t      pos_ = 0;

    void skip_ws() noexcept {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool match_literal(std::string_view lit) noexcept {
        if (src_.size() - pos_ < lit.size()) return false;
        if (src_.substr(pos_, lit.size()) != lit) return false;
        pos_ += lit.size();
        return true;
    }

    [[nodiscard]] static constexpr bool is_hex(char c) noexcept {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }

    [[nodiscard]] bool parse_string() noexcept {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        while (pos_ < src_.size()) {
            const unsigned char c = static_cast<unsigned char>(src_[pos_]);
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c < 0x20u) return false;
            if (c == '\\') {
                ++pos_;
                if (pos_ >= src_.size()) return false;
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"': case '\\': case '/': case 'b':
                    case 'f': case 'n': case 'r': case 't':
                        break;
                    case 'u':
                        if (src_.size() - pos_ < 4u) return false;
                        for (int i = 0; i < 4; ++i) {
                            if (!is_hex(src_[pos_++])) return false;
                        }
                        break;
                    default:
                        return false;
                }
            } else {
                ++pos_;
            }
        }
        return false;
    }

    [[nodiscard]] bool parse_number() noexcept {
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return false;
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            return false;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return false;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return false;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        return true;
    }

    [[nodiscard]] bool parse_array(int depth) noexcept {
        if (depth >= kMaxDepth) return false;
        ++pos_; // '['
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            skip_ws();
            if (!parse_value(depth + 1)) return false;
            skip_ws();
            if (pos_ >= src_.size()) return false;
            if (src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (src_[pos_] != ',') return false;
            ++pos_;
        }
    }

    [[nodiscard]] bool parse_object(int depth) noexcept {
        if (depth >= kMaxDepth) return false;
        ++pos_; // '{'
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            skip_ws();
            if (!parse_string()) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            skip_ws();
            if (!parse_value(depth + 1)) return false;
            skip_ws();
            if (pos_ >= src_.size()) return false;
            if (src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (src_[pos_] != ',') return false;
            ++pos_;
        }
    }

    [[nodiscard]] bool parse_value(int depth) noexcept {
        if (pos_ >= src_.size()) return false;
        switch (src_[pos_]) {
            case '{': return parse_object(depth);
            case '[': return parse_array(depth);
            case '"': return parse_string();
            case 't': return match_literal("true");
            case 'f': return match_literal("false");
            case 'n': return match_literal("null");
            default:
                if (src_[pos_] == '-' || (src_[pos_] >= '0' && src_[pos_] <= '9')) {
                    return parse_number();
                }
                return false;
        }
    }
};

// Self-contained RFC 8259 UTF-8 JSON emitter.
class JsonWriter {
public:
    explicit JsonWriter(bool pretty) : pretty_(pretty) {
        out_.reserve(4096);
    }

    [[nodiscard]] std::string take() noexcept {
        return std::move(out_);
    }

    void begin_object() {
        before_value();
        out_.push_back('{');
        stack_.push_back(Frame{ContainerKind::Object, 0, false});
    }

    void end_object() {
        const Frame f = stack_.back();
        stack_.pop_back();
        if (f.count > 0 && pretty_) {
            out_.push_back('\n');
            append_indent(stack_.size());
        }
        out_.push_back('}');
    }

    void begin_array() {
        before_value();
        out_.push_back('[');
        stack_.push_back(Frame{ContainerKind::Array, 0, false});
    }

    void end_array() {
        const Frame f = stack_.back();
        stack_.pop_back();
        if (f.count > 0 && pretty_) {
            out_.push_back('\n');
            append_indent(stack_.size());
        }
        out_.push_back(']');
    }

    void key(std::string_view k) {
        auto& top = stack_.back();
        if (top.count > 0) {
            out_.push_back(',');
        }
        if (pretty_) {
            out_.push_back('\n');
            append_indent(stack_.size());
        }
        append_escaped_string(k);
        out_.push_back(':');
        if (pretty_) out_.push_back(' ');
        ++top.count;
        top.expecting_value = true;
    }

    void write_null() {
        before_value();
        out_.append("null");
    }

    void write_bool(bool v) {
        before_value();
        out_.append(v ? "true" : "false");
    }

    void write_int(std::int64_t v) {
        before_value();
        char buf[32];
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
        if (ec == std::errc{}) {
            out_.append(buf, static_cast<std::size_t>(ptr - buf));
        } else {
            out_.push_back('0');
        }
    }

    void write_uint(std::uint64_t v) {
        before_value();
        char buf[32];
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
        if (ec == std::errc{}) {
            out_.append(buf, static_cast<std::size_t>(ptr - buf));
        } else {
            out_.push_back('0');
        }
    }

    void write_double_or_null(double v) {
        before_value();
        if (!std::isfinite(v)) {
            out_.append("null");
            return;
        }
        char buf[64];
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
        if (ec == std::errc{}) {
            out_.append(buf, static_cast<std::size_t>(ptr - buf));
        } else {
            out_.push_back('0');
        }
    }

    void write_string(std::string_view s) {
        before_value();
        append_escaped_string(s);
    }

    void write_raw_json(std::string_view raw) {
        before_value();
        out_.append(raw);
    }

    void field_null(std::string_view k) { key(k); write_null(); }
    void field_bool(std::string_view k, bool v) { key(k); write_bool(v); }
    void field_int(std::string_view k, std::int64_t v) { key(k); write_int(v); }
    void field_uint(std::string_view k, std::uint64_t v) { key(k); write_uint(v); }
    void field_string(std::string_view k, std::string_view v) { key(k); write_string(v); }
    void field_double_or_null(std::string_view k, double v) { key(k); write_double_or_null(v); }

private:
    enum class ContainerKind : std::uint8_t { Object, Array };
    struct Frame {
        ContainerKind kind;
        std::size_t   count;
        bool          expecting_value;
    };

    std::string        out_;
    std::vector<Frame> stack_;
    bool               pretty_;

    void append_indent(std::size_t depth) {
        out_.append(depth * 2u, ' ');
    }

    void before_value() {
        if (stack_.empty()) return;
        auto& top = stack_.back();
        if (top.kind == ContainerKind::Object) {
            top.expecting_value = false;
            return;
        }
        if (top.count > 0) {
            out_.push_back(',');
        }
        if (pretty_) {
            out_.push_back('\n');
            append_indent(stack_.size());
        }
        ++top.count;
    }

    void append_escaped_string(std::string_view s) {
        static constexpr char kHex[] = "0123456789abcdef";
        out_.push_back('"');
        for (const char ch : s) {
            const unsigned char c = static_cast<unsigned char>(ch);
            switch (c) {
                case '"':  out_.append("\\\""); break;
                case '\\': out_.append("\\\\"); break;
                case '\b': out_.append("\\b");  break;
                case '\f': out_.append("\\f");  break;
                case '\n': out_.append("\\n");  break;
                case '\r': out_.append("\\r");  break;
                case '\t': out_.append("\\t");  break;
                default:
                    if (c < 0x20u) {
                        out_.append("\\u00");
                        out_.push_back(kHex[(c >> 4u) & 0x0Fu]);
                        out_.push_back(kHex[c & 0x0Fu]);
                    } else {
                        out_.push_back(ch);
                    }
                    break;
            }
        }
        out_.push_back('"');
    }
};

[[nodiscard]] inline std::string format_double_bits_hex(double v) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    std::string out(18, '0');
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        out[static_cast<std::size_t>(2 + i)] = kHex[(bits >> shift) & 0x0Full];
    }
    return out;
}

inline void read_double_nul_list(const char* szz, std::vector<std::string_view>& out,
                                 std::size_t max_entries = 65536u) {
    if (!szz) return;
    const char* p = szz;
    std::size_t count = 0;
    while (*p != '\0' && count < max_entries) {
        const std::size_t len = std::strlen(p);
        out.emplace_back(p, len);
        p += len + 1u;
        ++count;
    }
}

inline void write_typed_default(JsonWriter& w, abi::data_type_t dt, bool has_default,
                                std::intptr_t raw_default) {
    w.key("default");
    if (!has_default) {
        w.write_null();
        return;
    }
    if (dt == abi::sdt_bool) {
        w.begin_object();
        w.field_string("kind", "bool");
        w.field_bool("value", raw_default != 0);
        w.end_object();
        return;
    }
    if (dt == abi::sdt_text) {
        const auto ptr_raw = static_cast<abi::notify_ret_t>(static_cast<std::uintptr_t>(raw_default));
        if (!is_plausible_ptr(ptr_raw)) {
            w.write_null();
            return;
        }
        w.begin_object();
        w.field_string("kind", "text");
        w.field_string("value", cstr_view(reinterpret_cast<const char*>(ptr_raw)));
        w.end_object();
        return;
    }
    w.begin_object();
    w.field_string("kind", "int");
    w.field_int("value", static_cast<std::int64_t>(raw_default));
    w.end_object();
}

inline void write_ary_spec(JsonWriter& w, const abi::byte_t* spec) {
    w.key("array_dims");
    w.begin_array();
    if (spec) {
        const std::uint8_t dims = spec[0];
        if (dims > 0u && dims <= 200u) {
            for (std::uint8_t d = 0; d < dims; ++d) {
                std::int32_t bound = 0;
                std::memcpy(&bound, spec + 1u + static_cast<std::size_t>(d) * sizeof(std::int32_t),
                            sizeof(std::int32_t));
                w.write_int(bound);
            }
        }
    }
    w.end_array();
}

} // namespace detail

// Validates whether `raw_json` is a syntactically valid RFC 8259 JSON value.
[[nodiscard]] inline bool is_valid_json(std::string_view raw_json) noexcept {
    detail::JsonValidator validator(raw_json);
    return validator.validate();
}

// Exports complete EDK v2 `lib.meta.json` text from an in-memory `edk::abi::lib_info`.
// Throws `std::invalid_argument` if `opts.ide_contributes_raw_json` is non-empty (after
// trimming whitespace) and fails RFC 8259 JSON validation.
[[nodiscard]] inline std::string export_library_meta_json(
    const abi::lib_info& lib,
    const ExportMetaOptions& opts = {})
{
    const std::string_view ide_contrib = detail::trim_json_ws(opts.ide_contributes_raw_json);
    if (!ide_contrib.empty() && !is_valid_json(ide_contrib)) {
        throw std::invalid_argument("edk::meta::export_library_meta_json: invalid ide_contributes_raw_json");
    }

    // Safely query optional library notify extensions.
    const std::int32_t cmd_count = (lib.m_pBeginCmdInfo && lib.m_nCmdCount > 0) ? lib.m_nCmdCount : 0;
    const char* const* notify_cmd_syms = nullptr;
    std::string_view notify_symbol{};
    std::vector<std::string_view> static_dep_libs;
    const edk::attrs::attr_schema_table* attr_table = nullptr;
    std::optional<edk::platform::TableSnapshot> platform_snapshot;

    if (lib.m_pfnNotify) {
        if (opts.cmd_syms.empty() && cmd_count > 0) {
            const auto r = lib.m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
            if (detail::is_plausible_ptr(r)) {
                notify_cmd_syms = reinterpret_cast<const char* const*>(r);
            }
        }
        {
            const auto r = lib.m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0);
            if (detail::is_plausible_ptr(r)) {
                notify_symbol = detail::cstr_view(reinterpret_cast<const char*>(r));
            }
        }
        {
            const auto r = lib.m_pfnNotify(abi::NotifyLib::GetDependentLibs, 0, 0);
            if (detail::is_plausible_ptr(r)) {
                detail::read_double_nul_list(reinterpret_cast<const char*>(r), static_dep_libs);
            }
        }
        {
            const auto r = lib.m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
            if (detail::is_plausible_ptr(r)) {
                const auto* tbl = reinterpret_cast<const edk::attrs::attr_schema_table*>(r);
                if (edk::attrs::is_valid_attr_schema_table(tbl, 4096u)) {
                    attr_table = tbl;
                }
            }
        }
        {
            const auto r = lib.m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0);
            if (detail::is_plausible_ptr(r)) {
                const auto* tbl = reinterpret_cast<const edk::platform::platform_support_table*>(r);
                if (edk::platform::is_valid_table(tbl)) {
                    platform_snapshot = edk::platform::TableSnapshot::from_abi_table(*tbl);
                }
            }
        }
    }

    detail::JsonWriter w(opts.pretty);
    w.begin_object();

    // ---- Top-level library metadata ----
    w.field_uint("schema_version", kMetaSchemaVersion);
    w.field_uint("format_version", lib.m_dwLibFormatVer);
    w.field_string("guid", detail::cstr_view(lib.m_szGuid));
    w.field_string("name", detail::cstr_view(lib.m_szName));
    w.field_string("file_stem", opts.file_stem);

    w.key("version");
    w.begin_object();
    w.field_int("major", lib.m_nMajorVersion);
    w.field_int("minor", lib.m_nMinorVersion);
    w.field_int("build", lib.m_nBuildNumber);
    w.end_object();

    w.key("requires");
    w.begin_object();
    w.field_int("sys_major", lib.m_nRqSysMajorVer);
    w.field_int("sys_minor", lib.m_nRqSysMinorVer);
    w.field_int("core_major", lib.m_nRqSysKrnlLibMajorVer);
    w.field_int("core_minor", lib.m_nRqSysKrnlLibMinorVer);
    w.end_object();

    w.field_int("language", abi::Raw(lib.m_nLanguage));
    w.field_uint("state", abi::Raw(lib.m_dwState));
    w.field_string("explain", detail::cstr_view(lib.m_szExplain));

    w.key("author");
    w.begin_object();
    w.field_string("name", detail::cstr_view(lib.m_szAuthor));
    w.field_string("zip_code", detail::cstr_view(lib.m_szZipCode));
    w.field_string("address", detail::cstr_view(lib.m_szAddress));
    w.field_string("phone", detail::cstr_view(lib.m_szPhoto));
    w.field_string("fax", detail::cstr_view(lib.m_szFax));
    w.field_string("email", detail::cstr_view(lib.m_szEmail));
    w.field_string("homepage", detail::cstr_view(lib.m_szHomePage));
    w.field_string("other", detail::cstr_view(lib.m_szOther));
    w.end_object();

    // Categories (m_szzCategory, bounded by m_nCategoryCount when > 0)
    w.key("categories");
    w.begin_array();
    if (lib.m_szzCategory && lib.m_nCategoryCount > 0) {
        std::vector<std::string_view> cats;
        detail::read_double_nul_list(lib.m_szzCategory, cats, static_cast<std::size_t>(lib.m_nCategoryCount));
        for (const auto cat : cats) {
            w.write_string(cat);
        }
    }
    w.end_array();

    // Runtime dependent files (m_szzDependFiles, double-NUL terminated)
    w.key("depend_files");
    w.begin_array();
    if (lib.m_szzDependFiles) {
        std::vector<std::string_view> deps;
        detail::read_double_nul_list(lib.m_szzDependFiles, deps);
        for (const auto dep : deps) {
            w.write_string(dep);
        }
    }
    w.end_array();

    // Static-link metadata (NotifyLib 15 + 16)
    w.key("static_link");
    w.begin_object();
    w.field_string("notify_symbol", notify_symbol);
    w.key("dependent_libs");
    w.begin_array();
    for (const auto dep_lib : static_dep_libs) {
        w.write_string(dep_lib);
    }
    w.end_array();
    w.end_object();

    // Extended platform table (NotifyLib::NasGetPlatformTable = 1055)
    w.key("platform_table");
    if (!platform_snapshot) {
        w.write_null();
    } else {
        w.begin_object();
        w.field_uint("abi_version", edk::platform::kPlatformTableAbiVersion);
        w.field_uint("lib_os", platform_snapshot->lib_os);
        w.field_uint("default_cmd_os", platform_snapshot->default_cmd_os);
        w.field_uint("default_type_os", platform_snapshot->default_type_os);
        w.field_uint("table_flags", platform_snapshot->table_flags);
        w.key("overrides");
        w.begin_array();
        for (const auto& ov : platform_snapshot->overrides) {
            w.begin_object();
            w.field_uint("kind", ov.kind);
            w.field_uint("index", ov.index);
            w.field_uint("mode", ov.mode);
            w.field_uint("os_mask", ov.os_mask);
            w.end_object();
        }
        w.end_array();
        w.end_object();
    }

    // Extension attribute schemas (NotifyLib::NasGetAttrSchema = 1040)
    w.key("attr_schemas");
    w.begin_array();
    if (attr_table && attr_table->items && attr_table->count > 0u) {
        const std::string_view ns =
            (attr_table->namespace_utf8 && attr_table->namespace_utf8[0] != '\0')
                ? std::string_view(attr_table->namespace_utf8)
                : detail::cstr_view(lib.m_szName);
        for (std::uint32_t i = 0; i < attr_table->count; ++i) {
            const auto item = edk::attrs::read_attr_schema_item_at(*attr_table, i);
            if (!item.name_utf8 || item.name_utf8[0] == '\0') continue;
            w.begin_object();
            w.field_string("name", detail::cstr_view(item.name_utf8));
            w.field_string("alias", detail::cstr_view(item.alias_utf8));
            w.field_string("group", detail::cstr_view(item.group_utf8));
            w.field_string("doc", detail::cstr_view(item.doc_utf8));
            w.field_string("default_value", detail::cstr_view(item.default_value_utf8));
            w.field_string("enum_options", detail::cstr_view(item.enum_options_utf8));
            w.field_string("namespace", ns);
            w.field_uint("target_mask", item.target_mask);
            w.field_uint("value_kind", item.value_kind);
            w.field_uint("origin", item.origin);
            w.field_uint("flags", item.flags);
            if (item.hook_cmd_slot >= 0) {
                w.field_int("hook_cmd_slot", item.hook_cmd_slot);
            }
            if (item.hook_flags != 0u) {
                w.field_uint("hook_flags", item.hook_flags);
            }
            w.end_object();
        }
    }
    w.end_array();

    // ---- Dense 0-based commands[] (NEVER drop hidden/tombstone slots) ----
    w.key("commands");
    w.begin_array();
    for (std::int32_t i = 0; i < cmd_count; ++i) {
        const auto& cmd = lib.m_pBeginCmdInfo[i];
        std::string_view sym{};
        const auto idx = static_cast<std::size_t>(i);
        if (!opts.cmd_syms.empty()) {
            if (idx < opts.cmd_syms.size()) {
                sym = detail::cstr_view(opts.cmd_syms[idx]);
            }
        } else if (notify_cmd_syms) {
            sym = detail::cstr_view(notify_cmd_syms[idx]);
        }

        w.begin_object();
        w.field_int("index", i);
        w.field_string("name", detail::cstr_view(cmd.m_szName));
        w.field_string("english", detail::cstr_view(cmd.m_szEgName));
        w.field_string("explain", detail::cstr_view(cmd.m_szExplain));
        w.field_string("symbol", sym);
        w.field_int("category", cmd.m_shtCategory);
        w.field_uint("state", abi::Raw(cmd.m_wState));
        w.field_uint("return_type", cmd.m_dtRetValType);
        w.field_uint("syntax_key", cmd.m_wReserved);
        w.field_int("user_level", abi::Raw(cmd.m_shtUserLevel));
        w.field_int("bitmap_index", cmd.m_shtBitmapIndex);
        w.field_int("bitmap_count", cmd.m_shtBitmapCount);

        w.key("args");
        w.begin_array();
        const std::int32_t arg_count = (cmd.m_pBeginArgInfo && cmd.m_nArgCount > 0) ? cmd.m_nArgCount : 0;
        for (std::int32_t a = 0; a < arg_count; ++a) {
            const auto& arg = cmd.m_pBeginArgInfo[a];
            w.begin_object();
            w.field_string("name", detail::cstr_view(arg.m_szName));
            w.field_string("explain", detail::cstr_view(arg.m_szExplain));
            w.field_int("bitmap_index", arg.m_shtBitmapIndex);
            w.field_int("bitmap_count", arg.m_shtBitmapCount);
            w.field_uint("type", arg.m_dtType);
            w.field_uint("state", abi::Raw(arg.m_dwState));
            detail::write_typed_default(
                w, arg.m_dtType,
                abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue),
                arg.m_nDefault);
            w.end_object();
        }
        w.end_array();
        w.end_object();
    }
    w.end_array();

    // ---- Dense 0-based types[] (NEVER drop hidden or unnamed elements) ----
    const std::int32_t type_count = (lib.m_pDataType && lib.m_nDataTypeCount > 0) ? lib.m_nDataTypeCount : 0;
    w.key("types");
    w.begin_array();
    for (std::int32_t ti = 0; ti < type_count; ++ti) {
        const auto& dt = lib.m_pDataType[ti];
        const std::int32_t ev_count = (dt.m_pEventBegin && dt.m_nEventCount > 0) ? dt.m_nEventCount : 0;
        const bool ev_v2 = (ev_count == 0) ||
                           abi::HasFlag(dt.m_pEventBegin[0].m_dwState, abi::EventState::Version2);

        w.begin_object();
        w.field_int("index", ti);
        w.field_string("name", detail::cstr_view(dt.m_szName));
        w.field_string("english", detail::cstr_view(dt.m_szEgName));
        w.field_string("explain", detail::cstr_view(dt.m_szExplain));
        w.field_uint("state", abi::Raw(dt.m_dwState));
        w.field_uint("unit_bmp_id", dt.m_dwUnitBmpID);
        w.field_bool("has_interface", dt.m_pfnGetInterface != nullptr);

        w.key("method_cmd_ids");
        w.begin_array();
        if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0) {
            for (std::int32_t m = 0; m < dt.m_nCmdCount; ++m) {
                w.write_int(dt.m_pnCmdsIndex[m]);
            }
        }
        w.end_array();

        w.field_int("event_version", ev_v2 ? 2 : 1);

        // Properties (dense 0-based; preserve ALL 4 NUL-separated entries for PropertyKind::FileName = 1016)
        w.key("properties");
        w.begin_array();
        const std::int32_t prop_count = (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0) ? dt.m_nPropertyCount : 0;
        for (std::int32_t pi = 0; pi < prop_count; ++pi) {
            const auto& pr = dt.m_pPropertyBegin[pi];
            w.begin_object();
            w.field_int("index", pi);
            w.field_string("name", detail::cstr_view(pr.m_szName));
            w.field_string("english", detail::cstr_view(pr.m_szEgName));
            w.field_string("explain", detail::cstr_view(pr.m_szExplain));
            w.field_int("kind", abi::Raw(pr.m_shtType));
            w.field_uint("state", abi::Raw(pr.m_wState));

            w.key("pick_strings");
            w.begin_array();
            if (pr.m_szzPickStr) {
                if (pr.m_shtType == abi::PropertyKind::FileName) {
                    // UD_FILE_NAME (1016) stores exactly 4 consecutive NUL-terminated entries:
                    // [0] title, [1] filter, [2] default_ext, [3] save_mode ("0" or "1").
                    // Leading/middle entries may be empty strings (""), so do NOT stop at *p == '\0'.
                    const char* p = pr.m_szzPickStr;
                    for (int k = 0; k < 4; ++k) {
                        const std::size_t len = std::strlen(p);
                        w.write_string(std::string_view(p, len));
                        p += len + 1u;
                    }
                } else {
                    std::vector<std::string_view> picks;
                    detail::read_double_nul_list(pr.m_szzPickStr, picks);
                    for (const auto pick : picks) {
                        w.write_string(pick);
                    }
                }
            }
            w.end_array();
            w.end_object();
        }
        w.end_array();

        // Elements (dense 0-based; NEVER drop hidden/unnamed entries like object_handle_element)
        w.key("elements");
        w.begin_array();
        const bool has_elem_table = !abi::HasFlag(dt.m_dwState, abi::DataTypeState::NoElementTable);
        const std::int32_t elem_count =
            (has_elem_table && dt.m_pElementBegin && dt.m_nElementCount > 0) ? dt.m_nElementCount : 0;
        for (std::int32_t ei = 0; ei < elem_count; ++ei) {
            const auto& el = dt.m_pElementBegin[ei];
            w.begin_object();
            w.field_int("index", ei);
            w.field_uint("type", el.m_dtType);
            w.field_string("name", detail::cstr_view(el.m_szName));
            w.field_string("english", detail::cstr_view(el.m_szEgName));
            w.field_string("explain", detail::cstr_view(el.m_szExplain));
            w.field_uint("state", abi::Raw(el.m_dwState));
            detail::write_ary_spec(w, el.m_pArySpec);
            detail::write_typed_default(
                w, el.m_dtType,
                abi::HasFlag(el.m_dwState, abi::ElementState::HasDefaultValue),
                el.m_nDefault);
            w.end_object();
        }
        w.end_array();

        // Events (dense 0-based; decode event_info vs event_info2 according to EventState::Version2)
        w.key("events");
        w.begin_array();
        if (ev_count > 0) {
            if (ev_v2) {
                for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = dt.m_pEventBegin[evi];
                    w.begin_object();
                    w.field_int("index", evi);
                    w.field_string("name", detail::cstr_view(ev.m_szName));
                    w.field_string("explain", detail::cstr_view(ev.m_szExplain));
                    w.field_uint("state", abi::Raw(ev.m_dwState));
                    w.field_uint("return_type", ev.m_dtRetDataType);
                    w.key("args");
                    w.begin_array();
                    const std::int32_t eac =
                        (ev.m_pEventArgInfo && ev.m_nArgCount > 0) ? ev.m_nArgCount : 0;
                    for (std::int32_t ea = 0; ea < eac; ++ea) {
                        const auto& arg = ev.m_pEventArgInfo[ea];
                        w.begin_object();
                        w.field_string("name", detail::cstr_view(arg.m_szName));
                        w.field_string("explain", detail::cstr_view(arg.m_szExplain));
                        w.field_uint("state", abi::Raw(arg.m_dwState));
                        w.field_uint("type", arg.m_dtDataType);
                        w.end_object();
                    }
                    w.end_array();
                    w.end_object();
                }
            } else {
                const auto* evs1 = reinterpret_cast<const abi::event_info*>(dt.m_pEventBegin);
                for (std::int32_t evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = evs1[evi];
                    abi::data_type_t ret_dt = abi::sdt_null;
                    if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnInt)) {
                        ret_dt = abi::sdt_int;
                    } else if (abi::HasFlag(ev.m_dwState, abi::EventState::ReturnBool)) {
                        ret_dt = abi::sdt_bool;
                    }
                    w.begin_object();
                    w.field_int("index", evi);
                    w.field_string("name", detail::cstr_view(ev.m_szName));
                    w.field_string("explain", detail::cstr_view(ev.m_szExplain));
                    w.field_uint("state", abi::Raw(ev.m_dwState));
                    w.field_uint("return_type", ret_dt);
                    w.key("args");
                    w.begin_array();
                    const std::int32_t eac =
                        (ev.m_pEventArgInfo && ev.m_nArgCount > 0) ? ev.m_nArgCount : 0;
                    for (std::int32_t ea = 0; ea < eac; ++ea) {
                        const auto& arg = ev.m_pEventArgInfo[ea];
                        const abi::data_type_t arg_dt =
                            abi::HasFlag(arg.m_dwState, abi::EventArgState::Bool)
                                ? abi::sdt_bool
                                : abi::sdt_int;
                        w.begin_object();
                        w.field_string("name", detail::cstr_view(arg.m_szName));
                        w.field_string("explain", detail::cstr_view(arg.m_szExplain));
                        w.field_uint("state", abi::Raw(arg.m_dwState));
                        w.field_uint("type", arg_dt);
                        w.end_object();
                    }
                    w.end_array();
                    w.end_object();
                }
            }
        }
        w.end_array();

        w.end_object();
    }
    w.end_array();

    // ---- Dense 0-based constants[] ----
    const std::int32_t const_count = (lib.m_pLibConst && lib.m_nLibConstCount > 0) ? lib.m_nLibConstCount : 0;
    w.key("constants");
    w.begin_array();
    for (std::int32_t ci = 0; ci < const_count; ++ci) {
        const auto& c = lib.m_pLibConst[ci];
        w.begin_object();
        w.field_int("index", ci);
        w.field_string("name", detail::cstr_view(c.m_szName));
        w.field_string("english", detail::cstr_view(c.m_szEgName));
        w.field_string("explain", detail::cstr_view(c.m_szExplain));
        w.field_int("layout", c.m_shtLayout);
        w.field_int("kind", abi::Raw(c.m_shtType));
        switch (c.m_shtType) {
            case abi::ConstType::Num:
                w.field_double_or_null("value", c.m_dbValue);
                w.field_string("num_bits_hex", detail::format_double_bits_hex(c.m_dbValue));
                break;
            case abi::ConstType::Bool:
                w.field_bool("value", c.m_dbValue != 0.0);
                break;
            case abi::ConstType::Text:
                w.field_string("value", detail::cstr_view(c.m_szText));
                break;
            case abi::ConstType::Null:
            default:
                w.field_null("value");
                break;
        }
        w.end_object();
    }
    w.end_array();

    // ---- Optional ideContributes (validated and inlined verbatim) ----
    if (!ide_contrib.empty()) {
        w.key("ideContributes");
        w.write_raw_json(ide_contrib);
    }

    w.end_object();
    if (opts.pretty) {
        std::string res = w.take();
        res.push_back('\n');
        return res;
    }
    return w.take();
}

} // namespace edk::meta
