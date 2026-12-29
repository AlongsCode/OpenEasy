#pragma once

#include "../ide_core/ide_code_compiler.hpp"
#include <easy_lang/statement_formatter.hpp>
#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/project.hpp"

#include <algorithm>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ec::core {

inline std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

inline std::string strip_nul(std::string_view sv) {
    const size_t p = sv.find('\0');
    return std::string(p == std::string_view::npos ? sv : sv.substr(0, p));
}

inline std::string clean_field(std::string_view sv) {
    const std::string trimmed = strip_nul(sv);
    std::string out;
    out.reserve(trimmed.size());
    for (char c : trimmed) {
        if (c == '\r' || c == '\n') out += ' ';
        else if (c == ',') out += "，";
        else out += c;
    }
    return out;
}

inline std::string clean_stmt_text(std::string_view sv) {
    const std::string trimmed = strip_nul(sv);
    std::string out;
    out.reserve(trimmed.size());
    for (char c : trimmed) {
        if (c == '\r' || c == '\n') out += ' ';
        else out += c;
    }
    return out;
}

inline std::string format_double_val(double v) {
    return easy_lang::format_double_literal(v, false);
}

inline std::string format_ole_date_val(double serial) {
    return easy_lang::format_ole_datetime_literal(serial);
}

inline size_t binary_payload_size(const eobjparse::sections::ResourceConstant& c) noexcept {
    if (c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Binary) {
        const size_t n = c.decodedValue.binary.size();
        if (n == 4u && c.decodedValue.binary[0] == 0u && c.decodedValue.binary[1] == 0u &&
            c.decodedValue.binary[2] == 0u && c.decodedValue.binary[3] == 0u) {
            return 0u;
        }
        return n;
    }
    const uint8_t* p = c.rawValue.data();
    const size_t n = c.rawValue.size();
    if (p && n >= 4u) {
        const uint32_t declared =
            static_cast<uint32_t>(p[0]) |
            (static_cast<uint32_t>(p[1]) << 8u) |
            (static_cast<uint32_t>(p[2]) << 16u) |
            (static_cast<uint32_t>(p[3]) << 24u);
        if (declared == n - 4u) return n - 4u;
        if (n == 4u && p[0] == 0u && p[1] == 0u && p[2] == 0u && p[3] == 0u) return 0u;
    }
    return n;
}

inline std::string format_constant_display(const eobjparse::sections::ResourceConstant& c) {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    if (c.kind == edk::ids::ResourceKind::Picture) {
        return "<图片 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
    if (c.kind == edk::ids::ResourceKind::Sound) {
        return "<声音 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
    switch (c.decodedValue.kind) {
        case Kind::Empty:    return "";
        case Kind::Number:   return format_double_val(c.decodedValue.number);
        case Kind::Boolean:  return c.decodedValue.booleanRaw ? "真" : "假";
        case Kind::DateTime: return format_ole_date_val(c.decodedValue.dateTime);
        case Kind::UInt64:   return std::to_string(c.decodedValue.uint64Value);
        case Kind::Text: {
            const std::string text = strip_nul(c.decodedValue.text);
            if ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                easycore_ide::core::constant_text_uses_length_placeholder(text)) {
                return "<文本长度: " + std::to_string(text.size()) + ">";
            }
            return "\"" + text + "\"";
        }
        default:             return "<二进制 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
}

inline const eobjparse::sections::DataType* find_data_type(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& dt : proj.program.dataTypes)
        if (dt.id == id) return &dt;
    return nullptr;
}

inline const eobjparse::sections::DllCommand* find_dll_command(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& cmd : proj.program.dllCommands)
        if (cmd.id == id) return &cmd;
    return nullptr;
}

inline const eobjparse::sections::ResourceConstant* find_constant(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& c : proj.resource.constants)
        if (c.id == id) return &c;
    return nullptr;
}

inline const eobjparse::sections::Form* find_form(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& f : proj.resource.forms)
        if (f.id == id) return &f;
    return nullptr;
}

inline std::string array_dims_text(const eobjparse::sections::Variable& v) {
    if (v.dimensions == 0 && v.arrayBounds.empty()) return {};
    if (v.dimensions > 200u) return {};
    if (v.arrayBounds.empty()) return "0";
    std::string out;
    for (size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i > 0) out += "，";
        out += std::to_string(v.arrayBounds[i]);
    }
    return out;
}

inline void append_extended_attributes(std::string& out,
                                       const eobjparse::Project& proj,
                                       uint32_t target_id,
                                       uint32_t owner_id,
                                       std::string_view indent) {
    if (proj.extendedAttributes.entries.empty()) return;
    for (const auto* ea : proj.extendedAttributes.FindForTarget(target_id, owner_id)) {
        out += indent;
        out += ".属性 ";
        out += clean_field(ea->name);
        if (!ea->value.empty()) {
            out += ", ";
            out += clean_stmt_text(ea->value);
        }
        out += "\n";
    }
}

inline std::string type_name(const eobjparse::Project& proj, uint32_t dt,
                             const easycore_ide::core::SdkMetadataIndex* sdk = nullptr) {
    if (dt == 0u) return {};
    switch (dt) {
        case 0x80000000u: return "通用型";
        case 0x80000101u: return "字节型";
        case 0x80000201u: return "短整数型";
        case 0x80000301u: return "整数型";
        case 0x80000401u: return "长整数型";
        case 0x80000501u: return "小数型";
        case 0x80000601u: return "双精度小数型";
        case 0x80000701u: return "正整数型";
        case 0x80000801u: return "长正整数型";
        case 0x80000901u: return "短正整数型";
        case 0x80000A01u: return "平台整数型";
        case 0x80000B01u: return "平台正整数型";
        case 0x80000002u: return "逻辑型";
        case 0x80000003u: return "日期时间型";
        case 0x80000004u: return "文本型";
        case 0x80000005u: return "字节集";
        case 0x80000006u: return "子程序指针";
        default: break;
    }
    if (const auto* u = find_data_type(proj, dt)) return u->name;
    if (const auto* a = proj.program.FindAssembly(dt)) return a->name;
    if (sdk) {
        const std::string resolved = sdk->resolve_type_name(dt);
        if (!resolved.empty()) return resolved;
    }
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "类型_%X", dt);
    return buf;
}

namespace detail {

using Arg = eobjparse::program::Argument;

struct FormatContext {
    const eobjparse::Project& proj;
    const eobjparse::sections::Assembly* cur_asm = nullptr;
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr;
    std::unordered_map<uint32_t, std::string> sym_names;
    std::unordered_map<uint32_t, uint32_t>    sym_types;
    std::unordered_map<uint32_t, std::string> local_names;
    std::unordered_map<uint32_t, uint32_t>    local_types;
    std::unordered_map<uint32_t, std::string> member_names;
    std::unordered_map<uint32_t, const eobjparse::sections::Handler*>          handlers_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::ResourceConstant*> constants_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::DllCommand*>       dlls_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::Form*>             forms_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::DataType*>         data_types_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*>         assemblies_by_id;
    std::unordered_set<uint32_t>                                               implicit_form_roots;
    std::unordered_set<std::string>                                            cur_asm_handler_names_low;
    std::unordered_map<std::string, std::vector<const eobjparse::sections::Handler*>> callable_handlers_by_low;
    std::unordered_set<std::string>                                            local_dll_names_low;
    std::unordered_set<std::string>                                            imported_dll_names_low;
    std::unordered_set<std::string>                                            project_const_names_low;
    uint32_t                                                                   cur_form_root_type = 0u;

    explicit FormatContext(const eobjparse::Project& p,
                           const eobjparse::sections::Assembly* asm_cur,
                           const eobjparse::sections::Handler* h_cur,
                           const easycore_ide::core::SdkMetadataIndex* sdk_meta = nullptr)
        : proj(p), cur_asm(asm_cur), sdk(sdk_meta) {
        assemblies_by_id.reserve(p.program.assemblies.size());
        for (const auto& a : p.program.assemblies) {
            assemblies_by_id.emplace(a.id, &a);
        }
        handlers_by_id.reserve(p.program.handlers.size());
        for (const auto& h : p.program.handlers) {
            handlers_by_id.emplace(h.id, &h);
            if (!h.name.empty()) {
                if (const auto* owner = find_assembly_fast(h.assembly); owner && !owner->IsClass()) {
                    callable_handlers_by_low[to_lower_ascii(h.name)].push_back(&h);
                }
            }
        }
        constants_by_id.reserve(p.resource.constants.size());
        for (const auto& c : p.resource.constants) {
            constants_by_id.emplace(c.id, &c);
            if (!c.name.empty() && !c.hidden) {
                project_const_names_low.insert(to_lower_ascii(c.name));
            }
        }
        dlls_by_id.reserve(p.program.dllCommands.size());
        for (const auto& d : p.program.dllCommands) {
            dlls_by_id.emplace(d.id, &d);
            if (!d.name.empty()) {
                if (d.IsHidden()) {
                    imported_dll_names_low.insert(to_lower_ascii(d.name));
                } else {
                    local_dll_names_low.insert(to_lower_ascii(d.name));
                }
            }
        }
        forms_by_id.reserve(p.resource.forms.size());
        for (const auto& f : p.resource.forms) {
            forms_by_id.emplace(f.id, &f);
            if (!f.units.empty() && f.units.front().name.empty()) {
                implicit_form_roots.insert(f.units.front().id);
            }
        }
        data_types_by_id.reserve(p.program.dataTypes.size());
        for (const auto& dt : p.program.dataTypes) {
            data_types_by_id.emplace(dt.id, &dt);
            for (const auto& m : dt.memberList) member_names[m.id] = m.name;
        }

        size_t sym_hint = p.program.globals.size() + p.resource.forms.size() +
                          (asm_cur ? asm_cur->variableList.size() : 0u);
        for (const auto& f : p.resource.forms) {
            sym_hint += f.units.size() + f.menus.size();
        }
        sym_names.reserve(sym_hint);
        sym_types.reserve(sym_hint);

        for (const auto& g : p.program.globals) {
            sym_names[g.id] = g.name;
            sym_types[g.id] = g.type;
        }
        for (const auto& f : p.resource.forms) {
            sym_names[f.id] = f.name;
            sym_types[f.id] = f.id;
            for (const auto& u : f.units) {
                sym_names[u.id] = u.name;
                sym_types[u.id] = u.dataType;
            }
            for (const auto& m : f.menus) {
                sym_names[m.id] = m.name;
                sym_types[m.id] = m.dataType;
            }
        }
        if (asm_cur) {
            for (const auto& h : p.program.handlers) {
                if (h.assembly == asm_cur->id && !h.name.empty()) {
                    cur_asm_handler_names_low.insert(to_lower_ascii(h.name));
                }
            }
            if (asm_cur->IsClass() && asm_cur->baseClass != 0u && asm_cur->baseClass != 0xFFFFFFFFu) {
                uint32_t base_id = asm_cur->baseClass;
                std::unordered_set<uint32_t> seen_cls{asm_cur->id};
                while (base_id != 0u && base_id != 0xFFFFFFFFu && seen_cls.insert(base_id).second) {
                    const auto* base_asm = find_assembly_fast(base_id);
                    if (!base_asm || !base_asm->IsClass()) break;
                    for (uint32_t hid : base_asm->members) {
                        if (const auto* bh = find_handler_fast(hid); bh && !bh->name.empty()) {
                            cur_asm_handler_names_low.insert(to_lower_ascii(bh->name));
                        }
                    }
                    base_id = base_asm->baseClass;
                }
            }
            for (const auto& v : asm_cur->variableList) {
                sym_names[v.id] = v.name;
                sym_types[v.id] = v.type;
            }
            if (asm_cur->owner != 0) {
                if (const auto* f = find_form_fast(asm_cur->owner)) {
                    if (!f->units.empty()) cur_form_root_type = f->units.front().dataType;
                    for (const auto& u : f->units) {
                        sym_names[u.id] = u.name;
                        sym_types[u.id] = u.dataType;
                    }
                    for (const auto& m : f->menus) {
                        sym_names[m.id] = m.name;
                        sym_types[m.id] = m.dataType;
                    }
                }
            }
        }
        set_handler(h_cur);
    }

    void set_handler(const eobjparse::sections::Handler* h_cur) {
        local_names.clear();
        local_types.clear();
        if (!h_cur) return;
        const size_t n = h_cur->argumentVariables.size() + h_cur->localVariables.size();
        if (n > 0u) {
            local_names.reserve(n);
            local_types.reserve(n);
        }
        for (const auto& v : h_cur->argumentVariables) {
            local_names[v.id] = v.name;
            local_types[v.id] = v.type;
        }
        for (const auto& v : h_cur->localVariables) {
            local_names[v.id] = v.name;
            local_types[v.id] = v.type;
        }
    }

    const std::string* find_sym_name(uint32_t id) const noexcept {
        if (auto it = local_names.find(id); it != local_names.end()) return &it->second;
        if (auto it = sym_names.find(id); it != sym_names.end()) return &it->second;
        return nullptr;
    }

    uint32_t find_sym_type(uint32_t id) const noexcept {
        if (auto it = local_types.find(id); it != local_types.end()) return it->second;
        if (auto it = sym_types.find(id); it != sym_types.end()) return it->second;
        return 0u;
    }

    const eobjparse::sections::Handler* find_handler_fast(uint32_t id) const noexcept {
        auto it = handlers_by_id.find(id);
        return it != handlers_by_id.end() ? it->second : nullptr;
    }

    const eobjparse::sections::ResourceConstant* find_constant_fast(uint32_t id) const noexcept {
        auto it = constants_by_id.find(id);
        return it != constants_by_id.end() ? it->second : nullptr;
    }

    const eobjparse::sections::DllCommand* find_dll_fast(uint32_t id) const noexcept {
        auto it = dlls_by_id.find(id);
        return it != dlls_by_id.end() ? it->second : nullptr;
    }

    const eobjparse::sections::Form* find_form_fast(uint32_t id) const noexcept {
        auto it = forms_by_id.find(id);
        return it != forms_by_id.end() ? it->second : nullptr;
    }

    const eobjparse::sections::DataType* find_data_type_fast(uint32_t id) const noexcept {
        auto it = data_types_by_id.find(id);
        return it != data_types_by_id.end() ? it->second : nullptr;
    }

    const eobjparse::sections::Assembly* find_assembly_fast(uint32_t id) const noexcept {
        auto it = assemblies_by_id.find(id);
        return it != assemblies_by_id.end() ? it->second : nullptr;
    }

    bool is_implicit_form_root(uint32_t id) const {
        if ((id & 0xFF000000u) != 0x06000000u) return false;
        return implicit_form_roots.count(id) != 0u;
    }

    std::string resolve_var(uint32_t id) const {
        if (const auto* nm = find_sym_name(id); nm && !nm->empty()) return *nm;
        if (const auto* h = find_handler_fast(id); h && !h->name.empty()) return h->name;
        if (const auto* c = find_constant_fast(id); c && !c->name.empty()) return "#" + c->name;
        char buf[24]{};
        std::snprintf(buf, sizeof(buf), "变量_%X", id & 0xFFFFu);
        return buf;
    }

    std::string resolve_sdk_prop_with_type(uint32_t owner_type, uint32_t id, uint32_t* out_next_type) const {
        if (!sdk || owner_type == 0u) return {};
        if (const auto* tm = sdk->find_type_by_id(owner_type)) {
            for (const auto& p : tm->properties) {
                if (p.member_id == id && !p.name.empty()) {
                    if (out_next_type) *out_next_type = p.value_type;
                    return p.name;
                }
            }
        }
        return sdk->resolve_property_name(owner_type, id);
    }

    std::string resolve_member(uint32_t owner, uint32_t id, uint32_t* out_next_type = nullptr) const {
        if (out_next_type) *out_next_type = 0u;
        if (const auto* dt = find_data_type_fast(owner)) {
            for (const auto& m : dt->memberList) {
                if (m.id == id && !m.name.empty()) {
                    if (out_next_type) *out_next_type = m.type;
                    return m.name;
                }
            }
        }
        if (const auto* f = find_form_fast(owner)) {
            for (const auto& u : f->units) {
                if (u.id == id && !u.name.empty()) {
                    if (out_next_type) *out_next_type = u.dataType;
                    return u.name;
                }
            }
            for (const auto& m : f->menus) {
                if (m.id == id && !m.name.empty()) {
                    if (out_next_type) *out_next_type = m.dataType;
                    return m.name;
                }
            }
            // 窗口名.窗口程序集变量 (0x15xxxxxx)：查 form->record.assemblyId 及 owner==form.id 回退
            auto find_form_asm_var = [&](const eobjparse::sections::Assembly& a) -> std::string {
                for (const auto& v : a.variableList) {
                    if (v.id == id && !v.name.empty()) {
                        if (out_next_type) *out_next_type = v.type;
                        return v.name;
                    }
                }
                return {};
            };
            if (f->record.assemblyId != 0u) {
                if (const auto* fasm = find_assembly_fast(f->record.assemblyId)) {
                    if (auto nm = find_form_asm_var(*fasm); !nm.empty()) return nm;
                }
            }
            for (const auto& a : proj.program.assemblies) {
                if (a.IsWindow() && a.owner == f->id) {
                    if (auto nm = find_form_asm_var(a); !nm.empty()) return nm;
                }
            }
            if (!f->units.empty()) {
                const std::string p = resolve_sdk_prop_with_type(f->units.front().dataType, id, out_next_type);
                if (!p.empty()) return p;
            }
        }
        if (const auto* cls = find_assembly_fast(owner); cls && cls->IsClass()) {
            uint32_t cur_cls = cls->id;
            std::unordered_set<uint32_t> seen_cls;
            while (cur_cls != 0u && seen_cls.insert(cur_cls).second) {
                const auto* ca = find_assembly_fast(cur_cls);
                if (!ca) break;
                for (const auto& v : ca->variableList) {
                    if (v.id == id && !v.name.empty()) {
                        if (out_next_type) *out_next_type = v.type;
                        return v.name;
                    }
                }
                cur_cls = ca->baseClass;
            }
        }
        if (const std::string p = resolve_sdk_prop_with_type(owner, id, out_next_type); !p.empty()) {
            return p;
        }
        if (auto it = member_names.find(id); it != member_names.end() && !it->second.empty())
            return it->second;
        if (const auto* nm = find_sym_name(id); nm && !nm->empty())
            return *nm;
        char buf[24]{};
        std::snprintf(buf, sizeof(buf), "成员_%u", id & 0xFFFFu);
        return buf;
    }

    std::string resolve_cmd(uint16_t lib, uint32_t cmd) const {
        if (lib == 0xFFFEu) {
            if (const auto* h = find_handler_fast(cmd); h && !h->name.empty())
                return h->name;
            if (const auto* nm = find_sym_name(cmd); nm && !nm->empty())
                return *nm;
            return "子程序_" + std::to_string(cmd & 0xFFFFu);
        }
        if (lib == 0xFFFDu) {
            if (const auto* d = find_dll_fast(cmd); d && !d->name.empty())
                return d->name;
            if (const auto* nm = find_sym_name(cmd); nm && !nm->empty())
                return *nm;
            return "DLL命令_" + std::to_string(cmd & 0xFFFFu);
        }
        if (sdk) {
            const std::string nm = sdk->resolve_command_name(lib, cmd);
            if (!nm.empty()) return nm;
        }
        if (lib < proj.program.libraries.size() && !proj.program.libraries[lib].name.empty()) {
            return proj.program.libraries[lib].file + "_命令" + std::to_string(cmd);
        }
        return "命令_" + std::to_string(cmd);
    }

    std::optional<size_t> find_module_index_for_id(uint32_t id) const noexcept {
        if (!proj.moduleRecords.present || proj.moduleRecords.modules.empty()) return std::nullopt;
        const uint32_t low = edk::ids::Low24(id);
        for (size_t i = 0; i < proj.moduleRecords.modules.size(); ++i) {
            for (const auto& r : proj.moduleRecords.modules[i].ranges) {
                const uint32_t start = edk::ids::Low24(r.id);
                if (low >= start && low - start < r.count) return i;
            }
        }
        return std::nullopt;
    }

    std::string module_qualifier_for_index(size_t idx) const {
        if (idx >= proj.moduleRecords.modules.size()) return {};
        const auto& rec = proj.moduleRecords.modules[idx];
        if (!rec.name.empty()) return rec.name;
        std::string_view p = rec.path;
        if (const size_t slash = p.find_last_of("/\\"); slash != std::string_view::npos) {
            p.remove_prefix(slash + 1u);
        }
        if (!p.empty() && p.front() == '$') p.remove_prefix(1u);
        if (p.size() > 3u && (to_lower_ascii(p.substr(p.size() - 3u)) == ".ec")) {
            p.remove_suffix(3u);
        } else if (p.size() > 4u && (to_lower_ascii(p.substr(p.size() - 4u)) == ".epk")) {
            p.remove_suffix(4u);
        }
        return std::string(p);
    }

    std::string library_qualifier(uint16_t lib_slot) const {
        if (lib_slot < proj.program.libraries.size()) {
            const auto& desc = proj.program.libraries[lib_slot];
            const std::string_view raw = !desc.file.empty() ? std::string_view(desc.file) : std::string_view(desc.name);
            const std::string_view st = eobjparse::library_identity::stem(raw);
            if (!st.empty()) return std::string(st);
        }
        if (sdk) {
            if (const auto* li = sdk->find_library_info(lib_slot)) {
                if (!li->file_stem.empty()) return li->file_stem;
                if (!li->name.empty()) return li->name;
            }
        }
        return {};
    }

    static bool is_core_syntax_command(uint16_t lib_slot, uint32_t cmd_id, uint16_t syntax_key) noexcept {
        if (syntax_key != 0u) return true;
        if (lib_slot != 0u) return false;
        if (cmd_id <= 13u) return true;
        if (cmd_id >= 15u && cmd_id <= 21u) return true;
        if (cmd_id >= 38u && cmd_id <= 47u) return true;
        if (cmd_id == 52u || cmd_id == 53u) return true;
        if (cmd_id == 745u || cmd_id == 746u || cmd_id == 750u || cmd_id == 751u) return true;
        if (cmd_id >= 753u && cmd_id <= 757u) return true;
        return false;
    }

    bool has_sdk_global_command(std::string_view name) const {
        if (!sdk || name.empty()) return false;
        bool amb = false;
        const auto target_os = easycore_ide::core::project_target_os(proj);
        return sdk->find_global_command(name, target_os, nullptr, &amb) != nullptr || amb;
    }

    std::string resolve_handler_display(uint32_t handler_id) const {
        const auto* h = find_handler_fast(handler_id);
        if (!h || h->name.empty()) {
            if (const auto* nm = find_sym_name(handler_id); nm && !nm->empty()) return *nm;
            return {};
        }
        const auto* owner = find_assembly_fast(h->assembly);
        if (!owner || owner->IsClass()) return h->name;

        std::optional<size_t> mod_idx = find_module_index_for_id(h->id);
        if (!mod_idx) mod_idx = find_module_index_for_id(owner->id);
        const bool imported = mod_idx.has_value() || owner->name == "__HIDDEN_TEMP_MOD__";
        const std::string qual = imported
            ? (mod_idx ? module_qualifier_for_index(*mod_idx) : std::string{})
            : owner->name;

        const std::string low = to_lower_ascii(h->name);
        const bool same_asm = (cur_asm && h->assembly == cur_asm->id);
        bool needs_qual = has_sdk_global_command(h->name);
        if (!needs_qual && !same_asm && cur_asm_handler_names_low.contains(low)) {
            needs_qual = true;
        }
        if (!needs_qual && !same_asm &&
            (local_dll_names_low.contains(low) || imported_dll_names_low.contains(low))) {
            needs_qual = true;
        }
        if (!needs_qual && !same_asm) {
            if (auto it = callable_handlers_by_low.find(low); it != callable_handlers_by_low.end()) {
                const bool h_win_priv = !imported && owner->IsWindow() && !h->IsPublic();
                for (const auto* h2 : it->second) {
                    if (h2->id == h->id) continue;
                    const auto* o2 = find_assembly_fast(h2->assembly);
                    std::optional<size_t> mod2 = find_module_index_for_id(h2->id);
                    if (!mod2 && o2) mod2 = find_module_index_for_id(o2->id);
                    if (mod_idx && mod2 && *mod_idx == *mod2) continue;
                    const bool h2_imp = mod2.has_value() || (o2 && o2->name == "__HIDDEN_TEMP_MOD__");
                    const bool h2_win_priv = !h2_imp && o2 && o2->IsWindow() && !h2->IsPublic();
                    if (!h2_win_priv || h_win_priv) {
                        needs_qual = true;
                        break;
                    }
                }
            }
        }
        if (!needs_qual && !same_asm && !imported && owner->IsWindow() && !h->IsPublic() &&
            cur_form_root_type != 0u && sdk) {
            if (sdk->find_method(cur_form_root_type, h->name) != nullptr) {
                needs_qual = true;
            }
        }
        if (needs_qual && !qual.empty()) {
            return qual + "::" + h->name;
        }
        return h->name;
    }

    std::string resolve_dll_display(uint32_t dll_id) const {
        const auto* d = find_dll_fast(dll_id);
        if (!d || d->name.empty()) {
            if (const auto* nm = find_sym_name(dll_id); nm && !nm->empty()) return *nm;
            return {};
        }
        if (!d->IsHidden()) return d->name;

        const std::optional<size_t> mod_idx = find_module_index_for_id(d->id);
        if (!mod_idx) return d->name;

        const std::string low = to_lower_ascii(d->name);
        bool needs_qual = local_dll_names_low.contains(low) ||
                          cur_asm_handler_names_low.contains(low) ||
                          has_sdk_global_command(d->name);
        if (!needs_qual) {
            if (auto it = callable_handlers_by_low.find(low); it != callable_handlers_by_low.end() && !it->second.empty()) {
                needs_qual = true;
            }
        }
        if (!needs_qual) {
            for (const auto& other : proj.program.dllCommands) {
                if (other.id == d->id || !other.IsHidden() || to_lower_ascii(other.name) != low) continue;
                const auto mod2 = find_module_index_for_id(other.id);
                if (!mod2 || *mod2 != *mod_idx) {
                    needs_qual = true;
                    break;
                }
            }
        }
        if (needs_qual) {
            const std::string qual = module_qualifier_for_index(*mod_idx);
            if (!qual.empty()) return qual + "::" + d->name;
        }
        return d->name;
    }

    easy_lang::ResolvedCommandDisplay resolve_sdk_command_display(
        uint16_t library_slot,
        uint32_t command_id,
        bool has_receiver) const {
        if (sdk) {
            if (const auto* meta = sdk->find_command_by_id(library_slot, command_id)) {
                if (!meta->name.empty()) {
                    // Compiler syntax keys live in 0x0001..0x00FF; high-bit values (>= 0x8000,
                    // e.g. 33769/33770/33771 for 近似等于/整除/求余数) are runtime tags and must
                    // fall through to canonical slot-0 command ID classification.
                    const uint16_t sk = (meta->syntax_key <= 0x00FFu) ? meta->syntax_key : 0u;
                    if (!has_receiver && meta->category != -1 &&
                        !is_core_syntax_command(library_slot, command_id, sk)) {
                        const std::string low = to_lower_ascii(meta->name);
                        bool amb_sdk = false;
                        const auto target_os = easycore_ide::core::project_target_os(proj);
                        const auto* resolved = sdk->find_global_command(meta->name, target_os, nullptr, &amb_sdk);
                        bool conflict = amb_sdk ||
                            (resolved != nullptr &&
                             (resolved->library_slot != library_slot || resolved->command_id != command_id));
                        if (!conflict && (cur_asm_handler_names_low.contains(low) ||
                                          local_dll_names_low.contains(low) ||
                                          imported_dll_names_low.contains(low))) {
                            conflict = true;
                        }
                        if (!conflict) {
                            if (auto it = callable_handlers_by_low.find(low); it != callable_handlers_by_low.end()) {
                                for (const auto* h : it->second) {
                                    const auto* owner = find_assembly_fast(h->assembly);
                                    std::optional<size_t> mod_idx = find_module_index_for_id(h->id);
                                    if (!mod_idx && owner) mod_idx = find_module_index_for_id(owner->id);
                                    const bool imp = mod_idx.has_value() || (owner && owner->name == "__HIDDEN_TEMP_MOD__");
                                    const bool win_priv = !imp && owner && owner->IsWindow() && !h->IsPublic();
                                    if (!win_priv) {
                                        conflict = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (conflict) {
                            const std::string qual = library_qualifier(library_slot);
                            if (!qual.empty()) {
                                return easy_lang::ResolvedCommandDisplay{qual + "::" + meta->name, 0u, true};
                            }
                        }
                    }
                    return easy_lang::ResolvedCommandDisplay{meta->name, sk, true};
                }
            }
            const std::string nm = sdk->resolve_command_name(library_slot, command_id);
            if (!nm.empty()) {
                return easy_lang::ResolvedCommandDisplay{nm, 0u, true};
            }
        }
        if (library_slot < proj.program.libraries.size() &&
            !proj.program.libraries[library_slot].name.empty()) {
            return easy_lang::ResolvedCommandDisplay{
                proj.program.libraries[library_slot].file + "_命令" + std::to_string(command_id),
                0u,
                false};
        }
        return {};
    }

    std::string resolve_library_constant_display(uint32_t encoded_id) const {
        if (!sdk) return {};
        const std::string nm = sdk->resolve_const_name(encoded_id);
        if (nm.empty()) return {};
        const uint32_t slot1 = encoded_id & 0xFFFFu;
        if (slot1 > 0u) {
            const uint16_t slot = static_cast<uint16_t>(slot1 - 1u);
            bool conflict = project_const_names_low.contains(to_lower_ascii(nm));
            if (!conflict) {
                if (const auto* resolved = sdk->find_const(nm);
                    resolved != nullptr && resolved->encoded_id != encoded_id) {
                    conflict = true;
                }
            }
            if (!conflict) {
                for (const auto& [other_slot, _] : sdk->library_infos()) {
                    if (other_slot == slot) continue;
                    if (sdk->find_const_in_slot(other_slot, nm) != nullptr) {
                        conflict = true;
                        break;
                    }
                }
            }
            if (conflict) {
                const std::string qual = library_qualifier(slot);
                if (!qual.empty()) return qual + "::" + nm;
            }
        }
        return nm;
    }

    std::string format_arg(const Arg& a) const;
    std::string format_call(uint16_t lib, uint32_t cmd, const Arg* recv,
                            const std::vector<Arg>& args) const;
};

class IdeFormatResolver final : public easy_lang::StatementFormatResolver {
public:
    explicit IdeFormatResolver(const FormatContext& ctx) noexcept : ctx_(ctx) {}

    [[nodiscard]] easy_lang::ResolvedCommandDisplay resolve_command(
        uint16_t library_slot,
        uint32_t command_id,
        bool has_receiver) const override {
        if (library_slot == eobjparse::program::CallLibrary::kUserSubprogram) {
            if (std::string nm = resolve_handler(command_id); !nm.empty()) {
                return easy_lang::ResolvedCommandDisplay{std::move(nm), 0u, true};
            }
            return {};
        }
        if (library_slot == eobjparse::program::CallLibrary::kDllCommand) {
            if (std::string nm = resolve_dll_command(command_id); !nm.empty()) {
                return easy_lang::ResolvedCommandDisplay{std::move(nm), 0u, true};
            }
            return {};
        }
        if (library_slot == eobjparse::program::CallLibrary::kPendingText) {
            return {};
        }
        return ctx_.resolve_sdk_command_display(library_slot, command_id, has_receiver);
    }

    [[nodiscard]] std::string resolve_symbol(uint32_t id) const override {
        if (const auto* nm = ctx_.find_sym_name(id); nm && !nm->empty()) {
            return *nm;
        }
        if (const auto* h = ctx_.find_handler_fast(id); h && !h->name.empty()) {
            return h->name;
        }
        if (const auto* c = ctx_.find_constant_fast(id); c && !c->name.empty()) {
            return "#" + c->name;
        }
        return {};
    }

    [[nodiscard]] std::string resolve_member(uint32_t owner_type, uint32_t member_id) const override {
        return ctx_.resolve_member(owner_type, member_id, nullptr);
    }

    [[nodiscard]] easy_lang::ResolvedMemberDisplay resolve_property(
        uint32_t owner_type,
        uint32_t member_id) const override {
        uint32_t next_type = 0u;
        std::string name = ctx_.resolve_member(owner_type, member_id, &next_type);
        return easy_lang::ResolvedMemberDisplay{std::move(name), next_type};
    }

    [[nodiscard]] uint32_t resolve_symbol_type(uint32_t id) const override {
        return ctx_.find_sym_type(id);
    }

    [[nodiscard]] std::string resolve_constant(uint32_t const_id) const override {
        if (const auto* c = ctx_.find_constant_fast(const_id); c && !c->name.empty()) {
            return c->name;
        }
        if (const auto* nm = ctx_.find_sym_name(const_id); nm && !nm->empty()) {
            return *nm;
        }
        return {};
    }

    [[nodiscard]] std::string resolve_library_constant(uint32_t encoded_id) const override {
        return ctx_.resolve_library_constant_display(encoded_id);
    }

    [[nodiscard]] std::string resolve_sdk_type_element(
        uint32_t owner_type,
        uint32_t elem_id) const override {
        if (!ctx_.sdk) return {};
        const std::string tn = ctx_.sdk->resolve_type_name(owner_type);
        const std::string pn = ctx_.sdk->resolve_property_name(owner_type, elem_id);
        if (!tn.empty() && !pn.empty()) {
            return tn + "." + pn;
        }
        return {};
    }

    [[nodiscard]] std::string resolve_handler(uint32_t handler_id) const override {
        return ctx_.resolve_handler_display(handler_id);
    }

    [[nodiscard]] std::string resolve_dll_command(uint32_t dll_id) const override {
        return ctx_.resolve_dll_display(dll_id);
    }

    [[nodiscard]] bool is_json_command(
        uint16_t library_slot,
        uint32_t command_id,
        std::string* out_kind = nullptr) const override {
        if (library_slot == 0u) {
            if (command_id == 750u) {
                if (out_kind) *out_kind = "object";
                return true;
            }
            if (command_id == 751u) {
                if (out_kind) *out_kind = "array";
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool is_implicit_form_root(uint32_t id) const override {
        return ctx_.is_implicit_form_root(id);
    }

private:
    const FormatContext& ctx_;
};

inline std::string FormatContext::format_call(uint16_t lib, uint32_t cmd, const Arg* recv,
                                              const std::vector<Arg>& args) const {
    const IdeFormatResolver resolver(*this);
    return easy_lang::format_call_expression(lib, cmd, recv, args, resolver);
}

inline std::string FormatContext::format_arg(const Arg& a) const {
    const IdeFormatResolver resolver(*this);
    return easy_lang::format_argument(a, resolver);
}

} // namespace detail

inline std::string format_assembly_source(
    const eobjparse::Project& proj, size_t asm_idx,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr) {
    if (asm_idx >= proj.program.assemblies.size()) return {};
    const auto& a = proj.program.assemblies[asm_idx];
    std::string out;
    out.reserve(4096);

    out += ".程序集 ";
    out += clean_field(a.name.empty() ? "程序集1" : a.name);
    if (a.IsClass()) {
        std::string base_name;
        if (a.baseClass != 0 && a.baseClass != 0xFFFFFFFFu) {
            if (const auto* b = proj.program.FindAssembly(a.baseClass)) base_name = b->name;
        }
        out += ", " + clean_field(base_name);
        out += ", ";
        if (a.classFlags & 1u) out += "公开";
        if (!a.remark.empty()) out += ", " + clean_field(a.remark);
    } else if (!a.remark.empty()) {
        out += ", , , " + clean_field(a.remark);
    }
    out += "\n";
    append_extended_attributes(out, proj, a.id, 0u, "    ");

    for (const auto& v : a.variableList) {
        out += ".程序集变量 ";
        out += clean_field(v.name);
        out += ", " + clean_field(type_name(proj, v.type, sdk));
        out += ", ";
        if (v.flags & 0x0100u) out += "公开";
        out += ", " + clean_field(array_dims_text(v));
        if (!v.remark.empty()) out += ", " + clean_field(v.remark);
        out += "\n";
        append_extended_attributes(out, proj, v.id, a.id, "    ");
    }

    detail::FormatContext ctx(proj, &a, nullptr, sdk);
    detail::IdeFormatResolver resolver(ctx);

    std::vector<const eobjparse::sections::Handler*> ordered;
    std::unordered_set<uint32_t> seen;
    for (uint32_t hid : a.members) {
        if (const auto* h = ctx.find_handler_fast(hid)) {
            ordered.push_back(h);
            seen.insert(hid);
        }
    }
    for (const auto& h : proj.program.handlers) {
        if (h.assembly == a.id && !seen.count(h.id)) {
            ordered.push_back(&h);
            seen.insert(h.id);
        }
    }

    std::unordered_map<uint32_t, std::string_view> pkg_by_handler;
    if (proj.packageInfo.present) {
        const size_t pn = std::min(proj.program.handlers.size(), proj.packageInfo.packageNames.size());
        pkg_by_handler.reserve(pn);
        for (size_t i = 0; i < pn; ++i) {
            if (!proj.packageInfo.packageNames[i].empty()) {
                pkg_by_handler.emplace(proj.program.handlers[i].id, proj.packageInfo.packageNames[i]);
            }
        }
    }

    for (const auto* h : ordered) {
        out += "\n.子程序 ";
        out += clean_field(h->name.empty() ? "子程序1" : h->name);
        const std::string ret = type_name(proj, h->resultType, sdk);
        const bool is_pub = h->IsPublic();
        std::string_view pkg_name;
        if (auto it = pkg_by_handler.find(h->id); it != pkg_by_handler.end()) {
            // 若 0x12 扩展属性已显式记录“易包”，则仅通过下方 .属性 易包 输出，避免 5 字段旧头与 .属性 重复出现
            if (proj.extendedAttributes.FindFirst(h->id, 0u, "易包") == nullptr) {
                pkg_name = it->second;
            }
        }
        if (!ret.empty() || is_pub || !h->remark.empty()) {
            out += ", " + clean_field(ret);
            if (is_pub || !h->remark.empty()) {
                out += ", ";
                if (is_pub) out += "公开";
                if (!h->remark.empty()) out += ", " + clean_field(h->remark);
            }
        }
        out += "\n";
        if (!pkg_name.empty()) {
            out += "    .属性 易包, “" + clean_field(pkg_name) + "”\n";
        }
        append_extended_attributes(out, proj, h->id, 0u, "    ");

        for (const auto& p : h->argumentVariables) {
            out += ".参数 ";
            out += clean_field(p.name);
            out += ", " + clean_field(type_name(proj, p.type, sdk));
            std::string pflags;
            if (p.flags & 0x02u) pflags += "参考";
            if (p.flags & 0x04u) { if (!pflags.empty()) pflags += ' '; pflags += "可空"; }
            if (p.flags & 0x08u) { if (!pflags.empty()) pflags += ' '; pflags += "数组"; }
            if (!pflags.empty() || !p.remark.empty()) {
                out += ", " + pflags;
                if (!p.remark.empty()) out += ", " + clean_field(p.remark);
            }
            out += "\n";
            append_extended_attributes(out, proj, p.id, h->id, "    ");
        }
        for (const auto& l : h->localVariables) {
            if (l.remark == "__easy_catch_var") continue;
            out += ".局部变量 ";
            out += clean_field(l.name);
            out += ", " + clean_field(type_name(proj, l.type, sdk));
            const bool is_static = (l.flags & 0x01u) != 0;
            const std::string dims = array_dims_text(l);
            if (is_static || !dims.empty() || !l.remark.empty()) {
                out += ", ";
                if (is_static) out += "静态";
                if (!dims.empty() || !l.remark.empty()) {
                    out += ", " + clean_field(dims);
                    if (!l.remark.empty()) out += ", " + clean_field(l.remark);
                }
            }
            out += "\n";
            append_extended_attributes(out, proj, l.id, h->id, "    ");
        }
        out += "\n";
        const size_t body_start_len = out.size();

        ctx.set_handler(h);

        // 预览/编辑/导出必须看到缩略程序块里的真实语句并保留首字节结构标记（如 0x6D SwitchBegin）
        // 与被屏蔽行（flags & 0x20），与 easycl/src/cli/source_export.cpp 保持完全同一解码口径；
        // 仅当顺序展开失败（旧/损坏流）时退回按行偏移容错解码。
        std::vector<eobjparse::program::Statement> statements;
        const std::span<const uint8_t> statementStream(h->code.statements.data(),
                                                        h->code.statements.size());
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(statementStream, proj.Charset())) {
            statements = std::move(*expanded);
        } else {
            auto display = eobjparse::program::DecodeHandlerCode(h->code, proj.Charset());
            statements = std::move(display.statements);
        }

        const std::vector<std::string> body_lines =
            easy_lang::format_handler_body(statements, resolver);
        for (const auto& line : body_lines) {
            out += line;
            out.push_back('\n');
        }
        if (out.size() == body_start_len) {
            out += "\n";
        }
    }

    return out;
}

inline std::string format_globals_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr) {
    std::string out = ".版本 2\n\n";
    for (const auto& g : proj.program.globals) {
        if (g.flags & 0x0200u) continue;
        out += ".全局变量 " + clean_field(g.name) + ", " + clean_field(type_name(proj, g.type, sdk));
        out += ", ";
        if (g.flags & 0x0100u) out += "公开";
        out += ", " + clean_field(array_dims_text(g));
        if (!g.remark.empty()) out += ", " + clean_field(g.remark);
        out += "\n";
        append_extended_attributes(out, proj, g.id, 0u, "    ");
    }
    return out;
}

inline std::string format_datatypes_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr) {
    std::string out = ".版本 2\n\n";
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.flags & 0x02u) continue;
        out += ".数据类型 " + clean_field(dt.name);
        out += ", ";
        if (dt.flags & 0x01u) out += "公开";
        if (!dt.remark.empty()) out += ", " + clean_field(dt.remark);
        out += "\n";
        append_extended_attributes(out, proj, dt.id, 0u, "    ");
        for (const auto& m : dt.memberList) {
            out += "    .成员 " + clean_field(m.name) + ", " + clean_field(type_name(proj, m.type, sdk));
            out += ", ";
            if (m.flags & 0x01u) out += "传址";
            out += ", " + clean_field(array_dims_text(m));
            if (!m.remark.empty()) out += ", " + clean_field(m.remark);
            out += "\n";
            append_extended_attributes(out, proj, m.id, dt.id, "        ");
        }
        out += "\n";
    }
    return out;
}

inline std::string format_dll_commands_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr) {
    std::string out = ".版本 2\n\n";
    for (const auto& cmd : proj.program.dllCommands) {
        if (cmd.flags & 0x04u) continue;
        out += ".DLL命令 " + clean_field(cmd.name) + ", " + clean_field(type_name(proj, cmd.returnType, sdk));
        out += ", ";
        if (cmd.IsPublic()) out += "公开";
        if (!cmd.remark.empty()) out += ", " + clean_field(cmd.remark);
        out += "\n";
        append_extended_attributes(out, proj, cmd.id, 0u, "    ");
        out += ".DLL库 " + clean_stmt_text(cmd.library) + "\n";
        out += ".DLL入口 " + clean_stmt_text(cmd.api) + "\n";
        for (const auto& p : cmd.parameterList) {
            out += ".DLL参数 " + clean_field(p.name) + ", " + clean_field(type_name(proj, p.type, sdk));
            out += ", ";
            if (p.flags & 0x02u) out += "传址";
            out += ", ";
            if (p.flags & 0x08u) out += "数组";
            if (!p.remark.empty()) out += ", " + clean_field(p.remark);
            out += "\n";
            append_extended_attributes(out, proj, p.id, cmd.id, "    ");
        }
        out += "\n";
    }
    return out;
}

inline std::string format_constants_source(const eobjparse::Project& proj, edk::ids::ResourceKind kind) {
    std::string out = ".版本 2\n\n";
    const char* dir = (kind == edk::ids::ResourceKind::Picture) ? ".图片资源 " :
                      (kind == edk::ids::ResourceKind::Sound)   ? ".声音资源 " : ".常量 ";
    for (const auto& c : proj.resource.constants) {
        if (c.hidden || c.kind != kind) continue;
        out += dir + clean_field(c.name) + ", " + format_constant_display(c);
        out += ", ";
        if (eobjparse::sections::IsConstantPublic(c.type)) out += "公开";
        if (!c.remark.empty()) out += ", " + clean_field(c.remark);
        out += "\n";
    }
    return out;
}

inline std::string format_resources_source(const eobjparse::Project& proj) {
    std::string out = ".版本 2\n\n";
    for (const auto& c : proj.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        const char* dir = (c.kind == edk::ids::ResourceKind::Sound) ? ".声音资源 " : ".图片资源 ";
        out += dir + clean_field(c.name) + ", " + std::to_string(binary_payload_size(c));
        out += ", ";
        if (eobjparse::sections::IsConstantPublic(c.type)) out += "公开";
        if (!c.remark.empty()) out += ", " + clean_field(c.remark);
        out += "\n";
    }
    return out;
}

// ---- VS 2026 风格支持库与工程信任清单（直接消费 eobjparse::Project） ----------
struct TrustRegistry {
    std::unordered_set<std::string> trusted_guids;
    std::unordered_set<std::string> trusted_project_hashes;
    std::unordered_set<std::string> trusted_binary_hashes;
    std::unordered_map<std::string, std::string> binary_hash_to_guid;

    bool is_builtin_safe(const eobjparse::sections::LibraryDescriptor& lib) const {
        return edk::runtime::from_guid(lib.guid) == edk::runtime::CoreKind::Ert &&
               edk::runtime::matches(to_lower_ascii(lib.file), lib.guid);
    }

    bool is_library_trusted(const eobjparse::sections::LibraryDescriptor& lib) const {
        if (is_builtin_safe(lib)) return true;
        return trusted_guids.count(to_lower_ascii(lib.guid)) != 0;
    }

    bool is_binary_trusted(const std::string& file_sha256) const {
        if (file_sha256.empty()) return false;
        return trusted_binary_hashes.count(to_lower_ascii(file_sha256)) != 0;
    }

    void trust_binary(const std::string& file_sha256, const std::string& guid = {}) {
        const std::string h = to_lower_ascii(file_sha256);
        if (h.empty()) return;
        trusted_binary_hashes.insert(h);
        if (!guid.empty()) {
            const std::string g = to_lower_ascii(guid);
            trusted_guids.insert(g);
            binary_hash_to_guid[h] = g;
        }
    }

    std::vector<eobjparse::sections::LibraryDescriptor> untrusted_libraries(
        const eobjparse::Project& proj) const {
        std::vector<eobjparse::sections::LibraryDescriptor> out;
        for (const auto& lib : proj.program.libraries) {
            if (!is_library_trusted(lib)) out.push_back(lib);
        }
        return out;
    }

    bool needs_trust_prompt(const eobjparse::Project& proj, const std::string& file_sha256) const {
        if (!file_sha256.empty() && trusted_project_hashes.count(file_sha256)) {
            return !untrusted_libraries(proj).empty();
        }
        return true;
    }

    void trust_project(const eobjparse::Project& proj, const std::string& file_sha256) {
        if (!file_sha256.empty()) trusted_project_hashes.insert(file_sha256);
        for (const auto& lib : proj.program.libraries) {
            if (!lib.guid.empty()) trusted_guids.insert(to_lower_ascii(lib.guid));
        }
    }
};

} // namespace ec::core
