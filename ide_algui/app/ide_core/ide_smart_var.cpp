#include "ide_smart_var.hpp"
#include "ide_live_source_index.hpp"
#include "ide_text_utils.hpp"
#include "ide_universal_symbols.hpp"
#include "edk/abi.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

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
        // Null / All / Statement are NOT concrete declarable variable types
        default:                                     return "";
    }
}

bool is_non_concrete_type_name(std::string_view tn) noexcept {
    return tn.empty() || tn == "无" || tn == "空" || tn == "通用型" || tn == "条件语句型";
}

struct InferredType {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
    std::string reason;

    bool valid() const noexcept { return !is_non_concrete_type_name(type_name); }
};

std::string resolve_concrete_type_name(const eobjparse::Project* proj,
                                       const SdkMetadataIndex* sdk,
                                       uint32_t raw_dt,
                                       bool* out_is_array = nullptr) {
    constexpr uint32_t kArrayMask = 0x20000000u;
    uint32_t dt = raw_dt;
    // Only strip array mask if it isn't a user/system/library mask collision (in EPL high bits:
    // 0x80000000=sys, 0x40000000=user, 0x00010000+=lib; DT_IS_ARY is bit 29 = 0x20000000).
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

struct ParamSig {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
};

struct CallableSig {
    std::string           display_name;
    std::string           return_type;
    uint32_t              return_type_id = 0u;
    bool                  return_array = false;
    std::vector<ParamSig> params;
    bool                  variadic = false;
};

struct VarBinding {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
};

struct StructDef {
    std::unordered_map<std::string, VarBinding> members;
};

struct SmartVarContext {
    const eobjparse::Project* project = nullptr;
    const SdkMetadataIndex*   sdk = nullptr;
    std::string               enclosing_sub_name;
    std::string               enclosing_sub_return_type;

    std::unordered_set<std::string>             defined_symbols;
    std::unordered_map<std::string, VarBinding> vars;
    std::unordered_map<std::string, CallableSig> callables;
    std::unordered_map<std::string, StructDef>  structs;
    std::unordered_map<std::string, std::string> const_types;
    // Form name -> child unit name -> VarBinding
    std::unordered_map<std::string, std::unordered_map<std::string, VarBinding>> form_units;
    // Class name -> method name -> CallableSig
    std::unordered_map<std::string, std::unordered_map<std::string, CallableSig>> class_methods;

    bool is_defined(std::string_view name) const {
        if (defined_symbols.find(std::string(name)) != defined_symbols.end()) return true;
        if (sdk) {
            if (const auto* cmd = sdk->find_command(name, false)) {
                // Only skip exact Chinese command name so common English var names (len/min/max/left/str) remain usable
                if (cmd->name == name) return true;
            }
            if (const auto* tm = sdk->find_type_by_name(name)) {
                if (tm->name == name) return true;
            }
        }
        return false;
    }

    uint32_t resolve_type_id_by_name(std::string_view type_name) const {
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

    InferredType lookup_member_type(const InferredType& base, std::string_view member_name) const {
        InferredType out;
        if (member_name.empty()) return out;

        // 1) Form control lookup: _启动窗口.编辑框1
        if (auto fit = form_units.find(base.type_name); fit != form_units.end()) {
            if (auto uit = fit->second.find(std::string(member_name)); uit != fit->second.end()) {
                out.type_name = uit->second.type_name;
                out.type_id = uit->second.type_id;
                out.is_array = uit->second.is_array;
                return out;
            }
        }

        // 2) User struct member lookup
        if (auto sit = structs.find(base.type_name); sit != structs.end()) {
            if (auto mit = sit->second.members.find(std::string(member_name)); mit != sit->second.members.end()) {
                out.type_name = mit->second.type_name;
                out.type_id = mit->second.type_id;
                out.is_array = mit->second.is_array;
                return out;
            }
        }

        // 3) SDK component UNIT_PROPERTY / LIB_DATA_TYPE_ELEMENT lookup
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

        // 4) Common built-in window unit property fallback (when form/SDK metadata is unavailable)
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

    void fill_callable_from_sdk_cmd(const SdkCommandMeta& cmd,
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
            // Only genuinely array-only arg flags mark inferred_array = true.
            // Never mark array for ReceiveAllType / ReceiveVarOrArray / ReceiveVarOrOther.
            ps.is_array = edk::abi::HasFlag(st, edk::abi::ArgState::ReceiveVarArray) ||
                          edk::abi::HasFlag(st, edk::abi::ArgState::ReceiveArrayData);
            ps.type_name = resolve_concrete_type_name(project, sdk, a.type, &ps.is_array);
            ps.type_id = a.type;
            out.params.push_back(std::move(ps));
        }
    }

    bool lookup_callable(std::string_view name, CallableSig& out) const {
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

    bool lookup_method(const InferredType& owner, std::string_view method_name, CallableSig& out) const {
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

    std::string lookup_const_type(std::string_view name) const {
        if (auto it = const_types.find(std::string(name)); it != const_types.end()) {
            return it->second;
        }
        // Support enum constants like #颜色.红色 or #窗口.居中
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
};

SmartVarContext build_context(const SmartVarRequest& req) {
    SmartVarContext ctx;
    ctx.project = req.project;
    ctx.sdk = req.sdk;

    // 1) Collect project-wide metadata first (live assembly source overrides/supplements below)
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

        // Index assemblies (classes + ordinary) & handlers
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

    // 2) Parse live assembly_source_utf8 via shared live declaration index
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

    // Register all live subs as callables & defined symbols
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

    // Register assembly variables (shadow globals)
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

    // Pick enclosing subprogram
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
        // Match against source line index first; fall back to compact editor row index if needed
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
        // Fallback: enclosing sub exists in project model even if assembly_source_utf8 was empty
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

//  Single-Statement Lexer & Recursive-Descent Expression AST

bool is_epl_keyword(std::string_view w) noexcept {
    static constexpr std::string_view kKeywords[] = {
        "真", "假", "且", "或", "非", "空",
        "返回", "结束", "跳出循环", "到循环尾", "异步", "等待",
        "如果", "如果真", "如果结束", "如果真结束", "否则",
        "判断", "判断开始", "判断结束", "默认",
        "条件判断", "条件判断开始", "条件判断结束", "条件默认",
        "计次循环首", "计次循环尾", "判断循环首", "判断循环尾",
        "循环判断首", "循环判断尾", "变量循环首", "变量循环尾",
        "尝试", "出错", "尝试结束", "并发", "并行",
        "本对象", "父对象",
    };
    for (std::string_view kw : kKeywords) {
        if (w == kw) return true;
    }
    return false;
}

bool is_ascii_ident_start(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ascii_ident_cont(unsigned char c) noexcept {
    return is_ascii_ident_start(c) || (c >= '0' && c <= '9');
}

bool is_punct_2b(std::string_view bi) noexcept {
    return bi == "×" || bi == "÷";
}

bool is_fullwidth_punct_3b(std::string_view tri) noexcept {
    return tri == "（" || tri == "）" || tri == "，" || tri == "＝" ||
           tri == "≠" || tri == "＜" || tri == "＞" || tri == "≤" ||
           tri == "≥" || tri == "≈" || tri == "＋" || tri == "－" ||
           tri == "＊" || tri == "／" || tri == "＼" || tri == "％" || tri == "［" ||
           tri == "］" || tri == "【" || tri == "】" || tri == "｛" ||
           tri == "｝" || tri == "“" || tri == "”" || tri == "‘" ||
           tri == "’" || tri == "　" || tri == "．" || tri == "。" ||
           tri == "、" || tri == "；" || tri == "：";
}

enum class TokKind : uint8_t {
    Eof = 0,
    Ident,
    StringLit,
    IntLit,
    FloatLit,
    BoolLit,
    DateTimeLit,
    ConstRef,     // #常量 (text without '#')
    SubPtrRef,    // &子程序 (text without '&')
    LParen,       // ( / （
    RParen,       // ) / ）
    LBracket,     // [ / ［ / 【
    RBracket,     // ] / ］ / 】
    LBrace,       // { / ｛
    RBrace,       // } / ｝
    Comma,        // , / ，
    Dot,          // . / ．
    Eq,           // ＝ / = / ==
    Cmp,          // ≠ / != / <> / ＞ / > / ＜ / < / ≥ / >= / ≤ / <= / ≈ / ?=
    Plus,         // ＋ / +
    Minus,        // － / -
    Mul,          // × / * / ÷ / / / ＼ / \ / ％ / %
    And,          // 且
    Or,           // 或
    Not,          // 非
};

struct Token {
    TokKind     kind = TokKind::Eof;
    std::string text;
};

bool token_can_end_expr(TokKind k) noexcept {
    return k == TokKind::Ident || k == TokKind::RParen || k == TokKind::RBracket;
}

std::vector<Token> lex_statement(std::string_view s) {
    std::vector<Token> out;
    size_t i = 0;
    const size_t n = s.size();

    auto prev_kind = [&]() -> TokKind {
        return out.empty() ? TokKind::Eof : out.back().kind;
    };

    auto scan_ident = [&](size_t start) -> size_t {
        size_t j = start;
        while (j < n) {
            const unsigned char ch = static_cast<unsigned char>(s[j]);
            if (ch < 0x80u) {
                if (!is_ascii_ident_cont(ch)) break;
                ++j;
            } else {
                const size_t clen = utf8_next_cp(s, j) - j;
                if (clen == 2 && is_punct_2b(s.substr(j, 2))) break;
                if (clen == 3 && is_fullwidth_punct_3b(s.substr(j, 3))) break;
                j += clen;
            }
        }
        return j;
    };

    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        // Whitespace
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
        if (i + 3 <= n && s.substr(i, 3) == "\xE3\x80\x80") { i += 3; continue; }

        // Comments: ' / // / ‘ / ’
        if (c == '\'' || (c == '/' && i + 1 < n && s[i + 1] == '/')) break;
        if (i + 3 <= n && (s.substr(i, 3) == "‘" || s.substr(i, 3) == "’")) break;

        // ASCII string literal "..."
        if (c == '"') {
            const size_t start = i++;
            while (i < n && s[i] != '"') ++i;
            if (i < n) ++i;
            out.push_back(Token{TokKind::StringLit, std::string(s.substr(start, i - start))});
            continue;
        }
        // Chinese string literal “...” (nested)
        if (i + 3 <= n && s.substr(i, 3) == "“") {
            const size_t start = i;
            int depth = 1;
            i += 3;
            while (i < n && depth > 0) {
                if (i + 3 <= n && s.substr(i, 3) == "“") { ++depth; i += 3; }
                else if (i + 3 <= n && s.substr(i, 3) == "”") { --depth; i += 3; }
                else { ++i; }
            }
            out.push_back(Token{TokKind::StringLit, std::string(s.substr(start, i - start))});
            continue;
        }

        // DateTime literal [...] when NOT postfix subscript after expr
        if (c == '[' && !token_can_end_expr(prev_kind())) {
            const size_t start = i++;
            while (i < n && s[i] != ']') ++i;
            if (i < n) ++i;
            out.push_back(Token{TokKind::DateTimeLit, std::string(s.substr(start, i - start))});
            continue;
        }

        // Constant reference #名称 or #枚举.成员
        if (c == '#') {
            ++i;
            while (i < n && (s[i] == ' ' || s[i] == '\t')) ++i;
            const size_t id_start = i;
            i = scan_ident(i);
            if (i < n && (s[i] == '.' || (i + 3 <= n && s.substr(i, 3) == "．"))) {
                const size_t dot_len = (s[i] == '.') ? 1u : 3u;
                const size_t after_dot = i + dot_len;
                const size_t member_end = scan_ident(after_dot);
                if (member_end > after_dot) {
                    std::string full(s.substr(id_start, i - id_start));
                    full.push_back('.');
                    full.append(s.substr(after_dot, member_end - after_dot));
                    i = member_end;
                    out.push_back(Token{TokKind::ConstRef, std::move(full)});
                    continue;
                }
            }
            out.push_back(Token{TokKind::ConstRef, std::string(s.substr(id_start, i - id_start))});
            continue;
        }

        // Logical AND '&&' vs Subprogram pointer '&名称'
        if (c == '&') {
            if (i + 1 < n && s[i + 1] == '&') {
                out.push_back(Token{TokKind::And, "&&"});
                i += 2;
                continue;
            }
            ++i;
            while (i < n && (s[i] == ' ' || s[i] == '\t')) ++i;
            const size_t id_start = i;
            i = scan_ident(i);
            out.push_back(Token{TokKind::SubPtrRef, std::string(s.substr(id_start, i - id_start))});
            continue;
        }

        // Number literal: decimal (with '_' separators, optional .frac and e/E exponent) or 0x/0X hex
        if (c >= '0' && c <= '9') {
            const size_t start = i;
            auto is_dec = [](unsigned char ch) noexcept { return ch >= '0' && ch <= '9'; };
            auto is_hex = [](unsigned char ch) noexcept {
                return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
            };
            auto scan_digits = [&](bool hex) {
                const size_t begin = i;
                auto is_d = [&](unsigned char ch) noexcept { return hex ? is_hex(ch) : is_dec(ch); };
                while (i < n) {
                    const unsigned char ch = static_cast<unsigned char>(s[i]);
                    if (is_d(ch)) {
                        ++i;
                    } else if (ch == '_' && i > begin && i + 1 < n && is_d(static_cast<unsigned char>(s[i + 1]))) {
                        ++i;
                    } else {
                        break;
                    }
                }
            };
            bool has_dot_or_exp = false;
            if (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X') &&
                i + 2 < n && is_hex(static_cast<unsigned char>(s[i + 2]))) {
                i += 2;
                scan_digits(true);
            } else if (c == '0' && i + 1 < n && (s[i + 1] == 'b' || s[i + 1] == 'B') &&
                       i + 2 < n && (s[i + 2] == '0' || s[i + 2] == '1')) {
                i += 2;
                while (i < n && (s[i] == '0' || s[i] == '1' || s[i] == '_')) ++i;
            } else {
                scan_digits(false);
                if (i + 1 < n && s[i] == '.' && is_dec(static_cast<unsigned char>(s[i + 1]))) {
                    has_dot_or_exp = true;
                    ++i;
                    scan_digits(false);
                }
                if (i < n && (s[i] == 'e' || s[i] == 'E')) {
                    size_t j = i + 1;
                    if (j < n && (s[j] == '+' || s[j] == '-')) ++j;
                    if (j < n && is_dec(static_cast<unsigned char>(s[j]))) {
                        has_dot_or_exp = true;
                        i = j;
                        scan_digits(false);
                    }
                }
            }
            std::string lit(s.substr(start, i - start));
            std::erase(lit, '_');
            out.push_back(Token{has_dot_or_exp ? TokKind::FloatLit : TokKind::IntLit, std::move(lit)});
            continue;
        }

        // 2-byte UTF-8 operators: × (C3 97) / ÷ (C3 B7)
        if (i + 2 <= n) {
            const std::string_view bi = s.substr(i, 2);
            if (is_punct_2b(bi)) {
                out.push_back(Token{TokKind::Mul, std::string(bi)});
                i += 2;
                continue;
            }
        }

        // 3-byte fullwidth punctuation / operators
        if (i + 3 <= n) {
            const std::string_view tri = s.substr(i, 3);
            if (tri == "（") { out.push_back(Token{TokKind::LParen, "("}); i += 3; continue; }
            if (tri == "）") { out.push_back(Token{TokKind::RParen, ")"}); i += 3; continue; }
            if (tri == "［" || tri == "【") { out.push_back(Token{TokKind::LBracket, "["}); i += 3; continue; }
            if (tri == "］" || tri == "】") { out.push_back(Token{TokKind::RBracket, "]"}); i += 3; continue; }
            if (tri == "｛") { out.push_back(Token{TokKind::LBrace, "{"}); i += 3; continue; }
            if (tri == "｝") { out.push_back(Token{TokKind::RBrace, "}"}); i += 3; continue; }
            if (tri == "，") { out.push_back(Token{TokKind::Comma, ","}); i += 3; continue; }
            if (tri == "．") { out.push_back(Token{TokKind::Dot, "."}); i += 3; continue; }
            if (tri == "＝") { out.push_back(Token{TokKind::Eq, "＝"}); i += 3; continue; }
            if (tri == "≠" || tri == "＞" || tri == "＜" || tri == "≥" || tri == "≤" || tri == "≈") {
                out.push_back(Token{TokKind::Cmp, std::string(tri)});
                i += 3;
                continue;
            }
            if (tri == "＋") { out.push_back(Token{TokKind::Plus, "＋"}); i += 3; continue; }
            if (tri == "－") { out.push_back(Token{TokKind::Minus, "－"}); i += 3; continue; }
            if (tri == "＊") { out.push_back(Token{TokKind::Mul, "*"}); i += 3; continue; }
            if (tri == "／") { out.push_back(Token{TokKind::Mul, "/"}); i += 3; continue; }
            if (tri == "＼" || tri == "％") {
                out.push_back(Token{TokKind::Mul, std::string(tri)});
                i += 3;
                continue;
            }
            if (is_fullwidth_punct_3b(tri)) { i += 3; continue; }
        }

        // ASCII 2-char operators
        if (i + 1 < n) {
            const std::string_view two = s.substr(i, 2);
            if (two == "+=" || two == "-=" || two == "*=" || two == "/=" || two == "\\=" || two == "%=") {
                out.push_back(Token{TokKind::Eq, "="});
                i += 2;
                continue;
            }
            if (two == "++" || two == "--") {
                if (!out.empty()) {
                    out.push_back(Token{TokKind::Eq, "="});
                    out.push_back(Token{TokKind::IntLit, "1"});
                }
                i += 2;
                continue;
            }
            if (two == "==") { out.push_back(Token{TokKind::Eq, "=="}); i += 2; continue; }
            if (two == "||") { out.push_back(Token{TokKind::Or, "||"}); i += 2; continue; }
            if (two == "!=" || two == "<>" || two == ">=" || two == "<=" || two == "?=") {
                out.push_back(Token{TokKind::Cmp, std::string(two)});
                i += 2;
                continue;
            }
        }

        // ASCII 1-char punctuation / operators
        if (c == '(') { out.push_back(Token{TokKind::LParen, "("}); ++i; continue; }
        if (c == ')') { out.push_back(Token{TokKind::RParen, ")"}); ++i; continue; }
        if (c == '[') { out.push_back(Token{TokKind::LBracket, "["}); ++i; continue; }
        if (c == ']') { out.push_back(Token{TokKind::RBracket, "]"}); ++i; continue; }
        if (c == '{') { out.push_back(Token{TokKind::LBrace, "{"}); ++i; continue; }
        if (c == '}') { out.push_back(Token{TokKind::RBrace, "}"}); ++i; continue; }
        if (c == ',') { out.push_back(Token{TokKind::Comma, ","}); ++i; continue; }
        if (c == '.') { out.push_back(Token{TokKind::Dot, "."}); ++i; continue; }
        if (c == '=') { out.push_back(Token{TokKind::Eq, "="}); ++i; continue; }
        if (c == '<' || c == '>') { out.push_back(Token{TokKind::Cmp, std::string(1, static_cast<char>(c))}); ++i; continue; }
        if (c == '+') { out.push_back(Token{TokKind::Plus, "+"}); ++i; continue; }
        if (c == '-') { out.push_back(Token{TokKind::Minus, "-"}); ++i; continue; }
        if (c == '*' || c == '/' || c == '\\' || c == '%') {
            out.push_back(Token{TokKind::Mul, std::string(1, static_cast<char>(c))});
            ++i;
            continue;
        }

        // Identifier (ASCII or UTF-8 non-punct)
        if (is_ascii_ident_start(c) || c >= 0x80u) {
            const size_t start = i;
            i = scan_ident(i);
            if (i > start) {
                std::string word(s.substr(start, i - start));
                if (word == "真" || word == "假") {
                    out.push_back(Token{TokKind::BoolLit, std::move(word)});
                } else if (word == "且") {
                    out.push_back(Token{TokKind::And, std::move(word)});
                } else if (word == "或") {
                    out.push_back(Token{TokKind::Or, std::move(word)});
                } else if (word == "非") {
                    out.push_back(Token{TokKind::Not, std::move(word)});
                } else {
                    out.push_back(Token{TokKind::Ident, std::move(word)});
                }
                continue;
            }
        }

        ++i;
    }

    out.push_back(Token{TokKind::Eof, {}});
    return out;
}

enum class ExprKind : uint8_t {
    Empty = 0,
    Ident,
    StringLit,
    IntLit,
    FloatLit,
    BoolLit,
    DateTimeLit,
    BinLit,       // { a, b, ... }
    ConstRef,
    SubPtrRef,
    Member,       // base.name
    Index,        // base[idx...]
    Call,         // callee(args...) — callee may be Ident or Member
    Unary,        // -x / +x / 非 x
    Binary,       // lhs op rhs (Eq/Cmp/Plus/Minus/Mul/And/Or)
    Assign,       // top-level lhs ＝ rhs
};

struct Expr {
    ExprKind                           kind = ExprKind::Empty;
    std::string                        text;   // identifier / member name / operator / const name
    std::unique_ptr<Expr>              left;   // base / lhs / callee / unary operand
    std::unique_ptr<Expr>              right;  // rhs
    std::vector<std::unique_ptr<Expr>> args;   // call args / index subscripts / bin-lit items
};

class ExprParser {
public:
    explicit ExprParser(const std::vector<Token>& toks) : toks_(toks) {}

    std::unique_ptr<Expr> parse_statement() {
        // Optional leading "异步" modifier
        if (peek().kind == TokKind::Ident && peek().text == "异步") {
            advance();
        }
        if (peek().kind == TokKind::Eof) return nullptr;

        // Check for top-level assignment '=' / '＝' at paren/bracket/brace depth 0
        const size_t eq_pos = find_top_level_eq();
        if (eq_pos != std::string::npos) {
            auto lhs = parse_expr_until(eq_pos);
            pos_ = eq_pos + 1;
            auto rhs = parse_or();
            auto node = std::make_unique<Expr>();
            node->kind = ExprKind::Assign;
            node->text = "＝";
            node->left = std::move(lhs);
            node->right = std::move(rhs);
            return node;
        }
        return parse_or();
    }

private:
    const std::vector<Token>& toks_;
    size_t                    pos_ = 0;
    size_t                    limit_ = std::string::npos;

    const Token& peek() const noexcept {
        if (pos_ >= toks_.size() || (limit_ != std::string::npos && pos_ >= limit_)) {
            static const Token kEof{TokKind::Eof, {}};
            return kEof;
        }
        return toks_[pos_];
    }

    const Token& advance() noexcept {
        const Token& t = peek();
        if (t.kind != TokKind::Eof) ++pos_;
        return t;
    }

    size_t find_top_level_eq() const noexcept {
        int paren = 0;
        int bracket = 0;
        int brace = 0;
        for (size_t i = pos_; i < toks_.size(); ++i) {
            const TokKind k = toks_[i].kind;
            if (k == TokKind::Eof) break;
            if (k == TokKind::LParen) ++paren;
            else if (k == TokKind::RParen && paren > 0) --paren;
            else if (k == TokKind::LBracket) ++bracket;
            else if (k == TokKind::RBracket && bracket > 0) --bracket;
            else if (k == TokKind::LBrace) ++brace;
            else if (k == TokKind::RBrace && brace > 0) --brace;
            else if (k == TokKind::Eq && paren == 0 && bracket == 0 && brace == 0 && i > pos_) {
                return i;
            }
        }
        return std::string::npos;
    }

    std::unique_ptr<Expr> parse_expr_until(size_t end_idx) {
        const size_t saved = limit_;
        limit_ = end_idx;
        auto e = parse_or();
        limit_ = saved;
        return e;
    }

    std::unique_ptr<Expr> parse_or() {
        auto lhs = parse_and();
        while (peek().kind == TokKind::Or) {
            std::string op = advance().text;
            auto rhs = parse_and();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_and() {
        auto lhs = parse_compare();
        while (peek().kind == TokKind::And) {
            std::string op = advance().text;
            auto rhs = parse_compare();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_compare() {
        auto lhs = parse_additive();
        while (peek().kind == TokKind::Eq || peek().kind == TokKind::Cmp) {
            std::string op = advance().text;
            auto rhs = parse_additive();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_additive() {
        auto lhs = parse_multiplicative();
        while (peek().kind == TokKind::Plus || peek().kind == TokKind::Minus) {
            std::string op = advance().text;
            auto rhs = parse_multiplicative();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_multiplicative() {
        auto lhs = parse_unary();
        while (peek().kind == TokKind::Mul) {
            std::string op = advance().text;
            auto rhs = parse_unary();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_unary() {
        if (peek().kind == TokKind::Minus || peek().kind == TokKind::Plus || peek().kind == TokKind::Not) {
            std::string op = advance().text;
            auto operand = parse_unary();
            auto node = std::make_unique<Expr>();
            node->kind = ExprKind::Unary;
            node->text = std::move(op);
            node->left = std::move(operand);
            return node;
        }
        return parse_postfix();
    }

    std::unique_ptr<Expr> parse_postfix() {
        auto base = parse_primary();
        if (!base) return nullptr;
        for (;;) {
            if (peek().kind == TokKind::Dot) {
                advance();
                if (peek().kind == TokKind::Ident) {
                    auto mem = std::make_unique<Expr>();
                    mem->kind = ExprKind::Member;
                    mem->text = advance().text;
                    mem->left = std::move(base);
                    base = std::move(mem);
                } else {
                    break;
                }
            } else if (peek().kind == TokKind::LParen) {
                advance();
                auto call = std::make_unique<Expr>();
                call->kind = ExprKind::Call;
                call->left = std::move(base);
                if (peek().kind != TokKind::RParen && peek().kind != TokKind::Eof) {
                    for (;;) {
                        if (peek().kind == TokKind::Comma) {
                            auto emp = std::make_unique<Expr>();
                            emp->kind = ExprKind::Empty;
                            call->args.push_back(std::move(emp));
                            advance();
                            if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) {
                                auto tail = std::make_unique<Expr>();
                                tail->kind = ExprKind::Empty;
                                call->args.push_back(std::move(tail));
                                break;
                            }
                            continue;
                        }
                        if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) break;
                        auto arg = parse_or();
                        if (!arg) {
                            arg = std::make_unique<Expr>();
                            arg->kind = ExprKind::Empty;
                        }
                        call->args.push_back(std::move(arg));
                        if (peek().kind == TokKind::Comma) {
                            advance();
                            if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) {
                                auto tail = std::make_unique<Expr>();
                                tail->kind = ExprKind::Empty;
                                call->args.push_back(std::move(tail));
                                break;
                            }
                        } else {
                            break;
                        }
                    }
                }
                if (peek().kind == TokKind::RParen) advance();
                base = std::move(call);
            } else if (peek().kind == TokKind::LBracket) {
                advance();
                auto idx = std::make_unique<Expr>();
                idx->kind = ExprKind::Index;
                idx->left = std::move(base);
                while (peek().kind != TokKind::RBracket && peek().kind != TokKind::Eof) {
                    auto sub = parse_or();
                    if (sub) idx->args.push_back(std::move(sub));
                    if (peek().kind == TokKind::Comma) advance();
                    else break;
                }
                if (peek().kind == TokKind::RBracket) advance();
                base = std::move(idx);
            } else {
                break;
            }
        }
        return base;
    }

    std::unique_ptr<Expr> parse_primary() {
        const Token& t = peek();
        switch (t.kind) {
            case TokKind::Ident: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::Ident;
                node->text = advance().text;
                return node;
            }
            case TokKind::StringLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::StringLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::IntLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::IntLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::FloatLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::FloatLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::BoolLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::BoolLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::DateTimeLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::DateTimeLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::ConstRef: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::ConstRef;
                node->text = advance().text;
                return node;
            }
            case TokKind::SubPtrRef: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::SubPtrRef;
                node->text = advance().text;
                return node;
            }
            case TokKind::LParen: {
                advance();
                auto inner = parse_or();
                if (peek().kind == TokKind::RParen) advance();
                return inner;
            }
            case TokKind::LBrace: {
                advance();
                auto bin = std::make_unique<Expr>();
                bin->kind = ExprKind::BinLit;
                while (peek().kind != TokKind::RBrace && peek().kind != TokKind::Eof) {
                    auto elem = parse_or();
                    if (elem) bin->args.push_back(std::move(elem));
                    if (peek().kind == TokKind::Comma) advance();
                    else break;
                }
                if (peek().kind == TokKind::RBrace) advance();
                return bin;
            }
            default:
                return nullptr;
        }
    }
};

//  Prefix-to-Scope Routing & Inference Walker

void split_prefix_list(std::string_view raw, std::vector<std::string>& out) {
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t next = raw.size();
        size_t sep_len = 1;
        for (size_t i = pos; i < raw.size(); ++i) {
            if (raw[i] == ',' || raw[i] == ';') {
                next = i;
                sep_len = 1;
                break;
            }
            if (i + 3 <= raw.size()) {
                const std::string_view tri = raw.substr(i, 3);
                if (tri == "，" || tri == "；") {
                    next = i;
                    sep_len = 3;
                    break;
                }
            }
        }
        const std::string_view tok = trim_easy_ws_sv(raw.substr(pos, next - pos));
        if (!tok.empty()) out.emplace_back(tok);
        pos = (next < raw.size()) ? (next + sep_len) : raw.size();
    }
}

void apply_prefix_scope_routing(const IdeGeneralSettings* settings, SmartVarCandidate& cand) {
    const bool enabled = (settings == nullptr) ? true : settings->smart_var_prefix_routing;
    if (!enabled) {
        cand.default_scope = SmartVarScope::Local;
        cand.matched_prefix.clear();
        return;
    }
    const std::string_view global_raw = (settings != nullptr)
        ? std::string_view(settings->smart_var_global_prefixes)
        : std::string_view("全_,g_");
    const std::string_view asm_raw = (settings != nullptr)
        ? std::string_view(settings->smart_var_asm_prefixes)
        : std::string_view("集_,程序集_,m_,c_");

    std::vector<std::string> global_pfxs;
    std::vector<std::string> asm_pfxs;
    split_prefix_list(global_raw, global_pfxs);
    split_prefix_list(asm_raw, asm_pfxs);

    SmartVarScope best_scope = SmartVarScope::Local;
    std::string best_pfx;

    auto try_list = [&](const std::vector<std::string>& list, SmartVarScope scope) {
        for (const auto& pfx : list) {
            if (pfx.empty() || cand.name.size() <= pfx.size()) continue;
            if (cand.name.starts_with(pfx) && pfx.size() > best_pfx.size()) {
                best_pfx = pfx;
                best_scope = scope;
            }
        }
    };
    try_list(global_pfxs, SmartVarScope::Global);
    try_list(asm_pfxs, SmartVarScope::Assembly);

    cand.default_scope = best_scope;
    cand.matched_prefix = std::move(best_pfx);
}

class SmartVarAnalyzer {
public:
    SmartVarAnalyzer(const SmartVarContext& ctx, const IdeGeneralSettings* settings)
        : ctx_(ctx), settings_(settings) {}

    std::vector<SmartVarCandidate> run(const Expr* root) {
        if (root) {
            walk(root, {}, false);
        }
        for (auto& c : results_) {
            if (is_non_concrete_type_name(c.inferred_type)) {
                c.inferred_type = "整数型";
                c.has_inference = false;
                c.reason.clear();
            }
            apply_prefix_scope_routing(settings_, c);
        }
        return std::move(results_);
    }

private:
    const SmartVarContext&                  ctx_;
    const IdeGeneralSettings*               settings_ = nullptr;
    std::vector<SmartVarCandidate>          results_;
    std::unordered_map<std::string, size_t> index_by_name_;

    bool is_undefined_ident(std::string_view name) const {
        if (name.empty() || is_epl_keyword(name)) return false;
        return !ctx_.is_defined(name);
    }

    SmartVarCandidate& ensure_candidate(const std::string& name) {
        if (auto it = index_by_name_.find(name); it != index_by_name_.end()) {
            return results_[it->second];
        }
        SmartVarCandidate c;
        c.name = name;
        c.inferred_type = "整数型";
        c.inferred_array = false;
        c.has_inference = false;
        const size_t idx = results_.size();
        results_.push_back(std::move(c));
        index_by_name_[name] = idx;
        return results_[idx];
    }

    void record_undefined(const std::string& name, const InferredType& hint, bool force_array) {
        if (!is_undefined_ident(name)) return;
        auto& c = ensure_candidate(name);
        if (force_array || hint.is_array) {
            c.inferred_array = true;
        }
        if (!c.has_inference && hint.valid()) {
            c.inferred_type = hint.type_name;
            c.has_inference = true;
            c.reason = hint.reason;
        }
    }

    static bool is_compare_op(std::string_view op) noexcept {
        return op == "＝" || op == "=" || op == "==" ||
               op == "≠" || op == "!=" || op == "<>" ||
               op == "＞" || op == ">" || op == "＜" || op == "<" ||
               op == "≥" || op == ">=" || op == "≤" || op == "<=" ||
               op == "≈" || op == "?=";
    }

    static bool is_plus_op(std::string_view op) noexcept {
        return op == "＋" || op == "+";
    }

    static bool is_arith_op(std::string_view op) noexcept {
        return op == "－" || op == "-" || op == "×" || op == "*" ||
               op == "÷" || op == "/" || op == "＼" || op == "\\" ||
               op == "％" || op == "%";
    }

    static bool is_logic_op(std::string_view op) noexcept {
        return op == "且" || op == "或" || op == "&&" || op == "||";
    }

    // Extract target undefined variable if `e` is `x` or `x[idx...]`
    static bool extract_var_target(const Expr* e, std::string& out_name, bool& out_indexed) {
        if (!e) return false;
        if (e->kind == ExprKind::Ident) {
            out_name = e->text;
            out_indexed = false;
            return true;
        }
        if (e->kind == ExprKind::Index && e->left && e->left->kind == ExprKind::Ident) {
            out_name = e->left->text;
            out_indexed = true;
            return true;
        }
        return false;
    }

    InferredType eval_type(const Expr* e) const {
        InferredType out;
        if (!e) return out;
        switch (e->kind) {
            case ExprKind::StringLit:
                out.type_name = "文本型";
                return out;
            case ExprKind::IntLit:
                out.type_name = "整数型";
                return out;
            case ExprKind::FloatLit:
                out.type_name = "双精度小数型";
                return out;
            case ExprKind::BoolLit:
                out.type_name = "逻辑型";
                return out;
            case ExprKind::DateTimeLit:
                out.type_name = "日期时间型";
                return out;
            case ExprKind::BinLit:
                out.type_name = "字节集";
                return out;
            case ExprKind::SubPtrRef:
                out.type_name = "子程序指针";
                return out;
            case ExprKind::ConstRef:
                out.type_name = ctx_.lookup_const_type(e->text);
                return out;
            case ExprKind::Ident: {
                if (auto vit = ctx_.vars.find(e->text); vit != ctx_.vars.end()) {
                    out.type_name = vit->second.type_name;
                    out.type_id = vit->second.type_id;
                    out.is_array = vit->second.is_array;
                    return out;
                }
                if (auto cit = index_by_name_.find(e->text); cit != index_by_name_.end()) {
                    const auto& prev = results_[cit->second];
                    if (prev.has_inference) {
                        out.type_name = prev.inferred_type;
                        out.type_id = ctx_.resolve_type_id_by_name(prev.inferred_type);
                        out.is_array = prev.inferred_array;
                    }
                }
                return out;
            }
            case ExprKind::Index: {
                InferredType base = eval_type(e->left.get());
                base.is_array = false; // arr[i] yields scalar element type
                return base;
            }
            case ExprKind::Member: {
                InferredType base = eval_type(e->left.get());
                return ctx_.lookup_member_type(base, e->text);
            }
            case ExprKind::Call: {
                if (!e->left) return out;
                CallableSig sig;
                if (e->left->kind == ExprKind::Ident) {
                    if (ctx_.lookup_callable(e->left->text, sig)) {
                        out.type_name = sig.return_type;
                        out.type_id = sig.return_type_id;
                        out.is_array = sig.return_array;
                    }
                } else if (e->left->kind == ExprKind::Member) {
                    const InferredType owner = eval_type(e->left->left.get());
                    if (ctx_.lookup_method(owner, e->left->text, sig)) {
                        out.type_name = sig.return_type;
                        out.type_id = sig.return_type_id;
                        out.is_array = sig.return_array;
                    }
                }
                return out;
            }
            case ExprKind::Unary: {
                if (e->text == "非") {
                    out.type_name = "逻辑型";
                    return out;
                }
                return eval_type(e->left.get());
            }
            case ExprKind::Binary: {
                if (is_compare_op(e->text) || is_logic_op(e->text)) {
                    out.type_name = "逻辑型";
                    return out;
                }
                if (is_plus_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    if (lt.valid()) return lt;
                    return eval_type(e->right.get());
                }
                if (is_arith_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    InferredType rt = eval_type(e->right.get());
                    if (e->text == "/" || e->text == "÷" ||
                        lt.type_name == "双精度小数型" || rt.type_name == "双精度小数型" ||
                        lt.type_name == "小数型" || rt.type_name == "小数型") {
                        out.type_name = "双精度小数型";
                    } else if (lt.valid()) {
                        return lt;
                    } else if (rt.valid()) {
                        return rt;
                    } else {
                        out.type_name = "整数型";
                    }
                    return out;
                }
                return out;
            }
            default:
                return out;
        }
    }

    static void flatten_plus(const Expr* e, std::vector<const Expr*>& terms) {
        if (!e) return;
        if (e->kind == ExprKind::Binary && is_plus_op(e->text)) {
            flatten_plus(e->left.get(), terms);
            flatten_plus(e->right.get(), terms);
        } else {
            terms.push_back(e);
        }
    }

    void walk(const Expr* e, const InferredType& expected, bool expected_is_index_base) {
        if (!e) return;
        switch (e->kind) {
            case ExprKind::Empty:
            case ExprKind::StringLit:
            case ExprKind::IntLit:
            case ExprKind::FloatLit:
            case ExprKind::BoolLit:
            case ExprKind::DateTimeLit:
            case ExprKind::ConstRef:
            case ExprKind::SubPtrRef:
                return;

            case ExprKind::BinLit: {
                InferredType byte_hint;
                byte_hint.type_name = "字节型";
                byte_hint.reason = "由字节集字面量推导";
                for (const auto& elem : e->args) {
                    walk(elem.get(), byte_hint, false);
                }
                return;
            }

            case ExprKind::Ident: {
                record_undefined(e->text, expected, expected_is_index_base);
                return;
            }

            case ExprKind::Member: {
                // Only the root receiver may be a variable; member name right after '.' is never an undefined variable.
                walk(e->left.get(), {}, false);
                return;
            }

            case ExprKind::Index: {
                // Base of x[i] is an array whose element type matches `expected`
                InferredType elem_hint = expected;
                elem_hint.is_array = true;
                walk(e->left.get(), elem_hint, true);
                InferredType idx_hint;
                idx_hint.type_name = "整数型";
                idx_hint.reason = "由数组下标推导";
                for (const auto& sub : e->args) {
                    walk(sub.get(), idx_hint, false);
                }
                return;
            }

            case ExprKind::Unary: {
                if (e->text == "非") {
                    InferredType lh;
                    lh.type_name = "逻辑型";
                    lh.reason = "由逻辑运算推导";
                    walk(e->left.get(), lh, false);
                } else {
                    walk(e->left.get(), expected, false);
                }
                return;
            }

            case ExprKind::Assign: {
                std::string lhs_var, rhs_var;
                bool lhs_indexed = false, rhs_indexed = false;
                const bool lhs_is_var = extract_var_target(e->left.get(), lhs_var, lhs_indexed) &&
                                        is_undefined_ident(lhs_var);
                const bool rhs_is_var = extract_var_target(e->right.get(), rhs_var, rhs_indexed) &&
                                        is_undefined_ident(rhs_var);

                InferredType rhs_type = eval_type(e->right.get());
                InferredType lhs_type = eval_type(e->left.get());

                if (lhs_is_var) {
                    InferredType hint = rhs_type;
                    if (lhs_indexed) hint.is_array = true;
                    if (hint.valid()) hint.reason = "由赋值右值推导";
                    walk(e->left.get(), hint, lhs_indexed);
                } else {
                    walk(e->left.get(), {}, false);
                }

                if (rhs_is_var) {
                    InferredType hint = lhs_type;
                    if (rhs_indexed) hint.is_array = true;
                    if (hint.valid()) hint.reason = "由赋值左值推导";
                    walk(e->right.get(), hint, rhs_indexed);
                } else {
                    InferredType rhs_expected = lhs_type;
                    if (rhs_expected.valid()) rhs_expected.reason = "由赋值左值推导";
                    walk(e->right.get(), rhs_expected, false);
                }
                return;
            }

            case ExprKind::Binary: {
                if (is_compare_op(e->text)) {
                    InferredType rt = eval_type(e->right.get());
                    InferredType lt = eval_type(e->left.get());
                    if (rt.valid()) rt.reason = "由比较运算推导";
                    if (lt.valid()) lt.reason = "由比较运算推导";
                    walk(e->left.get(), rt, false);
                    walk(e->right.get(), lt, false);
                    return;
                }
                if (is_logic_op(e->text)) {
                    InferredType lh;
                    lh.type_name = "逻辑型";
                    lh.reason = "由逻辑运算推导";
                    walk(e->left.get(), lh, false);
                    walk(e->right.get(), lh, false);
                    return;
                }
                if (is_plus_op(e->text)) {
                    std::vector<const Expr*> terms;
                    flatten_plus(e, terms);
                    std::vector<InferredType> term_types(terms.size());
                    for (size_t i = 0; i < terms.size(); ++i) {
                        term_types[i] = eval_type(terms[i]);
                    }
                    for (size_t i = 0; i < terms.size(); ++i) {
                        InferredType hint;
                        for (size_t j = 0; j < terms.size(); ++j) {
                            if (i != j && term_types[j].valid()) {
                                hint = term_types[j];
                                hint.is_array = false;
                                hint.reason = "由加法运算推导";
                                break;
                            }
                        }
                        if (!hint.valid() && expected.valid()) {
                            hint = expected;
                        }
                        walk(terms[i], hint, false);
                    }
                    return;
                }
                if (is_arith_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    InferredType rt = eval_type(e->right.get());
                    const bool is_float_op = (e->text == "/" || e->text == "÷" ||
                                              lt.type_name == "双精度小数型" || rt.type_name == "双精度小数型" ||
                                              lt.type_name == "小数型" || rt.type_name == "小数型");
                    InferredType ah;
                    ah.type_name = is_float_op ? "双精度小数型" : "整数型";
                    ah.reason = "由算术运算推导";
                    walk(e->left.get(), rt.valid() ? rt : ah, false);
                    walk(e->right.get(), lt.valid() ? lt : ah, false);
                    return;
                }
                walk(e->left.get(), {}, false);
                walk(e->right.get(), {}, false);
                return;
            }

            case ExprKind::Call: {
                if (!e->left) return;

                // If callee is a plain identifier (`foo(...)`), it is a call rather than an undefined variable.
                // If callee is a member call (`obj.method(...)`), walk `obj` (receiver) only, not `method`.
                if (e->left->kind == ExprKind::Member) {
                    walk(e->left->left.get(), {}, false);
                }

                // Rule 1: 返回 (x) -> enclosing subprogram's declared return type
                if (e->left->kind == ExprKind::Ident && e->left->text == "返回") {
                    InferredType ret_hint;
                    if (!is_non_concrete_type_name(ctx_.enclosing_sub_return_type)) {
                        ret_hint.type_name = ctx_.enclosing_sub_return_type;
                        ret_hint.reason = "由子程序返回值推导";
                    }
                    for (size_t k = 0; k < e->args.size(); ++k) {
                        walk(e->args[k].get(), k == 0 ? ret_hint : InferredType{}, false);
                    }
                    return;
                }

                // Flow-control heads taking condition / loop counters
                if (e->left->kind == ExprKind::Ident) {
                    const std::string_view fn = e->left->text;
                    if (fn == "如果" || fn == "如果真" || fn == "判断" ||
                        fn == "判断循环首" || fn == "循环判断首" || fn == "循环判断尾") {
                        InferredType cond_hint;
                        cond_hint.type_name = "逻辑型";
                        cond_hint.reason = "由条件表达式推导";
                        for (size_t k = 0; k < e->args.size(); ++k) {
                            walk(e->args[k].get(), k == 0 ? cond_hint : InferredType{}, false);
                        }
                        return;
                    }
                    if (fn == "计次循环首" || fn == "变量循环首") {
                        InferredType int_hint;
                        int_hint.type_name = "整数型";
                        int_hint.reason = "由「" + std::string(fn) + "」参数推导";
                        for (const auto& arg : e->args) {
                            walk(arg.get(), int_hint, false);
                        }
                        return;
                    }
                }

                // Rule 4: User sub / DLL / SDK command / object method parameter type lookup
                CallableSig sig;
                bool has_sig = false;
                if (e->left->kind == ExprKind::Ident) {
                    has_sig = ctx_.lookup_callable(e->left->text, sig);
                } else if (e->left->kind == ExprKind::Member) {
                    const InferredType owner = eval_type(e->left->left.get());
                    has_sig = ctx_.lookup_method(owner, e->left->text, sig);
                }

                for (size_t k = 0; k < e->args.size(); ++k) {
                    InferredType arg_hint;
                    if (has_sig && !sig.params.empty()) {
                        size_t pidx = k;
                        if (pidx >= sig.params.size()) {
                            pidx = sig.variadic ? (sig.params.size() - 1) : std::string::npos;
                        }
                        if (pidx < sig.params.size()) {
                            const auto& ps = sig.params[pidx];
                            arg_hint.type_name = ps.type_name;
                            arg_hint.type_id = ps.type_id;
                            arg_hint.is_array = ps.is_array;

                            // 信息框 arg 0 ("提示信息") is declared SDT_ALL in krnln; prefer 文本型 when non-concrete.
                            if (!arg_hint.valid() && k == 0 && e->left->kind == ExprKind::Ident &&
                                e->left->text == "信息框") {
                                arg_hint.type_name = "文本型";
                            }

                            // Generic array commands like 加入成员(arr, elem) / 插入成员(arr, pos, elem):
                            // arg 0 has SDT_ALL + RECEIVE_VAR_ARRAY -> infer element type from sibling elem arg.
                            if (arg_hint.is_array && !arg_hint.valid() && k == 0 && e->left->kind == ExprKind::Ident) {
                                size_t elem_arg = std::string::npos;
                                if (e->left->text == "加入成员" && e->args.size() >= 2) elem_arg = 1;
                                else if (e->left->text == "插入成员" && e->args.size() >= 3) elem_arg = 2;
                                if (elem_arg < e->args.size()) {
                                    const InferredType et = eval_type(e->args[elem_arg].get());
                                    if (et.valid()) {
                                        arg_hint.type_name = et.type_name;
                                        arg_hint.type_id = et.type_id;
                                    }
                                }
                            }

                            if (arg_hint.valid() || arg_hint.is_array) {
                                arg_hint.reason = "由「" + sig.display_name + "」第 " +
                                                  std::to_string(k + 1) + " 个参数推导";
                            }
                        }
                    }
                    walk(e->args[k].get(), arg_hint, false);
                }
                return;
            }
        }
    }
};

} // namespace

std::vector<SmartVarCandidate> analyze_undefined_variables(const SmartVarRequest& req) {
    const std::string_view stmt = trim_easy_ws_sv(req.statement_utf8);
    if (stmt.empty()) return {};
    // Skip declaration lines ('.局部变量', '.子程序', etc.) and pure comments
    if (stmt.front() == '.' || stmt.front() == '\'' || stmt.starts_with("//") ||
        stmt.starts_with("‘") || stmt.starts_with("’")) {
        return {};
    }

    const auto tokens = lex_statement(stmt);
    if (tokens.size() <= 1u) return {}; // only Eof

    ExprParser parser(tokens);
    auto ast = parser.parse_statement();
    if (!ast) return {};

    const auto ctx = build_context(req);
    SmartVarAnalyzer analyzer(ctx, req.settings);
    return analyzer.run(ast.get());
}

} // namespace easycore_ide::core
