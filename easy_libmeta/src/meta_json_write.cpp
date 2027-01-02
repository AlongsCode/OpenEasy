#include "meta_json_internal.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>

namespace easy_libmeta {
namespace {

using namespace detail;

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

using namespace detail;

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

    if (!meta.super_template_info.empty()) {
        add_str(d, root, "super_template_info", meta.super_template_info);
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
