#include <easy_libmeta/meta_json_io.hpp>

#include <yyjson.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>

namespace easy_libmeta {
namespace {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_BOM;

bool fail(std::string* err, std::string msg) {
    if (err) *err = std::move(msg);
    return false;
}

[[nodiscard]] bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] std::string format_double_bits_hex(double v) {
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

[[nodiscard]] bool parse_hex_u64(std::string_view text, std::uint64_t& bits_out) noexcept {
    if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    if (text.empty() || text.size() > 16) return false;
    std::uint64_t val = 0;
    for (char c : text) {
        std::uint64_t digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<std::uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint64_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint64_t>(c - 'A' + 10);
        else return false;
        val = (val << 4u) | digit;
    }
    bits_out = val;
    return true;
}

[[nodiscard]] std::string format_u64_hex_fixed(std::uint64_t bits) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(18, '0');
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        out[static_cast<std::size_t>(2 + i)] = kHex[(bits >> shift) & 0x0Full];
    }
    return out;
}

[[nodiscard]] std::string_view get_sv(yyjson_val* v) noexcept {
    if (!v || !yyjson_is_str(v)) return {};
    return std::string_view(yyjson_get_str(v), yyjson_get_len(v));
}

bool read_opt_string(yyjson_val* obj, const char* key, std::string& out, std::string* err,
                     std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_str(v)) {
        return fail(err, std::string(ctx) + "." + key + " must be a string");
    }
    out.assign(yyjson_get_str(v), yyjson_get_len(v));
    return true;
}

bool read_opt_bool(yyjson_val* obj, const char* key, bool& out, std::string* err,
                   std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_bool(v)) {
        return fail(err, std::string(ctx) + "." + key + " must be a boolean");
    }
    out = yyjson_get_bool(v);
    return true;
}

bool read_i64_val(yyjson_val* v, std::int64_t& out) noexcept {
    if (!v || !yyjson_is_int(v)) return false;
    if (yyjson_is_sint(v)) {
        out = yyjson_get_sint(v);
        return true;
    }
    const std::uint64_t u = yyjson_get_uint(v);
    if (u > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
        return false;
    }
    out = static_cast<std::int64_t>(u);
    return true;
}

bool read_u64_val(yyjson_val* v, std::uint64_t& out) noexcept {
    if (!v || !yyjson_is_uint(v)) return false;
    out = yyjson_get_uint(v);
    return true;
}

template <typename IntT>
bool read_opt_signed(yyjson_val* obj, const char* key, IntT& out, std::string* err,
                     std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    std::int64_t raw = 0;
    if (!read_i64_val(v, raw)) {
        return fail(err, std::string(ctx) + "." + key + " must be an integer within range");
    }
    if constexpr (sizeof(IntT) < sizeof(std::int64_t)) {
        if (raw < static_cast<std::int64_t>((std::numeric_limits<IntT>::min)()) ||
            raw > static_cast<std::int64_t>((std::numeric_limits<IntT>::max)())) {
            return fail(err, std::string(ctx) + "." + key + " must be an integer within range");
        }
    }
    out = static_cast<IntT>(raw);
    return true;
}

template <typename UIntT>
bool read_opt_unsigned(yyjson_val* obj, const char* key, UIntT& out, std::string* err,
                       std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    std::uint64_t raw = 0;
    if (!read_u64_val(v, raw)) {
        return fail(err, std::string(ctx) + "." + key + " must be an unsigned integer within range");
    }
    if constexpr (sizeof(UIntT) < sizeof(std::uint64_t)) {
        if (raw > static_cast<std::uint64_t>((std::numeric_limits<UIntT>::max)())) {
            return fail(err, std::string(ctx) + "." + key + " must be an unsigned integer within range");
        }
    }
    out = static_cast<UIntT>(raw);
    return true;
}

bool read_string_array(yyjson_val* arr, std::vector<std::string>& out, std::string* err,
                       std::string_view ctx) {
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) {
        return fail(err, std::string(ctx) + " must be an array");
    }
    out.clear();
    out.reserve(yyjson_arr_size(arr));
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* elem = nullptr;
    yyjson_arr_foreach(arr, idx, max, elem) {
        if (!yyjson_is_str(elem)) {
            return fail(err, std::string(ctx) + "[" + std::to_string(idx) + "] must be a string");
        }
        out.emplace_back(yyjson_get_str(elem), yyjson_get_len(elem));
    }
    return true;
}

bool read_typed_default(yyjson_val* v, std::optional<TypedDefault>& out, std::string* err,
                        std::string_view ctx) {
    out.reset();
    if (!v || yyjson_is_null(v)) return true;

    if (yyjson_is_obj(v)) {
        yyjson_val* kind_v = yyjson_obj_get(v, "kind");
        yyjson_val* val_v = yyjson_obj_get(v, "value");
        if (!kind_v || !yyjson_is_str(kind_v)) {
            return fail(err, std::string(ctx) + ".kind must be a string");
        }
        const std::string_view kind = get_sv(kind_v);
        if (kind == "int") {
            std::int64_t iv = 0;
            if (!read_i64_val(val_v, iv)) {
                return fail(err, std::string(ctx) + ".value must be an integer for kind=\"int\"");
            }
            out = TypedDefault::make_int(iv);
            return true;
        }
        if (kind == "bool") {
            if (!val_v || !yyjson_is_bool(val_v)) {
                return fail(err, std::string(ctx) + ".value must be a boolean for kind=\"bool\"");
            }
            out = TypedDefault::make_bool(yyjson_get_bool(val_v));
            return true;
        }
        if (kind == "text") {
            if (!val_v || !yyjson_is_str(val_v)) {
                return fail(err, std::string(ctx) + ".value must be a string for kind=\"text\"");
            }
            out = TypedDefault::make_text(std::string(get_sv(val_v)));
            return true;
        }
        return fail(err, std::string(ctx) + ".kind has unknown value \"" + std::string(kind) + "\"");
    }

    // Spec §3.2 compatibility: allow bare scalar default values in hand-authored manifests.
    if (yyjson_is_bool(v)) {
        out = TypedDefault::make_bool(yyjson_get_bool(v));
        return true;
    }
    if (yyjson_is_int(v)) {
        std::int64_t iv = 0;
        if (!read_i64_val(v, iv)) {
            return fail(err, std::string(ctx) + " integer out of range");
        }
        out = TypedDefault::make_int(iv);
        return true;
    }
    if (yyjson_is_str(v)) {
        out = TypedDefault::make_text(std::string(get_sv(v)));
        return true;
    }
    return fail(err, std::string(ctx) + " must be null or {kind, value}");
}

bool parse_platform_table(yyjson_val* v, std::optional<edk::platform::TableSnapshot>& out,
                          std::string* err) {
    out.reset();
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_obj(v)) {
        return fail(err, "platform_table must be null or an object");
    }

    std::uint32_t abi_ver = edk::platform::kPlatformTableAbiVersion;
    if (!read_opt_unsigned(v, "abi_version", abi_ver, err, "platform_table")) return false;
    if (abi_ver != edk::platform::kPlatformTableAbiVersion) {
        return fail(err, "platform_table.abi_version unsupported: " + std::to_string(abi_ver));
    }

    edk::platform::TableSnapshot snap{};
    if (!read_opt_unsigned(v, "lib_os", snap.lib_os, err, "platform_table")) return false;
    if (!read_opt_unsigned(v, "default_cmd_os", snap.default_cmd_os, err, "platform_table")) return false;
    if (!read_opt_unsigned(v, "default_type_os", snap.default_type_os, err, "platform_table")) return false;
    if (!read_opt_unsigned(v, "table_flags", snap.table_flags, err, "platform_table")) return false;

    yyjson_val* ovs = yyjson_obj_get(v, "overrides");
    if (ovs && !yyjson_is_null(ovs)) {
        if (!yyjson_is_arr(ovs)) {
            return fail(err, "platform_table.overrides must be an array");
        }
        if (yyjson_arr_size(ovs) > edk::platform::kMaxPlatformOverrides) {
            return fail(err, "platform_table.overrides exceeds kMaxPlatformOverrides");
        }
        snap.overrides.reserve(yyjson_arr_size(ovs));
        std::size_t idx = 0;
        std::size_t max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(ovs, idx, max, item) {
            const std::string ctx = "platform_table.overrides[" + std::to_string(idx) + "]";
            if (!yyjson_is_obj(item)) return fail(err, ctx + " must be an object");

            edk::platform::platform_override ov{};
            ov.reserved = 0u;

            yyjson_val* kv = yyjson_obj_get(item, "kind");
            if (!kv) return fail(err, ctx + ".kind is required");
            if (yyjson_is_uint(kv)) {
                const std::uint64_t raw = yyjson_get_uint(kv);
                if (raw > 1u) return fail(err, ctx + ".kind out of range");
                ov.kind = static_cast<std::uint32_t>(raw);
            } else if (yyjson_is_str(kv)) {
                const std::string_view ks = get_sv(kv);
                if (ascii_iequals(ks, "command")) {
                    ov.kind = static_cast<std::uint32_t>(edk::platform::EntryKind::Command);
                } else if (ascii_iequals(ks, "type") || ascii_iequals(ks, "datatype")) {
                    ov.kind = static_cast<std::uint32_t>(edk::platform::EntryKind::DataType);
                } else {
                    return fail(err, ctx + ".kind unknown string \"" + std::string(ks) + "\"");
                }
            } else {
                return fail(err, ctx + ".kind must be integer or string");
            }

            yyjson_val* iv = yyjson_obj_get(item, "index");
            if (!iv || !yyjson_is_uint(iv) ||
                yyjson_get_uint(iv) > (std::numeric_limits<std::uint32_t>::max)()) {
                return fail(err, ctx + ".index must be an unsigned 32-bit integer");
            }
            ov.index = static_cast<std::uint32_t>(yyjson_get_uint(iv));

            yyjson_val* mv = yyjson_obj_get(item, "mode");
            if (!mv) return fail(err, ctx + ".mode is required");
            if (yyjson_is_uint(mv)) {
                const std::uint64_t raw = yyjson_get_uint(mv);
                if (raw > 2u) return fail(err, ctx + ".mode out of range");
                ov.mode = static_cast<std::uint32_t>(raw);
            } else if (yyjson_is_str(mv)) {
                const std::string_view ms = get_sv(mv);
                if (ascii_iequals(ms, "replace")) {
                    ov.mode = static_cast<std::uint32_t>(edk::platform::OverrideMode::Replace);
                } else if (ascii_iequals(ms, "exclude")) {
                    ov.mode = static_cast<std::uint32_t>(edk::platform::OverrideMode::Exclude);
                } else if (ascii_iequals(ms, "include")) {
                    ov.mode = static_cast<std::uint32_t>(edk::platform::OverrideMode::Include);
                } else {
                    return fail(err, ctx + ".mode unknown string \"" + std::string(ms) + "\"");
                }
            } else {
                return fail(err, ctx + ".mode must be integer or string");
            }

            if (!read_opt_unsigned(item, "os_mask", ov.os_mask, err, ctx)) return false;
            snap.overrides.push_back(ov);
        }
    }

    out = std::move(snap);
    return true;
}

bool parse_attr_schema_item(yyjson_val* obj, std::string_view default_ns, AttrSchemaMeta& out,
                            std::string* err, std::string_view ctx) {
    if (!yyjson_is_obj(obj)) return fail(err, std::string(ctx) + " must be an object");
    out = AttrSchemaMeta{};
    out.namespace_name = std::string(default_ns);
    if (!read_opt_string(obj, "name", out.name, err, ctx)) return false;
    if (!read_opt_string(obj, "alias", out.alias, err, ctx)) return false;
    if (!read_opt_string(obj, "group", out.group, err, ctx)) return false;
    if (!read_opt_string(obj, "doc", out.doc, err, ctx)) return false;
    if (!read_opt_string(obj, "default_value", out.default_value, err, ctx)) return false;
    if (!read_opt_string(obj, "enum_options", out.enum_options, err, ctx)) return false;
    if (!read_opt_string(obj, "namespace", out.namespace_name, err, ctx)) return false;
    if (!read_opt_unsigned(obj, "target_mask", out.target_mask, err, ctx)) return false;
    if (!read_opt_unsigned(obj, "value_kind", out.value_kind, err, ctx)) return false;
    if (!read_opt_unsigned(obj, "origin", out.origin, err, ctx)) return false;
    if (!read_opt_unsigned(obj, "flags", out.flags, err, ctx)) return false;
    if (yyjson_val* slot_v = yyjson_obj_get(obj, "hook_cmd_slot"); slot_v && !yyjson_is_null(slot_v)) {
        std::int64_t slot_val = 0;
        if (!read_i64_val(slot_v, slot_val) ||
            slot_val < static_cast<std::int64_t>((std::numeric_limits<std::int32_t>::min)()) ||
            slot_val > static_cast<std::int64_t>((std::numeric_limits<std::int32_t>::max)())) {
            return fail(err, std::string(ctx) + ".hook_cmd_slot must be an int32");
        }
        out.hook_cmd_slot = static_cast<std::int32_t>(slot_val);
    }
    if (!read_opt_unsigned(obj, "hook_flags", out.hook_flags, err, ctx)) return false;
    return true;
}

bool parse_attr_schemas(yyjson_val* arr, std::vector<AttrSchemaMeta>& out, std::string* err) {
    out.clear();
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, "attr_schemas must be an array");

    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* entry = nullptr;
    yyjson_arr_foreach(arr, idx, max, entry) {
        const std::string ctx = "attr_schemas[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(entry)) return fail(err, ctx + " must be an object");

        // Support BOTH flat items emitted by `edk::meta::export_library_meta_json`
        // AND grouped `{ "namespace": "...", "items": [...] }` from spec §6.
        yyjson_val* grouped_items = yyjson_obj_get(entry, "items");
        if (grouped_items && yyjson_is_arr(grouped_items)) {
            std::string ns;
            if (!read_opt_string(entry, "namespace", ns, err, ctx)) return false;
            std::size_t sub_i = 0;
            std::size_t sub_max = 0;
            yyjson_val* sub = nullptr;
            yyjson_arr_foreach(grouped_items, sub_i, sub_max, sub) {
                AttrSchemaMeta item;
                if (!parse_attr_schema_item(sub, ns, item, err,
                                            ctx + ".items[" + std::to_string(sub_i) + "]")) {
                    return false;
                }
                out.push_back(std::move(item));
            }
        } else {
            AttrSchemaMeta item;
            if (!parse_attr_schema_item(entry, {}, item, err, ctx)) return false;
            out.push_back(std::move(item));
        }
    }
    return true;
}

bool check_dense_index(yyjson_val* obj, std::size_t expected, std::int32_t& out_index,
                       std::string* err, std::string_view ctx) {
    if (expected > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)())) {
        return fail(err, std::string(ctx) + " array exceeds int32 bounds");
    }
    const std::int32_t exp = static_cast<std::int32_t>(expected);
    yyjson_val* iv = yyjson_obj_get(obj, "index");
    if (!iv || yyjson_is_null(iv)) {
        out_index = exp;
        return true;
    }
    std::int64_t actual = 0;
    if (!read_i64_val(iv, actual) || actual != static_cast<std::int64_t>(exp)) {
        return fail(err, std::string(ctx) + ".index (" + std::to_string(actual) +
                             ") violates dense 0-based invariant (expected " + std::to_string(exp) + ")");
    }
    out_index = exp;
    return true;
}

bool parse_commands(yyjson_val* arr, std::vector<CommandMeta>& out, std::string* err) {
    out.clear();
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, "commands must be an array");

    out.reserve(yyjson_arr_size(arr));
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string ctx = "commands[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, ctx + " must be an object");

        CommandMeta cmd{};
        if (!check_dense_index(obj, idx, cmd.index, err, ctx)) return false;
        if (!read_opt_string(obj, "name", cmd.name, err, ctx)) return false;
        if (!read_opt_string(obj, "english", cmd.english, err, ctx)) return false;
        if (!read_opt_string(obj, "explain", cmd.explain, err, ctx)) return false;
        if (!read_opt_string(obj, "symbol", cmd.symbol, err, ctx)) return false;
        if (!read_opt_signed(obj, "category", cmd.category, err, ctx)) return false;
        if (!read_opt_unsigned(obj, "state", cmd.state, err, ctx)) return false;
        if (!read_opt_unsigned(obj, "return_type", cmd.return_type, err, ctx)) return false;
        if (!read_opt_unsigned(obj, "syntax_key", cmd.syntax_key, err, ctx)) return false;
        if (!read_opt_signed(obj, "user_level", cmd.user_level, err, ctx)) return false;
        if (!read_opt_signed(obj, "bitmap_index", cmd.bitmap_index, err, ctx)) return false;
        if (!read_opt_signed(obj, "bitmap_count", cmd.bitmap_count, err, ctx)) return false;

        yyjson_val* args_arr = yyjson_obj_get(obj, "args");
        if (args_arr && !yyjson_is_null(args_arr)) {
            if (!yyjson_is_arr(args_arr)) return fail(err, ctx + ".args must be an array");
            cmd.args.reserve(yyjson_arr_size(args_arr));
            std::size_t ai = 0;
            std::size_t amax = 0;
            yyjson_val* aobj = nullptr;
            yyjson_arr_foreach(args_arr, ai, amax, aobj) {
                const std::string actx = ctx + ".args[" + std::to_string(ai) + "]";
                if (!yyjson_is_obj(aobj)) return fail(err, actx + " must be an object");
                CommandArgMeta arg{};
                if (!read_opt_string(aobj, "name", arg.name, err, actx)) return false;
                if (!read_opt_string(aobj, "explain", arg.explain, err, actx)) return false;
                if (!read_opt_signed(aobj, "bitmap_index", arg.bitmap_index, err, actx)) return false;
                if (!read_opt_signed(aobj, "bitmap_count", arg.bitmap_count, err, actx)) return false;
                if (!read_opt_unsigned(aobj, "type", arg.type, err, actx)) return false;
                if (!read_opt_unsigned(aobj, "state", arg.state, err, actx)) return false;
                if (!read_typed_default(yyjson_obj_get(aobj, "default"), arg.default_value, err,
                                        actx + ".default")) {
                    return false;
                }
                cmd.args.push_back(std::move(arg));
            }
        }
        out.push_back(std::move(cmd));
    }
    return true;
}

bool parse_types(yyjson_val* arr, std::vector<TypeMeta>& out, std::string* err) {
    out.clear();
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, "types must be an array");

    out.reserve(yyjson_arr_size(arr));
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string ctx = "types[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, ctx + " must be an object");

        TypeMeta dt{};
        if (!check_dense_index(obj, idx, dt.index, err, ctx)) return false;
        if (!read_opt_string(obj, "name", dt.name, err, ctx)) return false;
        if (!read_opt_string(obj, "english", dt.english, err, ctx)) return false;
        if (!read_opt_string(obj, "explain", dt.explain, err, ctx)) return false;
        if (!read_opt_unsigned(obj, "state", dt.state, err, ctx)) return false;
        if (!read_opt_unsigned(obj, "unit_bmp_id", dt.unit_bmp_id, err, ctx)) return false;
        if (!read_opt_bool(obj, "has_interface", dt.has_interface, err, ctx)) return false;
        if (!read_opt_signed(obj, "event_version", dt.event_version, err, ctx)) return false;
        if (dt.event_version != 1 && dt.event_version != 2) {
            return fail(err, ctx + ".event_version must be 1 or 2");
        }

        // method_cmd_ids[]
        if (yyjson_val* m_arr = yyjson_obj_get(obj, "method_cmd_ids"); m_arr && !yyjson_is_null(m_arr)) {
            if (!yyjson_is_arr(m_arr)) return fail(err, ctx + ".method_cmd_ids must be an array");
            dt.method_cmd_ids.reserve(yyjson_arr_size(m_arr));
            std::size_t mi = 0;
            std::size_t mmax = 0;
            yyjson_val* mv = nullptr;
            yyjson_arr_foreach(m_arr, mi, mmax, mv) {
                std::int64_t id = 0;
                if (!read_i64_val(mv, id) ||
                    id < (std::numeric_limits<std::int32_t>::min)() ||
                    id > (std::numeric_limits<std::int32_t>::max)()) {
                    return fail(err, ctx + ".method_cmd_ids[" + std::to_string(mi) + "] must be int32");
                }
                dt.method_cmd_ids.push_back(static_cast<std::int32_t>(id));
            }
        }

        // properties[] (dense 0-based; preserves all 4 entries for FileName = 1016)
        if (yyjson_val* p_arr = yyjson_obj_get(obj, "properties"); p_arr && !yyjson_is_null(p_arr)) {
            if (!yyjson_is_arr(p_arr)) return fail(err, ctx + ".properties must be an array");
            dt.properties.reserve(yyjson_arr_size(p_arr));
            std::size_t pi = 0;
            std::size_t pmax = 0;
            yyjson_val* pobj = nullptr;
            yyjson_arr_foreach(p_arr, pi, pmax, pobj) {
                const std::string pctx = ctx + ".properties[" + std::to_string(pi) + "]";
                if (!yyjson_is_obj(pobj)) return fail(err, pctx + " must be an object");
                UnitPropertyMeta prop{};
                if (!check_dense_index(pobj, pi, prop.index, err, pctx)) return false;
                if (!read_opt_string(pobj, "name", prop.name, err, pctx)) return false;
                if (!read_opt_string(pobj, "english", prop.english, err, pctx)) return false;
                if (!read_opt_string(pobj, "explain", prop.explain, err, pctx)) return false;
                if (!read_opt_signed(pobj, "kind", prop.kind, err, pctx)) return false;
                if (!read_opt_unsigned(pobj, "state", prop.state, err, pctx)) return false;
                if (!read_string_array(yyjson_obj_get(pobj, "pick_strings"), prop.pick_strings, err,
                                       pctx + ".pick_strings")) {
                    return false;
                }
                dt.properties.push_back(std::move(prop));
            }
        }

        // elements[] (dense 0-based; preserves unnamed object_handle_element & array_dims)
        if (yyjson_val* e_arr = yyjson_obj_get(obj, "elements"); e_arr && !yyjson_is_null(e_arr)) {
            if (!yyjson_is_arr(e_arr)) return fail(err, ctx + ".elements must be an array");
            dt.elements.reserve(yyjson_arr_size(e_arr));
            std::size_t ei = 0;
            std::size_t emax = 0;
            yyjson_val* eobj = nullptr;
            yyjson_arr_foreach(e_arr, ei, emax, eobj) {
                const std::string ectx = ctx + ".elements[" + std::to_string(ei) + "]";
                if (!yyjson_is_obj(eobj)) return fail(err, ectx + " must be an object");
                TypeElementMeta el{};
                if (!check_dense_index(eobj, ei, el.index, err, ectx)) return false;
                if (!read_opt_unsigned(eobj, "type", el.type, err, ectx)) return false;
                if (!read_opt_string(eobj, "name", el.name, err, ectx)) return false;
                if (!read_opt_string(eobj, "english", el.english, err, ectx)) return false;
                if (!read_opt_string(eobj, "explain", el.explain, err, ectx)) return false;
                if (!read_opt_unsigned(eobj, "state", el.state, err, ectx)) return false;

                if (yyjson_val* dims = yyjson_obj_get(eobj, "array_dims"); dims && !yyjson_is_null(dims)) {
                    if (!yyjson_is_arr(dims)) return fail(err, ectx + ".array_dims must be an array");
                    el.array_dims.reserve(yyjson_arr_size(dims));
                    std::size_t di = 0;
                    std::size_t dmax = 0;
                    yyjson_val* dv = nullptr;
                    yyjson_arr_foreach(dims, di, dmax, dv) {
                        std::int64_t bound = 0;
                        if (!read_i64_val(dv, bound) ||
                            bound < (std::numeric_limits<std::int32_t>::min)() ||
                            bound > (std::numeric_limits<std::int32_t>::max)()) {
                            return fail(err, ectx + ".array_dims[" + std::to_string(di) + "] must be int32");
                        }
                        el.array_dims.push_back(static_cast<std::int32_t>(bound));
                    }
                }
                if (!read_typed_default(yyjson_obj_get(eobj, "default"), el.default_value, err,
                                        ectx + ".default")) {
                    return false;
                }
                dt.elements.push_back(std::move(el));
            }
        }

        // events[] (dense 0-based)
        if (yyjson_val* ev_arr = yyjson_obj_get(obj, "events"); ev_arr && !yyjson_is_null(ev_arr)) {
            if (!yyjson_is_arr(ev_arr)) return fail(err, ctx + ".events must be an array");
            dt.events.reserve(yyjson_arr_size(ev_arr));
            std::size_t evi = 0;
            std::size_t evmax = 0;
            yyjson_val* evobj = nullptr;
            yyjson_arr_foreach(ev_arr, evi, evmax, evobj) {
                const std::string evctx = ctx + ".events[" + std::to_string(evi) + "]";
                if (!yyjson_is_obj(evobj)) return fail(err, evctx + " must be an object");
                EventMeta ev{};
                if (!check_dense_index(evobj, evi, ev.index, err, evctx)) return false;
                if (!read_opt_string(evobj, "name", ev.name, err, evctx)) return false;
                if (!read_opt_string(evobj, "explain", ev.explain, err, evctx)) return false;
                if (!read_opt_unsigned(evobj, "state", ev.state, err, evctx)) return false;
                if (!read_opt_unsigned(evobj, "return_type", ev.return_type, err, evctx)) return false;

                if (yyjson_val* earr = yyjson_obj_get(evobj, "args"); earr && !yyjson_is_null(earr)) {
                    if (!yyjson_is_arr(earr)) return fail(err, evctx + ".args must be an array");
                    ev.args.reserve(yyjson_arr_size(earr));
                    std::size_t ai = 0;
                    std::size_t amax = 0;
                    yyjson_val* aobj = nullptr;
                    yyjson_arr_foreach(earr, ai, amax, aobj) {
                        const std::string actx = evctx + ".args[" + std::to_string(ai) + "]";
                        if (!yyjson_is_obj(aobj)) return fail(err, actx + " must be an object");
                        EventArgMeta ea{};
                        if (!read_opt_string(aobj, "name", ea.name, err, actx)) return false;
                        if (!read_opt_string(aobj, "explain", ea.explain, err, actx)) return false;
                        if (!read_opt_unsigned(aobj, "state", ea.state, err, actx)) return false;
                        if (!read_opt_unsigned(aobj, "type", ea.type, err, actx)) return false;
                        ev.args.push_back(std::move(ea));
                    }
                }
                dt.events.push_back(std::move(ev));
            }
        }

        out.push_back(std::move(dt));
    }
    return true;
}

bool parse_constants(yyjson_val* arr, std::vector<ConstantMeta>& out, std::string* err) {
    out.clear();
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, "constants must be an array");

    out.reserve(yyjson_arr_size(arr));
    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string ctx = "constants[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, ctx + " must be an object");

        ConstantMeta c{};
        if (!check_dense_index(obj, idx, c.index, err, ctx)) return false;
        if (!read_opt_string(obj, "name", c.name, err, ctx)) return false;
        if (!read_opt_string(obj, "english", c.english, err, ctx)) return false;
        if (!read_opt_string(obj, "explain", c.explain, err, ctx)) return false;
        if (!read_opt_signed(obj, "layout", c.layout, err, ctx)) return false;

        std::int16_t raw_kind = edk::abi::Raw(edk::abi::ConstType::Null);
        if (!read_opt_signed(obj, "kind", raw_kind, err, ctx)) return false;
        c.kind = static_cast<edk::abi::ConstType>(raw_kind);

        yyjson_val* val = yyjson_obj_get(obj, "value");
        switch (c.kind) {
            case edk::abi::ConstType::Num: {
                std::string hex_raw;
                if (!read_opt_string(obj, "num_bits_hex", hex_raw, err, ctx)) return false;
                if (!hex_raw.empty()) {
                    std::uint64_t bits = 0;
                    if (!parse_hex_u64(hex_raw, bits)) {
                        return fail(err, ctx + ".num_bits_hex is not valid 64-bit hex: " + hex_raw);
                    }
                    std::memcpy(&c.num_value, &bits, sizeof(bits));
                    c.num_bits_hex = format_u64_hex_fixed(bits);
                } else if (val && yyjson_is_num(val)) {
                    c.num_value = yyjson_get_num(val);
                    c.num_bits_hex = format_double_bits_hex(c.num_value);
                } else if (!val || yyjson_is_null(val)) {
                    c.num_value = 0.0;
                    c.num_bits_hex = format_double_bits_hex(c.num_value);
                } else {
                    return fail(err, ctx + ".value must be a number or null for ConstType::Num");
                }
                break;
            }
            case edk::abi::ConstType::Bool: {
                if (val && !yyjson_is_null(val)) {
                    if (yyjson_is_bool(val)) {
                        c.bool_value = yyjson_get_bool(val);
                    } else if (yyjson_is_num(val)) {
                        c.bool_value = yyjson_get_num(val) != 0.0;
                    } else {
                        return fail(err, ctx + ".value must be boolean for ConstType::Bool");
                    }
                }
                break;
            }
            case edk::abi::ConstType::Text: {
                if (val && !yyjson_is_null(val)) {
                    if (!yyjson_is_str(val)) {
                        return fail(err, ctx + ".value must be a string for ConstType::Text");
                    }
                    c.text_value.assign(yyjson_get_str(val), yyjson_get_len(val));
                }
                break;
            }
            case edk::abi::ConstType::Null:
            default:
                break;
        }
        out.push_back(std::move(c));
    }
    return true;
}

bool parse_arch_overrides(yyjson_val* v, std::map<std::string, ArchOverride>& out,
                          std::string* err) {
    out.clear();
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_obj(v)) return fail(err, "arch_overrides must be an object");

    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* key = nullptr;
    yyjson_val* val = nullptr;
    yyjson_obj_foreach(v, idx, max, key, val) {
        const std::string arch_name(get_sv(key));
        const std::string ctx = "arch_overrides." + arch_name;
        if (!yyjson_is_obj(val)) return fail(err, ctx + " must be an object");

        ArchOverride ov{};
        if (!read_opt_string(val, "inherits", ov.inherits, err, ctx)) return false;

        if (yyjson_val* t_arr = yyjson_obj_get(val, "types"); t_arr && !yyjson_is_null(t_arr)) {
            if (!yyjson_is_arr(t_arr)) return fail(err, ctx + ".types must be an array");
            ov.types.reserve(yyjson_arr_size(t_arr));
            std::size_t ti = 0;
            std::size_t tmax = 0;
            yyjson_val* tobj = nullptr;
            yyjson_arr_foreach(t_arr, ti, tmax, tobj) {
                const std::string tctx = ctx + ".types[" + std::to_string(ti) + "]";
                if (!yyjson_is_obj(tobj)) return fail(err, tctx + " must be an object");
                ArchTypeOverride tov{};
                if (!yyjson_obj_get(tobj, "index")) return fail(err, tctx + ".index is required");
                if (!read_opt_signed(tobj, "index", tov.index, err, tctx)) return false;

                if (yyjson_val* e_arr = yyjson_obj_get(tobj, "elements"); e_arr && !yyjson_is_null(e_arr)) {
                    if (!yyjson_is_arr(e_arr)) return fail(err, tctx + ".elements must be an array");
                    tov.elements.reserve(yyjson_arr_size(e_arr));
                    std::size_t ei = 0;
                    std::size_t emax = 0;
                    yyjson_val* eobj = nullptr;
                    yyjson_arr_foreach(e_arr, ei, emax, eobj) {
                        const std::string ectx = tctx + ".elements[" + std::to_string(ei) + "]";
                        if (!yyjson_is_obj(eobj)) return fail(err, ectx + " must be an object");
                        ArchElementOverride eov{};
                        if (!yyjson_obj_get(eobj, "index")) return fail(err, ectx + ".index is required");
                        if (!yyjson_obj_get(eobj, "type")) return fail(err, ectx + ".type is required");
                        if (!read_opt_signed(eobj, "index", eov.index, err, ectx)) return false;
                        if (!read_opt_unsigned(eobj, "type", eov.type, err, ectx)) return false;
                        tov.elements.push_back(eov);
                    }
                }
                ov.types.push_back(std::move(tov));
            }
        }

        if (yyjson_val* c_arr = yyjson_obj_get(val, "commands"); c_arr && !yyjson_is_null(c_arr)) {
            if (!yyjson_is_arr(c_arr)) return fail(err, ctx + ".commands must be an array");
            ov.commands.reserve(yyjson_arr_size(c_arr));
            std::size_t ci = 0;
            std::size_t cmax = 0;
            yyjson_val* cobj = nullptr;
            yyjson_arr_foreach(c_arr, ci, cmax, cobj) {
                const std::string cctx = ctx + ".commands[" + std::to_string(ci) + "]";
                if (!yyjson_is_obj(cobj)) return fail(err, cctx + " must be an object");
                ArchCommandOverride cov{};
                if (!yyjson_obj_get(cobj, "index")) return fail(err, cctx + ".index is required");
                if (!read_opt_signed(cobj, "index", cov.index, err, cctx)) return false;

                if (yyjson_val* rtv = yyjson_obj_get(cobj, "return_type"); rtv && !yyjson_is_null(rtv)) {
                    edk::abi::data_type_t rt = 0u;
                    if (!read_opt_unsigned(cobj, "return_type", rt, err, cctx)) return false;
                    cov.return_type = rt;
                }

                if (yyjson_val* a_arr = yyjson_obj_get(cobj, "args"); a_arr && !yyjson_is_null(a_arr)) {
                    if (!yyjson_is_arr(a_arr)) return fail(err, cctx + ".args must be an array");
                    cov.args.reserve(yyjson_arr_size(a_arr));
                    std::size_t ai = 0;
                    std::size_t amax = 0;
                    yyjson_val* aobj = nullptr;
                    yyjson_arr_foreach(a_arr, ai, amax, aobj) {
                        const std::string actx = cctx + ".args[" + std::to_string(ai) + "]";
                        if (!yyjson_is_obj(aobj)) return fail(err, actx + " must be an object");
                        ArchArgOverride aov{};
                        if (!yyjson_obj_get(aobj, "index")) return fail(err, actx + ".index is required");
                        if (!yyjson_obj_get(aobj, "type")) return fail(err, actx + ".type is required");
                        if (!read_opt_signed(aobj, "index", aov.index, err, actx)) return false;
                        if (!read_opt_unsigned(aobj, "type", aov.type, err, actx)) return false;
                        cov.args.push_back(aov);
                    }
                }
                ov.commands.push_back(std::move(cov));
            }
        }

        out.emplace(arch_name, std::move(ov));
    }
    return true;
}

bool parse_insert_items_array(yyjson_val* arr, std::vector<IdeInsertItem>& out, std::string* err,
                              std::string_view ctx) {
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, std::string(ctx) + " must be an array");

    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string ictx = std::string(ctx) + "[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, ictx + " must be an object");

        IdeInsertItem item{};
        if (!read_opt_string(obj, "id", item.id, err, ictx)) return false;
        if (!read_opt_string(obj, "label", item.label, err, ictx)) return false;
        if (item.label.empty()) {
            if (!read_opt_string(obj, "title", item.label, err, ictx)) return false;
        }
        if (!read_opt_string(obj, "submenu", item.submenu, err, ictx)) return false;
        if (!read_opt_string(obj, "when", item.when, err, ictx)) return false;
        if (!read_string_array(yyjson_obj_get(obj, "menu"), item.menu, err, ictx + ".menu")) {
            return false;
        }

        // Fields (`fields` canonical, `inputs` spec §7.1 alias)
        yyjson_val* fields_arr = yyjson_obj_get(obj, "fields");
        if (!fields_arr) fields_arr = yyjson_obj_get(obj, "inputs");
        if (fields_arr && !yyjson_is_null(fields_arr)) {
            if (!yyjson_is_arr(fields_arr)) return fail(err, ictx + ".fields must be an array");
            item.fields.reserve(yyjson_arr_size(fields_arr));
            std::size_t fi = 0;
            std::size_t fmax = 0;
            yyjson_val* fobj = nullptr;
            yyjson_arr_foreach(fields_arr, fi, fmax, fobj) {
                const std::string fctx = ictx + ".fields[" + std::to_string(fi) + "]";
                if (!yyjson_is_obj(fobj)) return fail(err, fctx + " must be an object");
                IdeInsertField f{};
                if (!read_opt_string(fobj, "key", f.key, err, fctx)) return false;
                if (f.key.empty()) {
                    if (!read_opt_string(fobj, "id", f.key, err, fctx)) return false;
                }
                if (!read_opt_string(fobj, "label", f.label, err, fctx)) return false;
                if (!read_opt_string(fobj, "kind", f.kind, err, fctx)) return false;

                yyjson_val* def_v = yyjson_obj_get(fobj, "default_value");
                if (!def_v) def_v = yyjson_obj_get(fobj, "default");
                if (def_v && !yyjson_is_null(def_v)) {
                    if (yyjson_is_str(def_v)) {
                        f.default_value.assign(yyjson_get_str(def_v), yyjson_get_len(def_v));
                    } else if (yyjson_is_bool(def_v)) {
                        f.default_value = yyjson_get_bool(def_v) ? "true" : "false";
                    } else if (yyjson_is_sint(def_v)) {
                        f.default_value = std::to_string(yyjson_get_sint(def_v));
                    } else if (yyjson_is_uint(def_v)) {
                        f.default_value = std::to_string(yyjson_get_uint(def_v));
                    } else {
                        return fail(err, fctx + ".default_value must be a scalar");
                    }
                }

                yyjson_val* opts_arr = yyjson_obj_get(fobj, "enum_options");
                if (!opts_arr) opts_arr = yyjson_obj_get(fobj, "options");
                if (!read_string_array(opts_arr, f.enum_options, err, fctx + ".enum_options")) {
                    return false;
                }
                item.fields.push_back(std::move(f));
            }
        }

        // Template lines (`template_lines` canonical, `template` spec §7.1 alias)
        yyjson_val* tpl_arr = yyjson_obj_get(obj, "template_lines");
        if (!tpl_arr) tpl_arr = yyjson_obj_get(obj, "template");
        if (!read_string_array(tpl_arr, item.template_lines, err, ictx + ".template_lines")) {
            return false;
        }

        out.push_back(std::move(item));
    }
    return true;
}

bool parse_tools_array(yyjson_val* arr, std::vector<IdeToolContribution>& out, std::string* err,
                       std::string_view ctx) {
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, std::string(ctx) + " must be an array");

    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string tctx = std::string(ctx) + "[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, tctx + " must be an object");

        IdeToolContribution tool{};
        if (!read_opt_string(obj, "id", tool.id, err, tctx)) return false;
        if (!read_opt_string(obj, "label", tool.label, err, tctx)) return false;
        if (tool.label.empty()) {
            if (!read_opt_string(obj, "title", tool.label, err, tctx)) return false;
        }
        if (!read_opt_string(obj, "location", tool.location, err, tctx)) return false;
        if (tool.location.empty()) {
            if (!read_opt_string(obj, "placement", tool.location, err, tctx)) return false;
        }
        if (!read_opt_string(obj, "command", tool.command, err, tctx)) return false;
        if (!read_opt_string(obj, "ext", tool.ext, err, tctx)) return false;
        if (!read_opt_string(obj, "icon", tool.icon, err, tctx)) return false;
        if (!read_opt_string(obj, "transport", tool.transport, err, tctx)) return false;
        if (!read_string_array(yyjson_obj_get(obj, "permissions"), tool.permissions, err,
                               tctx + ".permissions")) {
            return false;
        }
        if (yyjson_val* exec_obj = yyjson_obj_get(obj, "executable");
            exec_obj && !yyjson_is_null(exec_obj)) {
            if (!yyjson_is_obj(exec_obj)) {
                return fail(err, tctx + ".executable must be an object");
            }
            std::size_t ei = 0;
            std::size_t emax = 0;
            yyjson_val* ek = nullptr;
            yyjson_val* ev = nullptr;
            yyjson_obj_foreach(exec_obj, ei, emax, ek, ev) {
                if (!yyjson_is_str(ev)) {
                    return fail(err, tctx + ".executable." + std::string(get_sv(ek)) + " must be a string");
                }
                tool.executable.emplace(std::string(get_sv(ek)), std::string(get_sv(ev)));
            }
        }
        out.push_back(std::move(tool));
    }
    return true;
}

bool parse_attr_badges_array(yyjson_val* arr, std::vector<IdeAttrBadge>& out, std::string* err,
                             std::string_view ctx) {
    if (!arr || yyjson_is_null(arr)) return true;
    if (!yyjson_is_arr(arr)) return fail(err, std::string(ctx) + " must be an array");

    std::size_t idx = 0;
    std::size_t max = 0;
    yyjson_val* obj = nullptr;
    yyjson_arr_foreach(arr, idx, max, obj) {
        const std::string bctx = std::string(ctx) + "[" + std::to_string(idx) + "]";
        if (!yyjson_is_obj(obj)) return fail(err, bctx + " must be an object");
        IdeAttrBadge badge{};
        if (!read_opt_string(obj, "attr", badge.attr, err, bctx)) return false;
        if (!read_opt_string(obj, "badge", badge.badge, err, bctx)) return false;
        if (!read_opt_string(obj, "color", badge.color, err, bctx)) return false;
        out.push_back(std::move(badge));
    }
    return true;
}

bool parse_ide_contributes(yyjson_val* v, IdeContributes& out, std::string* err) {
    out = IdeContributes{};
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_obj(v)) return fail(err, "ideContributes must be an object");

    // Direct keys (canonical model)
    if (!parse_insert_items_array(yyjson_obj_get(v, "insertItems"), out.insert_items, err,
                                  "ideContributes.insertItems")) {
        return false;
    }
    if (!parse_tools_array(yyjson_obj_get(v, "tools"), out.tools, err,
                           "ideContributes.tools")) {
        return false;
    }
    if (!parse_tools_array(yyjson_obj_get(v, "customEditors"), out.custom_editors, err,
                           "ideContributes.customEditors")) {
        return false;
    }
    if (!parse_attr_badges_array(yyjson_obj_get(v, "attrBadges"), out.attr_badges, err,
                                 "ideContributes.attrBadges")) {
        return false;
    }

    // Spec §7.1 / §7.2 nested tier1 / tier2 support
    if (yyjson_val* t1 = yyjson_obj_get(v, "tier1"); t1 && !yyjson_is_null(t1)) {
        if (!yyjson_is_obj(t1)) return fail(err, "ideContributes.tier1 must be an object");
        if (!parse_insert_items_array(yyjson_obj_get(t1, "insertItems"), out.insert_items, err,
                                      "ideContributes.tier1.insertItems")) {
            return false;
        }
        if (!parse_insert_items_array(yyjson_obj_get(t1, "insertActions"), out.insert_items, err,
                                      "ideContributes.tier1.insertActions")) {
            return false;
        }
        if (!parse_attr_badges_array(yyjson_obj_get(t1, "attrBadges"), out.attr_badges, err,
                                     "ideContributes.tier1.attrBadges")) {
            return false;
        }
    }
    if (yyjson_val* t2 = yyjson_obj_get(v, "tier2"); t2 && !yyjson_is_null(t2)) {
        if (!yyjson_is_obj(t2)) return fail(err, "ideContributes.tier2 must be an object");
        if (!parse_tools_array(yyjson_obj_get(t2, "tools"), out.tools, err,
                               "ideContributes.tier2.tools")) {
            return false;
        }
        if (!parse_tools_array(yyjson_obj_get(t2, "customEditors"), out.custom_editors, err,
                               "ideContributes.tier2.customEditors")) {
            return false;
        }
    }

    return true;
}

// ---- yyjson mutable writer helpers ----

void add_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

void arr_add_str(yyjson_mut_doc* doc, yyjson_mut_val* arr, std::string_view val) {
    yyjson_mut_arr_add_strncpy(doc, arr, val.data(), val.size());
}

void write_typed_default_mut(yyjson_mut_doc* doc, yyjson_mut_val* parent, const char* key,
                             const std::optional<TypedDefault>& def) {
    if (!def) {
        yyjson_mut_obj_add_null(doc, parent, key);
        return;
    }
    yyjson_mut_val* d = yyjson_mut_obj(doc);
    switch (def->kind) {
        case TypedDefault::Kind::Bool:
            add_str(doc, d, "kind", "bool");
            yyjson_mut_obj_add_bool(doc, d, "value", def->bool_value);
            break;
        case TypedDefault::Kind::Text:
            add_str(doc, d, "kind", "text");
            add_str(doc, d, "value", def->text_value);
            break;
        case TypedDefault::Kind::Int:
        default:
            add_str(doc, d, "kind", "int");
            yyjson_mut_obj_add_sint(doc, d, "value", def->int_value);
            break;
    }
    yyjson_mut_obj_add_val(doc, parent, key, d);
}

void write_tool_mut(yyjson_mut_doc* doc, yyjson_mut_val* arr, const IdeToolContribution& tool) {
    yyjson_mut_val* obj = yyjson_mut_obj(doc);
    add_str(doc, obj, "id", tool.id);
    add_str(doc, obj, "label", tool.label);
    add_str(doc, obj, "location", tool.location);
    add_str(doc, obj, "command", tool.command);
    add_str(doc, obj, "ext", tool.ext);
    if (!tool.icon.empty()) add_str(doc, obj, "icon", tool.icon);
    if (!tool.transport.empty()) add_str(doc, obj, "transport", tool.transport);
    if (!tool.executable.empty()) {
        yyjson_mut_val* exec_obj = yyjson_mut_obj(doc);
        for (const auto& [plat, path] : tool.executable) {
            yyjson_mut_obj_add(exec_obj,
                               yyjson_mut_strncpy(doc, plat.data(), plat.size()),
                               yyjson_mut_strncpy(doc, path.data(), path.size()));
        }
        yyjson_mut_obj_add_val(doc, obj, "executable", exec_obj);
    }
    if (!tool.permissions.empty()) {
        yyjson_mut_val* perms = yyjson_mut_arr(doc);
        for (const auto& p : tool.permissions) arr_add_str(doc, perms, p);
        yyjson_mut_obj_add_val(doc, obj, "permissions", perms);
    }
    yyjson_mut_arr_append(arr, obj);
}

} // namespace

bool parse_library_meta_json(std::string_view jsonc_utf8, LibraryMeta& out, std::string* err) {
    if (jsonc_utf8.empty()) {
        return fail(err, "empty lib.meta.json input");
    }

    yyjson_read_err rerr{};
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read_opts(const_cast<char*>(jsonc_utf8.data()), jsonc_utf8.size(),
                         kJsoncReadFlags, nullptr, &rerr),
        &yyjson_doc_free);
    if (!doc) {
        return fail(err, std::string("JSONC parse error at byte ") + std::to_string(rerr.pos) +
                             ": " + (rerr.msg ? rerr.msg : "unknown error"));
    }

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!root || !yyjson_is_obj(root)) {
        return fail(err, "lib.meta.json root must be a JSON object");
    }

    yyjson_val* sv = yyjson_obj_get(root, "schema_version");
    if (!sv || !yyjson_is_uint(sv)) {
        return fail(err, "missing or invalid required integer field: schema_version");
    }
    const std::uint64_t schema_ver = yyjson_get_uint(sv);
    if (schema_ver != kMetaSchemaVersion) {
        return fail(err, "unsupported schema_version: " + std::to_string(schema_ver) +
                             " (expected " + std::to_string(kMetaSchemaVersion) + ")");
    }

    LibraryMeta meta{};
    meta.schema_version = static_cast<std::uint32_t>(schema_ver);

    if (!read_opt_unsigned(root, "format_version", meta.format_version, err, "root")) return false;
    if (!read_opt_string(root, "guid", meta.guid, err, "root")) return false;
    if (!read_opt_string(root, "name", meta.name, err, "root")) return false;
    if (!read_opt_string(root, "file_stem", meta.file_stem, err, "root")) return false;

    if (yyjson_val* ver = yyjson_obj_get(root, "version"); ver && !yyjson_is_null(ver)) {
        if (!yyjson_is_obj(ver)) return fail(err, "version must be an object");
        if (!read_opt_signed(ver, "major", meta.version.major, err, "version")) return false;
        if (!read_opt_signed(ver, "minor", meta.version.minor, err, "version")) return false;
        if (!read_opt_signed(ver, "build", meta.version.build, err, "version")) return false;
    }

    if (yyjson_val* req = yyjson_obj_get(root, "requires"); req && !yyjson_is_null(req)) {
        if (!yyjson_is_obj(req)) return fail(err, "requires must be an object");
        if (!read_opt_signed(req, "sys_major", meta.requirements.sys_major, err, "requires")) return false;
        if (!read_opt_signed(req, "sys_minor", meta.requirements.sys_minor, err, "requires")) return false;
        if (!read_opt_signed(req, "core_major", meta.requirements.core_major, err, "requires")) return false;
        if (!read_opt_signed(req, "core_minor", meta.requirements.core_minor, err, "requires")) return false;
    }

    if (!read_opt_signed(root, "language", meta.language, err, "root")) return false;
    if (!read_opt_unsigned(root, "state", meta.state, err, "root")) return false;
    if (!read_opt_string(root, "explain", meta.explain, err, "root")) return false;

    if (yyjson_val* auth = yyjson_obj_get(root, "author"); auth && !yyjson_is_null(auth)) {
        if (!yyjson_is_obj(auth)) return fail(err, "author must be an object");
        if (!read_opt_string(auth, "name", meta.author.name, err, "author")) return false;
        if (!read_opt_string(auth, "zip_code", meta.author.zip_code, err, "author")) return false;
        if (!read_opt_string(auth, "address", meta.author.address, err, "author")) return false;
        if (!read_opt_string(auth, "phone", meta.author.phone, err, "author")) return false;
        if (!read_opt_string(auth, "fax", meta.author.fax, err, "author")) return false;
        if (!read_opt_string(auth, "email", meta.author.email, err, "author")) return false;
        if (!read_opt_string(auth, "homepage", meta.author.homepage, err, "author")) return false;
        if (!read_opt_string(auth, "other", meta.author.other, err, "author")) return false;
    }

    if (!read_string_array(yyjson_obj_get(root, "categories"), meta.categories, err, "categories")) {
        return false;
    }
    if (!read_string_array(yyjson_obj_get(root, "depend_files"), meta.depend_files, err, "depend_files")) {
        return false;
    }

    if (yyjson_val* sl = yyjson_obj_get(root, "static_link"); sl && !yyjson_is_null(sl)) {
        if (!yyjson_is_obj(sl)) return fail(err, "static_link must be an object");
        if (!read_opt_string(sl, "notify_symbol", meta.static_link.notify_symbol, err, "static_link")) {
            return false;
        }
        if (!read_string_array(yyjson_obj_get(sl, "dependent_libs"),
                               meta.static_link.dependent_libs, err,
                               "static_link.dependent_libs")) {
            return false;
        }
    }

    if (!parse_platform_table(yyjson_obj_get(root, "platform_table"), meta.platform_table, err)) {
        return false;
    }
    if (!parse_attr_schemas(yyjson_obj_get(root, "attr_schemas"), meta.attr_schemas, err)) {
        return false;
    }
    if (!parse_commands(yyjson_obj_get(root, "commands"), meta.commands, err)) {
        return false;
    }
    if (!parse_types(yyjson_obj_get(root, "types"), meta.types, err)) {
        return false;
    }
    if (!parse_constants(yyjson_obj_get(root, "constants"), meta.constants, err)) {
        return false;
    }
    if (!parse_arch_overrides(yyjson_obj_get(root, "arch_overrides"), meta.arch_overrides, err)) {
        return false;
    }
    if (!parse_ide_contributes(yyjson_obj_get(root, "ideContributes"), meta.ide_contributes, err)) {
        return false;
    }

    out = std::move(meta);
    return true;
}

std::string write_library_meta_json(const LibraryMeta& meta, bool pretty) {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(
        yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!doc) return {};

    yyjson_mut_doc* d = doc.get();
    yyjson_mut_val* root = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);

    yyjson_mut_obj_add_uint(d, root, "schema_version", meta.schema_version);
    yyjson_mut_obj_add_uint(d, root, "format_version", meta.format_version);
    add_str(d, root, "guid", meta.guid);
    add_str(d, root, "name", meta.name);
    add_str(d, root, "file_stem", meta.file_stem);

    {
        yyjson_mut_val* ver = yyjson_mut_obj(d);
        yyjson_mut_obj_add_sint(d, ver, "major", meta.version.major);
        yyjson_mut_obj_add_sint(d, ver, "minor", meta.version.minor);
        yyjson_mut_obj_add_sint(d, ver, "build", meta.version.build);
        yyjson_mut_obj_add_val(d, root, "version", ver);
    }

    {
        yyjson_mut_val* req = yyjson_mut_obj(d);
        yyjson_mut_obj_add_sint(d, req, "sys_major", meta.requirements.sys_major);
        yyjson_mut_obj_add_sint(d, req, "sys_minor", meta.requirements.sys_minor);
        yyjson_mut_obj_add_sint(d, req, "core_major", meta.requirements.core_major);
        yyjson_mut_obj_add_sint(d, req, "core_minor", meta.requirements.core_minor);
        yyjson_mut_obj_add_val(d, root, "requires", req);
    }

    yyjson_mut_obj_add_sint(d, root, "language", meta.language);
    yyjson_mut_obj_add_uint(d, root, "state", meta.state);
    add_str(d, root, "explain", meta.explain);

    {
        yyjson_mut_val* auth = yyjson_mut_obj(d);
        add_str(d, auth, "name", meta.author.name);
        add_str(d, auth, "zip_code", meta.author.zip_code);
        add_str(d, auth, "address", meta.author.address);
        add_str(d, auth, "phone", meta.author.phone);
        add_str(d, auth, "fax", meta.author.fax);
        add_str(d, auth, "email", meta.author.email);
        add_str(d, auth, "homepage", meta.author.homepage);
        add_str(d, auth, "other", meta.author.other);
        yyjson_mut_obj_add_val(d, root, "author", auth);
    }

    {
        yyjson_mut_val* cats = yyjson_mut_arr(d);
        for (const auto& c : meta.categories) arr_add_str(d, cats, c);
        yyjson_mut_obj_add_val(d, root, "categories", cats);
    }

    {
        yyjson_mut_val* deps = yyjson_mut_arr(d);
        for (const auto& dep : meta.depend_files) arr_add_str(d, deps, dep);
        yyjson_mut_obj_add_val(d, root, "depend_files", deps);
    }

    {
        yyjson_mut_val* sl = yyjson_mut_obj(d);
        add_str(d, sl, "notify_symbol", meta.static_link.notify_symbol);
        yyjson_mut_val* libs = yyjson_mut_arr(d);
        for (const auto& lib : meta.static_link.dependent_libs) arr_add_str(d, libs, lib);
        yyjson_mut_obj_add_val(d, sl, "dependent_libs", libs);
        yyjson_mut_obj_add_val(d, root, "static_link", sl);
    }

    if (!meta.platform_table) {
        yyjson_mut_obj_add_null(d, root, "platform_table");
    } else {
        const auto& pt = *meta.platform_table;
        yyjson_mut_val* pto = yyjson_mut_obj(d);
        yyjson_mut_obj_add_uint(d, pto, "abi_version", edk::platform::kPlatformTableAbiVersion);
        yyjson_mut_obj_add_uint(d, pto, "lib_os", pt.lib_os);
        yyjson_mut_obj_add_uint(d, pto, "default_cmd_os", pt.default_cmd_os);
        yyjson_mut_obj_add_uint(d, pto, "default_type_os", pt.default_type_os);
        yyjson_mut_obj_add_uint(d, pto, "table_flags", pt.table_flags);
        yyjson_mut_val* ovs = yyjson_mut_arr(d);
        for (const auto& ov : pt.overrides) {
            yyjson_mut_val* ovo = yyjson_mut_obj(d);
            yyjson_mut_obj_add_uint(d, ovo, "kind", ov.kind);
            yyjson_mut_obj_add_uint(d, ovo, "index", ov.index);
            yyjson_mut_obj_add_uint(d, ovo, "mode", ov.mode);
            yyjson_mut_obj_add_uint(d, ovo, "os_mask", ov.os_mask);
            yyjson_mut_arr_append(ovs, ovo);
        }
        yyjson_mut_obj_add_val(d, pto, "overrides", ovs);
        yyjson_mut_obj_add_val(d, root, "platform_table", pto);
    }

    {
        yyjson_mut_val* attrs = yyjson_mut_arr(d);
        for (const auto& a : meta.attr_schemas) {
            yyjson_mut_val* ao = yyjson_mut_obj(d);
            add_str(d, ao, "name", a.name);
            add_str(d, ao, "alias", a.alias);
            add_str(d, ao, "group", a.group);
            add_str(d, ao, "doc", a.doc);
            add_str(d, ao, "default_value", a.default_value);
            add_str(d, ao, "enum_options", a.enum_options);
            add_str(d, ao, "namespace", a.namespace_name);
            yyjson_mut_obj_add_uint(d, ao, "target_mask", a.target_mask);
            yyjson_mut_obj_add_uint(d, ao, "value_kind", a.value_kind);
            yyjson_mut_obj_add_uint(d, ao, "origin", a.origin);
            yyjson_mut_obj_add_uint(d, ao, "flags", a.flags);
            if (a.hook_cmd_slot >= 0) {
                yyjson_mut_obj_add_sint(d, ao, "hook_cmd_slot", static_cast<std::int64_t>(a.hook_cmd_slot));
            }
            if (a.hook_flags != 0u) {
                yyjson_mut_obj_add_uint(d, ao, "hook_flags", a.hook_flags);
            }
            yyjson_mut_arr_append(attrs, ao);
        }
        yyjson_mut_obj_add_val(d, root, "attr_schemas", attrs);
    }

    {
        yyjson_mut_val* cmds = yyjson_mut_arr(d);
        for (std::size_t i = 0; i < meta.commands.size(); ++i) {
            const auto& cmd = meta.commands[i];
            yyjson_mut_val* co = yyjson_mut_obj(d);
            yyjson_mut_obj_add_sint(d, co, "index", static_cast<std::int64_t>(i));
            add_str(d, co, "name", cmd.name);
            add_str(d, co, "english", cmd.english);
            add_str(d, co, "explain", cmd.explain);
            add_str(d, co, "symbol", cmd.symbol);
            yyjson_mut_obj_add_sint(d, co, "category", cmd.category);
            yyjson_mut_obj_add_uint(d, co, "state", cmd.state);
            yyjson_mut_obj_add_uint(d, co, "return_type", cmd.return_type);
            yyjson_mut_obj_add_uint(d, co, "syntax_key", cmd.syntax_key);
            yyjson_mut_obj_add_sint(d, co, "user_level", cmd.user_level);
            yyjson_mut_obj_add_sint(d, co, "bitmap_index", cmd.bitmap_index);
            yyjson_mut_obj_add_sint(d, co, "bitmap_count", cmd.bitmap_count);

            yyjson_mut_val* args = yyjson_mut_arr(d);
            for (const auto& arg : cmd.args) {
                yyjson_mut_val* ao = yyjson_mut_obj(d);
                add_str(d, ao, "name", arg.name);
                add_str(d, ao, "explain", arg.explain);
                yyjson_mut_obj_add_sint(d, ao, "bitmap_index", arg.bitmap_index);
                yyjson_mut_obj_add_sint(d, ao, "bitmap_count", arg.bitmap_count);
                yyjson_mut_obj_add_uint(d, ao, "type", arg.type);
                yyjson_mut_obj_add_uint(d, ao, "state", arg.state);
                write_typed_default_mut(d, ao, "default", arg.default_value);
                yyjson_mut_arr_append(args, ao);
            }
            yyjson_mut_obj_add_val(d, co, "args", args);
            yyjson_mut_arr_append(cmds, co);
        }
        yyjson_mut_obj_add_val(d, root, "commands", cmds);
    }

    {
        yyjson_mut_val* types = yyjson_mut_arr(d);
        for (std::size_t ti = 0; ti < meta.types.size(); ++ti) {
            const auto& dt = meta.types[ti];
            yyjson_mut_val* to = yyjson_mut_obj(d);
            yyjson_mut_obj_add_sint(d, to, "index", static_cast<std::int64_t>(ti));
            add_str(d, to, "name", dt.name);
            add_str(d, to, "english", dt.english);
            add_str(d, to, "explain", dt.explain);
            yyjson_mut_obj_add_uint(d, to, "state", dt.state);
            yyjson_mut_obj_add_uint(d, to, "unit_bmp_id", dt.unit_bmp_id);
            yyjson_mut_obj_add_bool(d, to, "has_interface", dt.has_interface);

            yyjson_mut_val* mcmds = yyjson_mut_arr(d);
            for (std::int32_t cid : dt.method_cmd_ids) {
                yyjson_mut_arr_add_sint(d, mcmds, cid);
            }
            yyjson_mut_obj_add_val(d, to, "method_cmd_ids", mcmds);
            yyjson_mut_obj_add_sint(d, to, "event_version", dt.event_version);

            yyjson_mut_val* props = yyjson_mut_arr(d);
            for (std::size_t pi = 0; pi < dt.properties.size(); ++pi) {
                const auto& pr = dt.properties[pi];
                yyjson_mut_val* po = yyjson_mut_obj(d);
                yyjson_mut_obj_add_sint(d, po, "index", static_cast<std::int64_t>(pi));
                add_str(d, po, "name", pr.name);
                add_str(d, po, "english", pr.english);
                add_str(d, po, "explain", pr.explain);
                yyjson_mut_obj_add_sint(d, po, "kind", pr.kind);
                yyjson_mut_obj_add_uint(d, po, "state", pr.state);
                yyjson_mut_val* picks = yyjson_mut_arr(d);
                for (const auto& ps : pr.pick_strings) arr_add_str(d, picks, ps);
                yyjson_mut_obj_add_val(d, po, "pick_strings", picks);
                yyjson_mut_arr_append(props, po);
            }
            yyjson_mut_obj_add_val(d, to, "properties", props);

            yyjson_mut_val* elems = yyjson_mut_arr(d);
            for (std::size_t ei = 0; ei < dt.elements.size(); ++ei) {
                const auto& el = dt.elements[ei];
                yyjson_mut_val* eo = yyjson_mut_obj(d);
                yyjson_mut_obj_add_sint(d, eo, "index", static_cast<std::int64_t>(ei));
                yyjson_mut_obj_add_uint(d, eo, "type", el.type);
                add_str(d, eo, "name", el.name);
                add_str(d, eo, "english", el.english);
                add_str(d, eo, "explain", el.explain);
                yyjson_mut_obj_add_uint(d, eo, "state", el.state);
                yyjson_mut_val* dims = yyjson_mut_arr(d);
                for (std::int32_t bound : el.array_dims) {
                    yyjson_mut_arr_add_sint(d, dims, bound);
                }
                yyjson_mut_obj_add_val(d, eo, "array_dims", dims);
                write_typed_default_mut(d, eo, "default", el.default_value);
                yyjson_mut_arr_append(elems, eo);
            }
            yyjson_mut_obj_add_val(d, to, "elements", elems);

            yyjson_mut_val* evs = yyjson_mut_arr(d);
            for (std::size_t evi = 0; evi < dt.events.size(); ++evi) {
                const auto& ev = dt.events[evi];
                yyjson_mut_val* evo = yyjson_mut_obj(d);
                yyjson_mut_obj_add_sint(d, evo, "index", static_cast<std::int64_t>(evi));
                add_str(d, evo, "name", ev.name);
                add_str(d, evo, "explain", ev.explain);
                yyjson_mut_obj_add_uint(d, evo, "state", ev.state);
                yyjson_mut_obj_add_uint(d, evo, "return_type", ev.return_type);
                yyjson_mut_val* eargs = yyjson_mut_arr(d);
                for (const auto& ea : ev.args) {
                    yyjson_mut_val* eao = yyjson_mut_obj(d);
                    add_str(d, eao, "name", ea.name);
                    add_str(d, eao, "explain", ea.explain);
                    yyjson_mut_obj_add_uint(d, eao, "state", ea.state);
                    yyjson_mut_obj_add_uint(d, eao, "type", ea.type);
                    yyjson_mut_arr_append(eargs, eao);
                }
                yyjson_mut_obj_add_val(d, evo, "args", eargs);
                yyjson_mut_arr_append(evs, evo);
            }
            yyjson_mut_obj_add_val(d, to, "events", evs);

            yyjson_mut_arr_append(types, to);
        }
        yyjson_mut_obj_add_val(d, root, "types", types);
    }

    {
        yyjson_mut_val* consts = yyjson_mut_arr(d);
        for (std::size_t ci = 0; ci < meta.constants.size(); ++ci) {
            const auto& c = meta.constants[ci];
            yyjson_mut_val* co = yyjson_mut_obj(d);
            yyjson_mut_obj_add_sint(d, co, "index", static_cast<std::int64_t>(ci));
            add_str(d, co, "name", c.name);
            add_str(d, co, "english", c.english);
            add_str(d, co, "explain", c.explain);
            yyjson_mut_obj_add_sint(d, co, "layout", c.layout);
            yyjson_mut_obj_add_sint(d, co, "kind", edk::abi::Raw(c.kind));
            switch (c.kind) {
                case edk::abi::ConstType::Num: {
                    double val = c.num_value;
                    std::string hex = c.num_bits_hex;
                    if (!hex.empty()) {
                        std::uint64_t bits = 0;
                        if (parse_hex_u64(hex, bits)) {
                            std::memcpy(&val, &bits, sizeof(bits));
                            hex = format_u64_hex_fixed(bits);
                        } else {
                            hex = format_double_bits_hex(val);
                        }
                    } else {
                        hex = format_double_bits_hex(val);
                    }
                    if (std::isfinite(val)) {
                        yyjson_mut_obj_add_real(d, co, "value", val);
                    } else {
                        yyjson_mut_obj_add_null(d, co, "value");
                    }
                    add_str(d, co, "num_bits_hex", hex);
                    break;
                }
                case edk::abi::ConstType::Bool:
                    yyjson_mut_obj_add_bool(d, co, "value", c.bool_value);
                    break;
                case edk::abi::ConstType::Text:
                    add_str(d, co, "value", c.text_value);
                    break;
                case edk::abi::ConstType::Null:
                default:
                    yyjson_mut_obj_add_null(d, co, "value");
                    break;
            }
            yyjson_mut_arr_append(consts, co);
        }
        yyjson_mut_obj_add_val(d, root, "constants", consts);
    }

    if (!meta.arch_overrides.empty()) {
        yyjson_mut_val* ao = yyjson_mut_obj(d);
        for (const auto& [arch_name, ov] : meta.arch_overrides) {
            yyjson_mut_val* entry = yyjson_mut_obj(d);
            if (!ov.inherits.empty()) {
                add_str(d, entry, "inherits", ov.inherits);
            }
            if (!ov.types.empty()) {
                yyjson_mut_val* tarr = yyjson_mut_arr(d);
                for (const auto& tov : ov.types) {
                    yyjson_mut_val* to = yyjson_mut_obj(d);
                    yyjson_mut_obj_add_sint(d, to, "index", tov.index);
                    yyjson_mut_val* earr = yyjson_mut_arr(d);
                    for (const auto& eov : tov.elements) {
                        yyjson_mut_val* eo = yyjson_mut_obj(d);
                        yyjson_mut_obj_add_sint(d, eo, "index", eov.index);
                        yyjson_mut_obj_add_uint(d, eo, "type", eov.type);
                        yyjson_mut_arr_append(earr, eo);
                    }
                    yyjson_mut_obj_add_val(d, to, "elements", earr);
                    yyjson_mut_arr_append(tarr, to);
                }
                yyjson_mut_obj_add_val(d, entry, "types", tarr);
            }
            if (!ov.commands.empty()) {
                yyjson_mut_val* carr = yyjson_mut_arr(d);
                for (const auto& cov : ov.commands) {
                    yyjson_mut_val* co = yyjson_mut_obj(d);
                    yyjson_mut_obj_add_sint(d, co, "index", cov.index);
                    if (cov.return_type.has_value()) {
                        yyjson_mut_obj_add_uint(d, co, "return_type", *cov.return_type);
                    }
                    if (!cov.args.empty()) {
                        yyjson_mut_val* aarr = yyjson_mut_arr(d);
                        for (const auto& aov : cov.args) {
                            yyjson_mut_val* aobj = yyjson_mut_obj(d);
                            yyjson_mut_obj_add_sint(d, aobj, "index", aov.index);
                            yyjson_mut_obj_add_uint(d, aobj, "type", aov.type);
                            yyjson_mut_arr_append(aarr, aobj);
                        }
                        yyjson_mut_obj_add_val(d, co, "args", aarr);
                    }
                    yyjson_mut_arr_append(carr, co);
                }
                yyjson_mut_obj_add_val(d, entry, "commands", carr);
            }
            yyjson_mut_obj_add(ao, yyjson_mut_strncpy(d, arch_name.data(), arch_name.size()), entry);
        }
        yyjson_mut_obj_add_val(d, root, "arch_overrides", ao);
    }

    if (!meta.ide_contributes.empty()) {
        yyjson_mut_val* ic = yyjson_mut_obj(d);
        if (!meta.ide_contributes.insert_items.empty()) {
            yyjson_mut_val* items = yyjson_mut_arr(d);
            for (const auto& item : meta.ide_contributes.insert_items) {
                yyjson_mut_val* io = yyjson_mut_obj(d);
                add_str(d, io, "id", item.id);
                add_str(d, io, "label", item.label);
                add_str(d, io, "submenu", item.submenu);
                if (!item.menu.empty()) {
                    yyjson_mut_val* marr = yyjson_mut_arr(d);
                    for (const auto& m : item.menu) arr_add_str(d, marr, m);
                    yyjson_mut_obj_add_val(d, io, "menu", marr);
                }
                if (!item.when.empty()) add_str(d, io, "when", item.when);

                yyjson_mut_val* farr = yyjson_mut_arr(d);
                for (const auto& f : item.fields) {
                    yyjson_mut_val* fo = yyjson_mut_obj(d);
                    add_str(d, fo, "key", f.key);
                    add_str(d, fo, "label", f.label);
                    add_str(d, fo, "kind", f.kind);
                    add_str(d, fo, "default_value", f.default_value);
                    yyjson_mut_val* opts = yyjson_mut_arr(d);
                    for (const auto& opt : f.enum_options) arr_add_str(d, opts, opt);
                    yyjson_mut_obj_add_val(d, fo, "enum_options", opts);
                    yyjson_mut_arr_append(farr, fo);
                }
                yyjson_mut_obj_add_val(d, io, "fields", farr);

                yyjson_mut_val* lines = yyjson_mut_arr(d);
                for (const auto& line : item.template_lines) arr_add_str(d, lines, line);
                yyjson_mut_obj_add_val(d, io, "template_lines", lines);
                yyjson_mut_arr_append(items, io);
            }
            yyjson_mut_obj_add_val(d, ic, "insertItems", items);
        }
        if (!meta.ide_contributes.tools.empty()) {
            yyjson_mut_val* tools = yyjson_mut_arr(d);
            for (const auto& t : meta.ide_contributes.tools) write_tool_mut(d, tools, t);
            yyjson_mut_obj_add_val(d, ic, "tools", tools);
        }
        if (!meta.ide_contributes.custom_editors.empty()) {
            yyjson_mut_val* eds = yyjson_mut_arr(d);
            for (const auto& ce : meta.ide_contributes.custom_editors) write_tool_mut(d, eds, ce);
            yyjson_mut_obj_add_val(d, ic, "customEditors", eds);
        }
        if (!meta.ide_contributes.attr_badges.empty()) {
            yyjson_mut_val* badges = yyjson_mut_arr(d);
            for (const auto& b : meta.ide_contributes.attr_badges) {
                yyjson_mut_val* bo = yyjson_mut_obj(d);
                add_str(d, bo, "attr", b.attr);
                add_str(d, bo, "badge", b.badge);
                add_str(d, bo, "color", b.color);
                yyjson_mut_arr_append(badges, bo);
            }
            yyjson_mut_obj_add_val(d, ic, "attrBadges", badges);
        }
        yyjson_mut_obj_add_val(d, root, "ideContributes", ic);
    }

    const yyjson_write_flag wflags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    std::size_t len = 0;
    yyjson_write_err werr{};
    std::unique_ptr<char, decltype(&std::free)> raw(
        yyjson_mut_write_opts(d, wflags, nullptr, &len, &werr), &std::free);
    if (!raw) return {};

    std::string out(raw.get(), len);
    if (pretty) out.push_back('\n');
    return out;
}

bool load_library_meta_file(const std::filesystem::path& path, LibraryMeta& out, std::string* err) {
    const auto u8 = path.u8string();
    const std::string path_utf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return fail(err, "failed to open meta file: " + path_utf8);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (!ifs && !ifs.eof()) {
        return fail(err, "failed to read meta file: " + path_utf8);
    }
    return parse_library_meta_json(oss.str(), out, err);
}

bool save_library_meta_file(const std::filesystem::path& path, const LibraryMeta& meta,
                            bool pretty, std::string* err) {
    const auto u8 = path.u8string();
    const std::string path_utf8(reinterpret_cast<const char*>(u8.data()), u8.size());
    const std::string json = write_library_meta_json(meta, pretty);
    if (json.empty()) {
        return fail(err, "failed to serialize LibraryMeta to JSON");
    }
    std::error_code ec;
    if (path.has_parent_path() && !path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return fail(err, "failed to create parent directory: " + ec.message());
        }
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return fail(err, "failed to open output meta file: " + path_utf8);
    }
    ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
    if (!ofs) {
        return fail(err, "failed to write output meta file: " + path_utf8);
    }
    return true;
}

} // namespace easy_libmeta
