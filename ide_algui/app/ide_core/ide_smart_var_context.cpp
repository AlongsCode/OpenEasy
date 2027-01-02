#include "ide_smart_var_internal.hpp"
#include "ide_live_source_index.hpp"
#include "ide_text_utils.hpp"
#include "ide_universal_symbols.hpp"
#include "edk/abi.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core::smart_var_detail {

namespace {

const char* concrete_system_type_name(uint32_t dt) noexcept {
    switch (static_cast<edk::abi::SystemDataType>(dt)) {
        case edk::abi::SystemDataType::Byte:         return "字节型";
        case edk::abi::SystemDataType::Short:        return "短整数型";
        case edk::abi::SystemDataType::Int:          return "整数型";
        case edk::abi::SystemDataType::Int64:        return "长整数型";
        case edk::abi::SystemDataType::Float:        return "小数型";
        case edk::abi::SystemDataType::Double:       return "双精度小数型";
        case edk::abi::SystemDataType::Bool:         return "逻辑型";
        case edk::abi::SystemDataType::DateTime:     return "日期时间型";
        case edk::abi::SystemDataType::SubPtr:       return "子程序指针";
        case edk::abi::SystemDataType::Text:         return "文本型";
        case edk::abi::SystemDataType::Bin:          return "字节集";
        case edk::abi::SystemDataType::UInt16:       return "短正整数型";
        case edk::abi::SystemDataType::UInt32:       return "正整数型";
        case edk::abi::SystemDataType::UInt64:       return "长正整数型";
        case edk::abi::SystemDataType::PlatformInt:  return "平台整数型";
        case edk::abi::SystemDataType::PlatformUInt: return "平台正整数型";
        default:                                     return "";
    }
}

std::string resolve_concrete_type_name(const eobjparse::Project* proj,
                                       const SdkMetadataIndex* sdk,
                                       uint32_t raw_dt,
                                       bool* out_is_array = nullptr) {
    constexpr uint32_t kArrayMask = 0x20000000u;
    uint32_t dt = raw_dt;
    if ((dt & 0xC0000000u) == 0x80000000u && (dt & kArrayMask) != 0u) {
        if (out_is_array) *out_is_array = true;
        dt &= ~kArrayMask;
    }
    if (dt == 0u || dt == 65536u || dt == 131072u) return {};
    if ((dt & edk::abi::kDataTypeSystemMask) != 0u) {
        const char* sys = concrete_system_type_name(dt);
        return sys ? std::string(sys) : std::string{};
    }
    if (proj) {
        for (const auto& d : proj->program.dataTypes) {
            if (d.id == dt && !d.name.empty()) return d.name;
        }
        for (const auto& a : proj->program.assemblies) {
            if (a.IsClass() && a.id == dt && !a.name.empty()) return a.name;
        }
        for (const auto& f : proj->resource.forms) {
            if (f.id == dt && !f.name.empty()) return f.name;
        }
    }
    if (sdk) {
        if (const auto* tm = sdk->find_type_by_id(dt)) {
            if (!is_non_concrete_type_name(tm->name)) return tm->name;
        }
        const std::string resolved = sdk->resolve_type_name(dt);
        if (!is_non_concrete_type_name(resolved) && !resolved.starts_with("类型_")) {
            return resolved;
        }
    }
    return {};
}

std::string infer_literal_value_type(std::string_view raw) {
    raw = trim_easy_ws_sv(raw);
    if (raw.empty()) return {};
    if ((raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') ||
        (raw.size() >= 6 && raw.starts_with("“") && raw.ends_with("”"))) {
        return "文本型";
    }
    if (raw == "真" || raw == "假") return "逻辑型";
    if (raw.front() == '[' && raw.back() == ']') return "日期时间型";
    if (raw.front() == '{' && raw.back() == '}') return "字节集";
    size_t i = 0;
    if (raw[i] == '+' || raw[i] == '-') ++i;
    if (i + 2 < raw.size() && raw[i] == '0' && (raw[i + 1] == 'x' || raw[i + 1] == 'X')) {
        bool ok_hex = false;
        for (size_t k = i + 2; k < raw.size(); ++k) {
            const unsigned char hc = static_cast<unsigned char>(raw[k]);
            if ((hc >= '0' && hc <= '9') || (hc >= 'a' && hc <= 'f') || (hc >= 'A' && hc <= 'F')) ok_hex = true;
            else if (hc != '_') return {};
        }
        return ok_hex ? "整数型" : "";
    }
    if (i + 2 < raw.size() && raw[i] == '0' && (raw[i + 1] == 'b' || raw[i + 1] == 'B')) {
        bool ok_bin = false;
        for (size_t k = i + 2; k < raw.size(); ++k) {
            const unsigned char bc = static_cast<unsigned char>(raw[k]);
            if (bc == '0' || bc == '1') ok_bin = true;
            else if (bc != '_') return {};
        }
        return ok_bin ? "整数型" : "";
    }
    bool has_digit = false;
    bool has_dot = false;
    for (; i < raw.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c >= '0' && c <= '9') {
            has_digit = true;
        } else if (c == '_') {
            continue;
        } else if (c == '.' && !has_dot) {
            has_dot = true;
        } else {
            return {};
        }
    }
    if (!has_digit) return {};
    return has_dot ? "双精度小数型" : "整数型";
}

} // namespace

bool is_non_concrete_type_name(std::string_view tn) noexcept {
    return tn.empty() || tn == "无" || tn == "空" || tn == "通用型" || tn == "条件语句型";
}

bool SmartVarContext::is_defined(std::string_view name) const {
    if (defined_symbols.find(std::string(name)) != defined_symbols.end()) return true;
    if (sdk) {
        if (const auto* cmd = sdk->find_command(name, false)) {
            if (cmd->name == name) return true;
        }
        if (const auto* tm = sdk->find_type_by_name(name)) {
            if (tm->name == name) return true;
        }
    }
    return false;
}

uint32_t SmartVarContext::resolve_type_id_by_name(std::string_view type_name) const {
    if (type_name.empty()) return 0u;
    if (project) {
        for (const auto& d : project->program.dataTypes) {
            if (d.name == type_name) return d.id;
        }
        for (const auto& a : project->program.assemblies) {
            if (a.IsClass() && a.name == type_name) return a.id;
        }
        for (const auto& f : project->resource.forms) {
            if (f.name == type_name) return f.id;
        }
    }
    if (sdk) {
        if (const auto* tm = sdk->find_type_by_name(type_name)) return tm->type_id;
    }
    return 0u;
}

InferredType SmartVarContext::lookup_member_type(const InferredType& base, std::string_view member_name) const {
    InferredType out;
    if (member_name.empty()) return out;

    if (auto fit = form_units.find(base.type_name); fit != form_units.end()) {
        if (auto uit = fit->second.find(std::string(member_name)); uit != fit->second.end()) {
            out.type_name = uit->second.type_name;
            out.type_id = uit->second.type_id;
            out.is_array = uit->second.is_array;
            return out;
        }
    }

    if (auto sit = structs.find(base.type_name); sit != structs.end()) {
        if (auto mit = sit->second.members.find(std::string(member_name)); mit != sit->second.members.end()) {
            out.type_name = mit->second.type_name;
            out.type_id = mit->second.type_id;
            out.is_array = mit->second.is_array;
            return out;
        }
    }

    uint32_t owner_id = base.type_id;
    if (owner_id == 0u && !base.type_name.empty()) {
        owner_id = resolve_type_id_by_name(base.type_name);
    }
    if (sdk && owner_id != 0u) {
        if (const auto* prop = sdk->find_property(owner_id, member_name)) {
            if (prop->is_element) {
                bool arr = !prop->array_spec.empty();
                out.type_name = resolve_concrete_type_name(project, sdk, prop->value_type, &arr);
                out.type_id = prop->value_type;
                out.is_array = arr;
                return out;
            }
            const uint32_t prop_dt = prop->value_type != 0u
                ? prop->value_type
                : edk::abi::UnitPropertyDataType(static_cast<int>(prop->prop_kind));
            out.type_name = resolve_concrete_type_name(project, sdk, prop_dt);
            out.type_id = prop_dt;
            out.is_array = false;
            return out;
        }
    }

    if (member_name == "内容" || member_name == "标题" || member_name == "标记" ||
        member_name == "文本" || member_name == "现行选中项文本") {
        out.type_name = "文本型";
        return out;
    }
    if (member_name == "左边" || member_name == "顶边" || member_name == "宽度" ||
        member_name == "高度" || member_name == "底色" || member_name == "文本颜色" ||
        member_name == "现行选中项" || member_name == "表项数" || member_name == "长度" ||
        member_name == "位置" || member_name == "最大位置" || member_name == "最小位置") {
        out.type_name = "整数型";
        return out;
    }
    if (member_name == "可视" || member_name == "禁止" || member_name == "选中" ||
        member_name == "只读" || member_name == "允许拖动") {
        out.type_name = "逻辑型";
        return out;
    }
    if (member_name == "图片" || member_name == "底图" || member_name == "图标") {
        out.type_name = "字节集";
        return out;
    }
    return out;
}

void SmartVarContext::fill_callable_from_sdk_cmd(const SdkCommandMeta& cmd,
                                                 std::string_view fallback_name,
                                                 CallableSig& out) const {
    out.display_name = cmd.name.empty() ? std::string(fallback_name) : cmd.name;
    out.return_array = edk::abi::HasFlag(
        static_cast<edk::abi::CommandState>(cmd.state),
        edk::abi::CommandState::ReturnArray);
    out.return_type = resolve_concrete_type_name(project, sdk, cmd.return_type, &out.return_array);
    out.return_type_id = cmd.return_type;
    out.variadic = edk::abi::HasFlag(
        static_cast<edk::abi::CommandState>(cmd.state),
        edk::abi::CommandState::AllowAppendNewArg);
    out.params.clear();
    out.params.reserve(cmd.args.size());
    for (const auto& a : cmd.args) {
        ParamSig ps;
        const auto st = static_cast<edk::abi::ArgState>(a.state);
        ps.is_array = edk::abi::HasFlag(st, edk::abi::ArgState::ReceiveVarArray) ||
                      edk::abi::HasFlag(st, edk::abi::ArgState::ReceiveArrayData);
        ps.type_name = resolve_concrete_type_name(project, sdk, a.type, &ps.is_array);
        ps.type_id = a.type;
        out.params.push_back(std::move(ps));
    }
}

bool SmartVarContext::lookup_callable(std::string_view name, CallableSig& out) const {
    if (auto it = callables.find(std::string(name)); it != callables.end()) {
        out = it->second;
        return true;
    }
    if (sdk) {
        if (const auto* cmd = sdk->find_command(name, false)) {
            fill_callable_from_sdk_cmd(*cmd, name, out);
            return true;
        }
    }
    return false;
}

bool SmartVarContext::lookup_method(const InferredType& owner, std::string_view method_name, CallableSig& out) const {
    if (method_name.empty()) return false;
    if (!owner.type_name.empty()) {
        if (auto cit = class_methods.find(owner.type_name); cit != class_methods.end()) {
            if (auto mit = cit->second.find(std::string(method_name)); mit != cit->second.end()) {
                out = mit->second;
                return true;
            }
        }
    }
    uint32_t owner_id = owner.type_id;
    if (owner_id == 0u && !owner.type_name.empty()) {
        owner_id = resolve_type_id_by_name(owner.type_name);
    }
    if (sdk && owner_id != 0u) {
        if (const auto* cmd = sdk->find_method(owner_id, method_name)) {
            fill_callable_from_sdk_cmd(*cmd, method_name, out);
            return true;
        }
    }
    return false;
}

std::string SmartVarContext::lookup_const_type(std::string_view name) const {
    if (auto it = const_types.find(std::string(name)); it != const_types.end()) {
        return it->second;
    }
    const size_t dot = name.find('.');
    if (dot != std::string_view::npos && sdk) {
        const std::string_view owner = name.substr(0, dot);
        const std::string_view elem = name.substr(dot + 1);
        if (const auto* tm = sdk->find_type_by_name(owner)) {
            if (const auto* prop = sdk->find_property(tm->type_id, elem)) {
                if (prop->is_element) {
                    const std::string tn = resolve_concrete_type_name(project, sdk, prop->value_type);
                    return tn.empty() ? std::string("整数型") : tn;
                }
            }
            if (tm->is_enum) return "整数型";
        }
    }
    if (sdk) {
        if (const auto* sc = sdk->find_const(name)) {
            switch (static_cast<edk::abi::ConstType>(sc->const_type)) {
                case edk::abi::ConstType::Text: return "文本型";
                case edk::abi::ConstType::Bool: return "逻辑型";
                case edk::abi::ConstType::Num: {
                    const double v = sc->num_value;
                    if (std::isfinite(v) && std::trunc(v) == v &&
                        v >= -2147483648.0 && v <= 2147483647.0) {
                        return "整数型";
                    }
                    return "双精度小数型";
                }
                default: break;
            }
        }
    }
    return {};
}

SmartVarContext build_smart_var_context(const SmartVarRequest& req) {
    SmartVarContext ctx;
    ctx.project = req.project;
    ctx.sdk = req.sdk;

    if (req.project) {
        const auto& proj = *req.project;
        for (const auto& g : proj.program.globals) {
            if (g.name.empty()) continue;
            ctx.defined_symbols.insert(g.name);
            bool arr = (g.dimensions > 0u && g.dimensions <= 200u);
            std::string tn = resolve_concrete_type_name(req.project, req.sdk, g.type, &arr);
            ctx.vars[g.name] = VarBinding{std::move(tn), g.type, arr};
        }
        for (const auto& dt : proj.program.dataTypes) {
            if (dt.name.empty()) continue;
            ctx.defined_symbols.insert(dt.name);
            StructDef sd;
            for (const auto& m : dt.memberList) {
                if (m.name.empty()) continue;
                bool arr = (m.dimensions > 0u && m.dimensions <= 200u);
                std::string tn = resolve_concrete_type_name(req.project, req.sdk, m.type, &arr);
                sd.members[m.name] = VarBinding{std::move(tn), m.type, arr};
            }
            ctx.structs[dt.name] = std::move(sd);
        }
        for (const auto& d : proj.program.dllCommands) {
            if (d.name.empty()) continue;
            ctx.defined_symbols.insert(d.name);
            CallableSig sig;
            sig.display_name = d.name;
            sig.return_type = resolve_concrete_type_name(req.project, req.sdk, d.returnType, &sig.return_array);
            sig.return_type_id = d.returnType;
            for (const auto& p : d.parameterList) {
                ParamSig ps;
                ps.is_array = ((p.flags & 0x08u) != 0u) || (p.dimensions > 0u && p.dimensions <= 200u);
                ps.type_name = resolve_concrete_type_name(req.project, req.sdk, p.type, &ps.is_array);
                ps.type_id = p.type;
                sig.params.push_back(std::move(ps));
            }
            ctx.callables[d.name] = std::move(sig);
        }
        for (const auto& f : proj.resource.forms) {
            if (!f.name.empty()) {
                ctx.defined_symbols.insert(f.name);
                uint32_t win_type_id = f.id;
                if (!f.units.empty() && f.units[0].dataType != 0u) {
                    win_type_id = f.units[0].dataType;
                }
                ctx.vars[f.name] = VarBinding{f.name, win_type_id, false};
            }
            auto& umap = ctx.form_units[f.name];
            for (const auto& u : f.units) {
                if (u.name.empty()) continue;
                const bool scoped = eobjparse::universal::is_form(f);
                if (!scoped) ctx.defined_symbols.insert(u.name);
                std::string tn = resolve_concrete_type_name(req.project, req.sdk, u.dataType);
                VarBinding vb{std::move(tn), u.dataType, false};
                if (!scoped) ctx.vars[u.name] = vb;
                umap[u.name] = std::move(vb);
            }
            for (const auto& m : f.menus) {
                if (m.name.empty()) continue;
                ctx.defined_symbols.insert(m.name);
                std::string tn = resolve_concrete_type_name(req.project, req.sdk, m.dataType);
                VarBinding vb{std::move(tn), m.dataType, false};
                ctx.vars[m.name] = vb;
                umap[m.name] = std::move(vb);
            }
        }
        for (const auto& c : proj.resource.constants) {
            if (c.name.empty()) continue;
            ctx.defined_symbols.insert(c.name);
            using CK = eobjparse::sections::ConstantValue::Kind;
            std::string ct;
            switch (c.decodedValue.kind) {
                case CK::Text:     ct = "文本型"; break;
                case CK::Boolean:  ct = "逻辑型"; break;
                case CK::DateTime: ct = "日期时间型"; break;
                case CK::Binary:   ct = "字节集"; break;
                case CK::UInt64:   ct = "长整数型"; break;
                case CK::Number: {
                    const double v = c.decodedValue.number;
                    if (std::isfinite(v) && std::trunc(v) == v &&
                        v >= -2147483648.0 && v <= 2147483647.0) {
                        ct = "整数型";
                    } else {
                        ct = "双精度小数型";
                    }
                    break;
                }
                default:
                    if (c.kind == edk::ids::ResourceKind::Picture ||
                        c.kind == edk::ids::ResourceKind::Sound) {
                        ct = "字节集";
                    }
                    break;
            }
            if (!ct.empty()) ctx.const_types[c.name] = std::move(ct);
        }

        std::unordered_map<uint32_t, std::string> class_id_to_name;
        for (const auto& a : proj.program.assemblies) {
            if (!a.name.empty()) {
                ctx.defined_symbols.insert(a.name);
                if (a.IsClass()) class_id_to_name[a.id] = a.name;
            }
        }
        for (const auto& h : proj.program.handlers) {
            if (h.name.empty()) continue;
            CallableSig sig;
            sig.display_name = h.name;
            sig.return_type = resolve_concrete_type_name(req.project, req.sdk, h.resultType, &sig.return_array);
            sig.return_type_id = h.resultType;
            for (const auto& p : h.argumentVariables) {
                ParamSig ps;
                ps.is_array = ((p.flags & 0x08u) != 0u) || (p.dimensions > 0u && p.dimensions <= 200u);
                ps.type_name = resolve_concrete_type_name(req.project, req.sdk, p.type, &ps.is_array);
                ps.type_id = p.type;
                sig.params.push_back(std::move(ps));
            }
            if (auto cit = class_id_to_name.find(h.assembly); cit != class_id_to_name.end()) {
                ctx.class_methods[cit->second][h.name] = std::move(sig);
            } else {
                ctx.defined_symbols.insert(h.name);
                ctx.callables[h.name] = std::move(sig);
            }
        }
    }

    LiveSymbolIndex live;
    if (!req.assembly_source_utf8.empty()) {
        LiveSourceParseOptions opts;
        opts.project = req.project;
        opts.live_active_sub = req.sub_name_hint;
        opts.respect_compile_conditions = false;
        opts.include_unnamed_subs = true;
        parse_source_into_live(req.assembly_source_utf8, true, opts, live);
    }

    for (const auto& asm_name : live.assembly_names) {
        if (!asm_name.empty()) ctx.defined_symbols.insert(asm_name);
    }
    const std::string& cur_asm_name = live.active_asm_name;

    for (const auto& g : live.globals) {
        if (g.name.empty()) continue;
        ctx.defined_symbols.insert(g.name);
        const bool arr = !g.array_spec.empty();
        ctx.vars[g.name] = VarBinding{g.type_name, ctx.resolve_type_id_by_name(g.type_name), arr};
    }

    for (const auto& c : live.constants) {
        if (c.name.empty()) continue;
        ctx.defined_symbols.insert(c.name);
        const bool is_media = (c.res_kind == 1u || c.res_kind == 2u);
        std::string ct = is_media ? std::string("字节集") : infer_literal_value_type(c.value);
        if (!ct.empty()) ctx.const_types[c.name] = std::move(ct);
    }

    for (const auto& st : live.structs) {
        if (st.name.empty()) continue;
        ctx.defined_symbols.insert(st.name);
        auto& sd = ctx.structs[st.name];
        for (const auto& m : st.members) {
            if (m.name.empty()) continue;
            const bool arr = !m.array_spec.empty();
            sd.members[m.name] = VarBinding{m.type_name, ctx.resolve_type_id_by_name(m.type_name), arr};
        }
    }

    for (const auto& d : live.dll_cmds) {
        if (d.name.empty()) continue;
        ctx.defined_symbols.insert(d.name);
        CallableSig sig;
        sig.display_name = d.name;
        sig.return_type = d.return_type;
        sig.return_type_id = ctx.resolve_type_id_by_name(d.return_type);
        for (const auto& p : d.params) {
            ParamSig ps;
            ps.type_name = p.type_name;
            ps.type_id = ctx.resolve_type_id_by_name(p.type_name);
            ps.is_array = (p.flags.find("数组") != std::string::npos) ||
                          (p.array_spec.find("数组") != std::string::npos) ||
                          !normalize_live_array_spec(p.array_spec).empty();
            sig.params.push_back(std::move(ps));
        }
        ctx.callables[d.name] = std::move(sig);
    }

    std::vector<const LiveSubDecl*> live_subs;
    live_subs.reserve(live.subs.size());
    for (const auto& s : live.subs) live_subs.push_back(&s);
    for (const auto& cls : live.classes) {
        for (const auto& m : cls.methods) live_subs.push_back(&m);
    }
    if (!live.subs.empty() && !live.classes.empty()) {
        std::stable_sort(live_subs.begin(), live_subs.end(),
                         [](const LiveSubDecl* a, const LiveSubDecl* b) {
                             return a->start_line < b->start_line;
                         });
    }

    for (const LiveSubDecl* sb : live_subs) {
        if (sb->name.empty()) continue;
        ctx.defined_symbols.insert(sb->name);
        CallableSig sig;
        sig.display_name = sb->name;
        sig.return_type = sb->return_type;
        sig.return_type_id = ctx.resolve_type_id_by_name(sb->return_type);
        for (const auto& p : sb->params) {
            const bool arr = (p.flags.find("数组") != std::string::npos);
            sig.params.push_back(ParamSig{p.type_name, ctx.resolve_type_id_by_name(p.type_name), arr});
        }
        ctx.callables[sb->name] = std::move(sig);
    }

    for (const auto& v : live.active_asm_vars) {
        if (v.name.empty()) continue;
        ctx.defined_symbols.insert(v.name);
        const bool arr = !v.array_spec.empty();
        ctx.vars[v.name] = VarBinding{v.type_name, ctx.resolve_type_id_by_name(v.type_name), arr};
    }
    if (req.project && !cur_asm_name.empty()) {
        for (const auto& a : req.project->program.assemblies) {
            if (a.name == cur_asm_name) {
                for (const auto& f : req.project->resource.forms) {
                    if (f.id != a.owner || !eobjparse::universal::is_form(f)) continue;
                    for (const auto& [name, binding] : ctx.form_units[f.name]) {
                        ctx.defined_symbols.insert(name);
                        ctx.vars.try_emplace(name, binding);
                    }
                }
                for (const auto& v : a.variableList) {
                    if (v.name.empty()) continue;
                    ctx.defined_symbols.insert(v.name);
                    if (ctx.vars.find(v.name) == ctx.vars.end()) {
                        bool arr = (v.dimensions > 0u && v.dimensions <= 200u);
                        std::string tn = resolve_concrete_type_name(req.project, req.sdk, v.type, &arr);
                        ctx.vars[v.name] = VarBinding{std::move(tn), v.type, arr};
                    }
                }
                break;
            }
        }
    }

    size_t enclosing_idx = std::string::npos;
    if (!req.sub_name_hint.empty()) {
        for (size_t i = 0; i < live_subs.size(); ++i) {
            if (live_subs[i]->name == req.sub_name_hint) {
                enclosing_idx = i;
                break;
            }
        }
    }
    if (enclosing_idx == std::string::npos && req.statement_row >= 0 && !live_subs.empty()) {
        for (size_t i = 0; i < live_subs.size(); ++i) {
            if (live_subs[i]->start_line <= req.statement_row) {
                enclosing_idx = i;
            }
        }
        if (enclosing_idx == std::string::npos) {
            for (size_t i = 0; i < live_subs.size(); ++i) {
                if (live_subs[i]->start_editor_row <= req.statement_row) {
                    enclosing_idx = i;
                }
            }
        }
    }
    if (enclosing_idx == std::string::npos && live_subs.size() == 1u) {
        enclosing_idx = 0u;
    }

    if (enclosing_idx < live_subs.size()) {
        const LiveSubDecl& sub = *live_subs[enclosing_idx];
        ctx.enclosing_sub_name = sub.name;
        ctx.enclosing_sub_return_type = sub.return_type;
        for (const auto& p : sub.params) {
            const bool arr = (p.flags.find("数组") != std::string::npos);
            ctx.defined_symbols.insert(p.name);
            ctx.vars[p.name] = VarBinding{p.type_name, ctx.resolve_type_id_by_name(p.type_name), arr};
        }
        for (const auto& l : sub.locals) {
            const bool arr = !l.array_spec.empty();
            ctx.defined_symbols.insert(l.name);
            ctx.vars[l.name] = VarBinding{l.type_name, ctx.resolve_type_id_by_name(l.type_name), arr};
        }
    } else if (!req.sub_name_hint.empty() && req.project) {
        for (const auto& h : req.project->program.handlers) {
            if (h.name == req.sub_name_hint) {
                ctx.enclosing_sub_name = h.name;
                ctx.enclosing_sub_return_type = resolve_concrete_type_name(req.project, req.sdk, h.resultType);
                for (const auto& p : h.argumentVariables) {
                    if (p.name.empty()) continue;
                    ctx.defined_symbols.insert(p.name);
                    bool arr = ((p.flags & 0x08u) != 0u) || (p.dimensions > 0u && p.dimensions <= 200u);
                    std::string tn = resolve_concrete_type_name(req.project, req.sdk, p.type, &arr);
                    ctx.vars[p.name] = VarBinding{std::move(tn), p.type, arr};
                }
                for (const auto& l : h.localVariables) {
                    if (l.name.empty()) continue;
                    ctx.defined_symbols.insert(l.name);
                    bool arr = (l.dimensions > 0u && l.dimensions <= 200u);
                    std::string tn = resolve_concrete_type_name(req.project, req.sdk, l.type, &arr);
                    ctx.vars[l.name] = VarBinding{std::move(tn), l.type, arr};
                }
                break;
            }
        }
    }

    return ctx;
}

} // namespace easycore_ide::core::smart_var_detail
