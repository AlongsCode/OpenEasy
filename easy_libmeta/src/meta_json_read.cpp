#include "meta_json_internal.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>

namespace easy_libmeta {
namespace detail {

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


} // namespace detail

namespace {

using namespace detail;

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


} // namespace

using namespace detail;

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
    if (!read_opt_string(root, "super_template_info", meta.super_template_info, err, "root")) {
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


} // namespace easy_libmeta
