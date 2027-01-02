#include "meta_json_internal.hpp"

namespace easy_libmeta::detail {
namespace {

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


} // namespace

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


} // namespace easy_libmeta::detail
