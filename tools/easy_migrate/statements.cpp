#include "migration.hpp"
#include "ec_core/ec_formatter.h"
#include "eobjparse/binary_io.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace migrate {
namespace {
using Arg = prog::Argument;
using Token = prog::Token;
using Context = ec::core::detail::FormatContext;
using Command = core::SdkCommandMeta;
using Match = std::expected<const Command*, std::string>;

std::string ascii_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool same_name_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::string_view strip_nul_sv(std::string_view sv) noexcept {
    const size_t pos = sv.find('\0');
    return pos == std::string_view::npos ? sv : sv.substr(0, pos);
}

std::string normalize_pure_comment_text(std::string_view first_utf8, std::string_view second_utf8) {
    std::string_view text = strip_nul_sv(first_utf8);
    while (!text.empty()) {
        const unsigned char ch = static_cast<unsigned char>(text.front());
        if (ch <= 0x20u) {
            text.remove_prefix(1);
        } else if (text.starts_with("\xEF\xBB\xBF") || text.starts_with("\xE3\x80\x80")) {
            text.remove_prefix(3);
        } else {
            break;
        }
    }
    if (!text.empty()) {
        if (text.front() == '\'') {
            text.remove_prefix(1);
        } else if (text.starts_with("\xE2\x80\x99") || text.starts_with("\xE2\x80\x98")) {
            text.remove_prefix(3);
        } else if (text.starts_with("//")) {
            text.remove_prefix(2);
        }
        if (!text.empty() && text.front() == ' ') {
            text.remove_prefix(1);
        }
    }
    const std::string_view tail = strip_nul_sv(second_utf8);
    if (text.empty()) return std::string(tail);
    if (tail.empty()) return std::string(text);
    return std::string(text) + "  ' " + std::string(tail);
}

// Reconnect stale module/declaration/form/control IDs recorded in 可丢失程序段
// (savedNames) to live declarations in the project, matching original e.exe 5.9
// (4F1090 / 4E56F0 / 4E7940) and easycl's SavedReferences.
struct SavedReconnect {
    static constexpr u32 kArrayFlag = 0x20000000u;

    std::unordered_map<u32, const sec::Assembly*> assemblies;
    std::unordered_map<u32, std::vector<const sec::Handler*>> assembly_handlers;
    std::unordered_map<u32, const sec::DataType*> data_types;
    std::unordered_map<u32, const sec::Handler*> handlers;
    std::unordered_map<u32, const sec::DllCommand*> dlls;
    std::unordered_map<u32, const sec::Variable*> globals;
    std::unordered_map<u32, const sec::ResourceConstant*> constants;

    std::unordered_map<std::string, u32> unique_class;
    std::unordered_map<std::string, u32> unique_datatype;
    std::unordered_map<std::string, u32> unique_dll;
    std::unordered_map<std::string, u32> unique_global;
    std::unordered_map<std::string, std::vector<const sec::Handler*>> nonclass_handlers_ci;
    std::map<std::pair<u32, std::string>, u32> constant_by_key;
    std::unordered_map<u32, u32> type_remap;

    static void index_unique(std::unordered_map<std::string, u32>& map, const std::string& name, u32 id) {
        if (name.empty() || !id) return;
        const auto [it, inserted] = map.emplace(name, id);
        if (!inserted && it->second != id) it->second = 0;
    }

    static const sec::Form* form_for_assembly(const Project& p, const sec::Assembly* a) {
        if (!a) return nullptr;
        if (a->owner) {
            if (const auto* f = ec::core::find_form(p, a->owner)) return f;
        }
        for (const auto& f : p.resource.forms) {
            if (f.record.assemblyId == a->id) return &f;
        }
        return nullptr;
    }

    static bool form_has_child(const sec::Form& form, u32 id) {
        return std::ranges::any_of(form.units, [id](const auto& u) { return u.id == id; }) ||
               std::ranges::any_of(form.menus, [id](const auto& m) { return m.id == id; });
    }

    // 4E56F0: ordered case-insensitive first match strictly within one form (units then menus).
    static u32 find_form_child_by_name(const sec::Form& form, std::string_view name) {
        if (name.empty()) return 0;
        for (const auto& u : form.units)
            if (same_name_ci(u.name, name)) return u.id;
        for (const auto& m : form.menus)
            if (same_name_ci(m.name, name)) return m.id;
        return 0;
    }

    void rebuild_index(const Project& p) {
        assemblies.clear();
        assembly_handlers.clear();
        data_types.clear();
        handlers.clear();
        dlls.clear();
        globals.clear();
        constants.clear();
        unique_class.clear();
        unique_datatype.clear();
        unique_dll.clear();
        unique_global.clear();
        nonclass_handlers_ci.clear();
        constant_by_key.clear();
        type_remap.clear();

        for (const auto& a : p.program.assemblies) {
            assemblies.emplace(a.id, &a);
            if (edk::ids::AssemblyKindOf(a.id) == edk::ids::AssemblyKind::Class)
                index_unique(unique_class, a.name, a.id);
        }
        for (const auto& dt : p.program.dataTypes) {
            data_types.emplace(dt.id, &dt);
            index_unique(unique_datatype, dt.name, dt.id);
        }
        for (const auto& h : p.program.handlers) {
            handlers.emplace(h.id, &h);
            assembly_handlers[h.assembly].push_back(&h);
            if (!h.name.empty() && edk::ids::AssemblyKindOf(h.assembly) != edk::ids::AssemblyKind::Class)
                nonclass_handlers_ci[ascii_lower(h.name)].push_back(&h);
        }
        for (const auto& d : p.program.dllCommands) {
            dlls.emplace(d.id, &d);
            index_unique(unique_dll, d.name, d.id);
        }
        for (const auto& g : p.program.globals) {
            globals.emplace(g.id, &g);
            index_unique(unique_global, g.name, g.id);
        }
        for (const auto& c : p.resource.constants) {
            constants.emplace(c.id, &c);
            if (!c.name.empty()) {
                auto [it, inserted] = constant_by_key.emplace(
                    std::pair{edk::ids::KindByte(c.id), c.name}, c.id);
                if (!inserted && it->second != c.id) it->second = 0;
            }
        }
        for (const auto& saved : p.lostProgram.savedNames) {
            if (saved.name.empty()) continue;
            const u32 kind = edk::ids::KindByte(saved.id);
            if (kind == static_cast<u32>(edk::ids::AssemblyKind::Class) && !assemblies.contains(saved.id)) {
                if (auto it = unique_class.find(saved.name); it != unique_class.end() && it->second)
                    type_remap.emplace(saved.id, it->second);
            } else if (kind == (edk::ids::kKindDataType >> edk::ids::kKindShift) && !data_types.contains(saved.id)) {
                if (auto it = unique_datatype.find(saved.name); it != unique_datatype.end() && it->second)
                    type_remap.emplace(saved.id, it->second);
            }
        }
    }

    // Returns remapped type ID (preserving arrayFlag) if stale and uniquely matched, else 0.
    u32 remap_type_id(u32 encoded) const {
        const u32 base = encoded & ~kArrayFlag;
        const auto it = type_remap.find(base);
        if (it == type_remap.end() || !it->second) return 0;
        return (encoded & kArrayFlag) | it->second;
    }

    void reconnect_declarations(Project& p) {
        rebuild_index(p);
        if (!type_remap.empty()) {
            const auto patch_type = [&](u32& encoded) {
                if (const u32 mapped = remap_type_id(encoded)) encoded = mapped;
            };
            const auto patch_vars = [&](std::vector<sec::Variable>& vars) {
                for (auto& v : vars)
                    if (v.decoded) patch_type(v.type);
            };
            patch_vars(p.program.globals);
            for (auto& a : p.program.assemblies) {
                if (a.baseClass && a.baseClass != 0xFFFFFFFFu)
                    if (const auto it = type_remap.find(a.baseClass); it != type_remap.end() && it->second)
                        a.baseClass = it->second;
                patch_vars(a.variableList);
            }
            for (auto& dt : p.program.dataTypes) patch_vars(dt.memberList);
            for (auto& d : p.program.dllCommands) {
                patch_type(d.returnType);
                patch_vars(d.parameterList);
            }
            for (auto& h : p.program.handlers) {
                patch_type(h.resultType);
                patch_vars(h.argumentVariables);
                patch_vars(h.localVariables);
            }
        }
        if (p.program.mainMethod && !handlers.contains(p.program.mainMethod)) {
            if (const u32 mapped = resolve_handler_id(p, p.program.mainMethod, 0, false))
                p.program.mainMethod = mapped;
        }
        for (auto& form : p.resource.forms) {
            for (auto& unit : form.units) {
                for (auto& ev : unit.events) {
                    if (ev.handlerId && !handlers.contains(ev.handlerId))
                        if (const u32 mapped = resolve_handler_id(p, ev.handlerId, form.record.assemblyId, false))
                            ev.handlerId = mapped;
                }
            }
            for (auto& menu : form.menus) {
                if (menu.clickEventHandler && !handlers.contains(menu.clickEventHandler))
                    if (const u32 mapped = resolve_handler_id(p, menu.clickEventHandler, form.record.assemblyId, false))
                        menu.clickEventHandler = mapped;
            }
        }
    }

    // Strict layer-scoped lookup: unique case-insensitive match in `owner`, then
    // (only when `owner` is a Class) walk `baseClass` chain one parent at a time.
    // If a layer itself has >= 2 same-named handlers, mark ambiguous and stop.
    const sec::Handler* find_method(u32 owner, std::string_view name, bool& ambiguous) const {
        ambiguous = false;
        if (!owner || name.empty()) return nullptr;
        std::unordered_set<u32> visited;
        for (u32 cur = owner; cur && cur != 0xFFFFFFFFu && visited.insert(cur).second; ) {
            const sec::Handler* matched = nullptr;
            if (const auto it_list = assembly_handlers.find(cur); it_list != assembly_handlers.end()) {
                for (const auto* h : it_list->second) {
                    if (!same_name_ci(h->name, name)) continue;
                    if (matched) {
                        ambiguous = true;
                        return nullptr;
                    }
                    matched = h;
                }
            }
            if (matched) return matched;
            if (edk::ids::AssemblyKindOf(cur) != edk::ids::AssemblyKind::Class) break;
            const auto it_asm = assemblies.find(cur);
            if (it_asm == assemblies.end()) break;
            cur = it_asm->second->baseClass;
        }
        return nullptr;
    }

    // Strict disambiguation: reconnect ONLY when a unique candidate exists in the
    // owning assembly / class hierarchy, or (for unqualified calls) uniquely across
    // all non-class assemblies. Multi-candidate ambiguity returns 0 so the row
    // degrades cleanly to 0x40 repair with explicit `::` candidate hints.
    u32 resolve_handler_by_name(std::string_view name, u32 owner, bool explicit_receiver) const {
        if (name.empty()) return 0;
        if (owner) {
            bool ambiguous = false;
            if (const auto* m = find_method(owner, name, ambiguous)) return m->id;
            if (ambiguous) return 0;
        }
        if (!explicit_receiver) {
            if (const auto it = nonclass_handlers_ci.find(ascii_lower(name));
                it != nonclass_handlers_ci.end() && it->second.size() == 1)
                return it->second.front()->id;
        }
        return 0;
    }

    std::vector<const sec::Handler*> collect_handler_candidates(std::string_view name, u32 owner,
                                                                bool explicit_receiver) const {
        std::vector<const sec::Handler*> out;
        if (name.empty()) return out;
        if (owner) {
            std::unordered_set<u32> visited;
            for (u32 cur = owner; cur && cur != 0xFFFFFFFFu && visited.insert(cur).second; ) {
                if (const auto it_list = assembly_handlers.find(cur); it_list != assembly_handlers.end()) {
                    for (const auto* h : it_list->second)
                        if (same_name_ci(h->name, name)) out.push_back(h);
                }
                if (!out.empty()) return out;
                if (edk::ids::AssemblyKindOf(cur) != edk::ids::AssemblyKind::Class) break;
                const auto it_asm = assemblies.find(cur);
                if (it_asm == assemblies.end()) break;
                cur = it_asm->second->baseClass;
            }
        }
        if (!explicit_receiver) {
            if (const auto it = nonclass_handlers_ci.find(ascii_lower(name));
                it != nonclass_handlers_ci.end())
                return it->second;
        }
        return out;
    }

    static std::string_view module_name_for_id(const Project& p, u32 id) noexcept {
        const u32 low = edk::ids::Low24(id);
        for (const auto& mod : p.moduleRecords.modules) {
            for (const auto& r : mod.ranges) {
                const u32 start = edk::ids::Low24(r.id);
                if (low >= start && low - start < r.count)
                    return mod.name;
            }
        }
        return {};
    }

    std::string format_ambiguous_handler_hint(const Project& p,
                                              const std::vector<const sec::Handler*>& cands,
                                              u32 caller_assembly) const {
        if (cands.size() < 2) return {};
        std::vector<std::string> order;
        std::unordered_map<std::string, size_t> counts;
        for (const auto* h : cands) {
            if (!h) continue;
            const auto it_asm = assemblies.find(h->assembly);
            const sec::Assembly* a = (it_asm != assemblies.end()) ? it_asm->second : nullptr;
            std::string_view mod_name = module_name_for_id(p, h->id);
            if (mod_name.empty() && a && a->name == "__HIDDEN_TEMP_MOD__")
                mod_name = module_name_for_id(p, a->id);
            std::string ns;
            bool need_public_note = false;
            if (!mod_name.empty()) {
                ns = std::string(mod_name);
            } else if (a && !a->name.empty()) {
                ns = a->name;
                if (a->IsOrdinary() && a->id != caller_assembly && !h->IsPublic())
                    need_public_note = true;
            } else {
                ns = "程序集_" + std::to_string(h->assembly);
            }
            std::string entry = ns + "::" + h->name;
            if (need_public_note) entry += "(需标记公开)";
            if (auto [it, inserted] = counts.emplace(entry, 1u); inserted)
                order.push_back(std::move(entry));
            else
                ++it->second;
        }
        std::string list;
        for (const auto& entry : order) {
            if (!list.empty()) list += ", ";
            list += entry;
            if (const size_t n = counts[entry]; n > 1)
                list += " (×" + std::to_string(n) + ")";
        }
        return "存在多个同名子程序候选，请使用 程序集名::子程序名 指定：" + list;
    }

    // 4F1090: stale form ID (0x52xxxxxx) reconnected by saved name (case-insensitive first match).
    u32 resolve_form_id(const Project& p, u32 id) const {
        if ((id & 0x0F000000u) != 0x02000000u || ec::core::find_form(p, id)) return 0;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        for (const auto& f : p.resource.forms)
            if (same_name_ci(f.name, saved->name)) return f.id;
        return 0;
    }

    // 4F1090 / 4E56F0: unqualified unit reference in current form assembly.
    //  - 0x06xxxxxx (scope == 0): unconditionally maps to current form's units[0].id.
    //  - 0x16xxxxxx / 0x26xxxxxx: if missing on current form, reconnect strictly within current form.
    // Returns replacement ID when rewritten, or 0 if already live / unresolvable.
    u32 resolve_unit_in_form(const Project& p, const sec::Form* form, u32 id) const {
        if (!form || (id & 0x0F000000u) != 0x06000000u) return 0;
        if ((id & 0xF0000000u) == 0u) {
            if (!form->units.empty()) {
                const u32 root_id = form->units.front().id;
                return root_id != id ? root_id : 0u;
            }
            return 0;
        }
        if (form_has_child(*form, id)) return 0;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        return find_form_child_by_name(*form, saved->name);
    }

    // 4F1090 / 4E56F0: cross-form 0x39 child control/menu access strictly within `form`.
    u32 resolve_form_child_member(const Project& p, const sec::Form& form, u32 id) const {
        if ((id & 0x0F000000u) != 0x06000000u || form_has_child(form, id)) return 0;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        return find_form_child_by_name(form, saved->name);
    }

    static const sec::Assembly* assembly_for_form(const Project& p, const sec::Form& form) {
        if (form.record.assemblyId) {
            if (const auto* a = p.program.FindAssembly(form.record.assemblyId)) return a;
        }
        for (const auto& a : p.program.assemblies) {
            if (a.owner == form.id) return &a;
        }
        return nullptr;
    }

    // Form.AssemblyVariable (0x15xxxxxx): live match or case-insensitive unique reconnect
    // strictly within `form`'s owning window assembly (matching SavedReferences / 4F1090).
    static const sec::Variable* resolve_form_assembly_var(const Project& p, const sec::Form& form, u32 id) {
        if (edk::ids::KindByte(id) != (edk::ids::kKindAssemblyVariable >> edk::ids::kKindShift))
            return nullptr;
        const auto* owner_asm = assembly_for_form(p, form);
        if (!owner_asm) return nullptr;
        for (const auto& v : owner_asm->variableList)
            if (v.id == id) return &v;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return nullptr;
        const sec::Variable* matched = nullptr;
        for (const auto& v : owner_asm->variableList) {
            if (!same_name_ci(v.name, saved->name)) continue;
            if (matched) return nullptr;  // ambiguous
            matched = &v;
        }
        return matched;
    }

    bool is_ambiguous_dll(std::string_view name) const {
        if (name.empty()) return false;
        const auto it = unique_dll.find(std::string(name));
        return it != unique_dll.end() && it->second == 0;
    }

    bool is_ambiguous_global(std::string_view name) const {
        if (name.empty()) return false;
        const auto it = unique_global.find(std::string(name));
        return it != unique_global.end() && it->second == 0;
    }

    bool is_ambiguous_constant(u32 id, std::string_view name) const {
        if (name.empty()) return false;
        const auto it = constant_by_key.find({edk::ids::KindByte(id), std::string(name)});
        return it != constant_by_key.end() && it->second == 0;
    }

    u32 resolve_handler_id(const Project& p, u32 id, u32 owner, bool explicit_receiver) const {
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        return resolve_handler_by_name(saved->name, owner, explicit_receiver);
    }

    u32 resolve_dll_id(const Project& p, u32 id) const {
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        const auto it = unique_dll.find(saved->name);
        return (it != unique_dll.end() && it->second) ? it->second : 0;
    }

    u32 resolve_global_by_name(std::string_view name) const {
        if (name.empty()) return 0;
        const auto it = unique_global.find(std::string(name));
        return (it != unique_global.end() && it->second) ? it->second : 0;
    }

    u32 resolve_global_id(const Project& p, u32 id) const {
        if (edk::ids::KindByte(id) != (edk::ids::kKindVariable >> edk::ids::kKindShift) || globals.contains(id))
            return 0;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        return resolve_global_by_name(saved->name);
    }

    u32 resolve_constant_id(const Project& p, u32 id) const {
        if (constants.contains(id)) return 0;
        const auto* saved = p.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        const auto it = constant_by_key.find({edk::ids::KindByte(id), saved->name});
        return (it != constant_by_key.end() && it->second) ? it->second : 0;
    }

    u32 resolve_member_on_remapped_owner(const Project& p, u32 new_owner, u32 old_member_id) const {
        const auto it = data_types.find(new_owner & ~kArrayFlag);
        if (it == data_types.end()) return 0;
        for (const auto& m : it->second->memberList)
            if (m.id == old_member_id) return m.id;
        const auto* saved = p.lostProgram.FindSavedName(old_member_id);
        if (!saved || saved->name.empty()) return 0;
        u32 matched = 0;
        for (const auto& m : it->second->memberList) {
            if (m.name != saved->name) continue;
            if (matched) return 0; // ambiguous
            matched = m.id;
        }
        return matched;
    }
};

struct CallHeader {
    size_t comment;
    size_t tokens;
};

std::expected<CallHeader, std::string> header(std::span<const u8> raw) {
    if (raw.size() < prog::kCallFixedHeaderBytes + 2)
        return std::unexpected("调用头部不完整。");
    const auto first = eobjparse::ReadU32At(raw, prog::kCallFirstTextLenOffset);
    if (first > raw.size() - prog::kCallFixedHeaderBytes - 2)
        return std::unexpected("语句文本字段超出记录。");
    const auto comment = prog::kCallFirstTextDataOffset + first;
    const auto length = eobjparse::ReadU32At(raw, comment);
    if (length > raw.size() - comment - 6)
        return std::unexpected("语句注释字段超出记录。");
    return CallHeader{comment, comment + 4 + length};
}

// On-demand extension FNE metadata loader used ONLY when a statement degrades to
// pending text and references a third-party library slot whose metadata was not
// loaded during core-only conversion. Never modifies report.loaded ("resolved").
struct LazyExtSdk {
    const Project& project;
    const core::SdkMetadataIndex& base_sdk;
    const ExtSearchPaths* search_paths = nullptr;
    core::SdkMetadataIndex enriched_sdk;
    bool initialized = false;
    bool core_loaded = false;
    std::unique_ptr<app::EdkFneHost> host;
    std::unordered_set<u16> attempted_slots;
    std::unordered_set<u16> loaded_slots;

    void ensure_init() {
        if (initialized) return;
        initialized = true;
        enriched_sdk = base_sdk;
    }

    bool ensure_host() {
        if (core_loaded) return true;
        if (!search_paths || search_paths->legacy_core_dir.empty()) return false;
        // Core runtime (krnln.fne) must ONLY come from the explicit trusted legacy_core_dir,
        // structurally impossible for target_dir or project_dir to supply krnln.fne.
        std::error_code ec;
        const auto home = fs::canonical(search_paths->legacy_core_dir, ec);
        if (ec || !fs::is_directory(home, ec)) return false;
        const auto core_found = edk::pkg::find_fne_in_root(home, "krnln.fne", "win32");
        if (core_found.empty()) return false;
        const auto core_path = fs::canonical(core_found, ec);
        if (ec || !path_is_within(home, core_path)) return false;
        auto h = std::make_unique<app::EdkFneHost>();
        std::string err;
        if (h->load_core_library(utf8(core_path), err)) {
            host = std::move(h);
            core_loaded = true;
            return true;
        }
        return false;
    }

    bool has_slot_loaded(u16 slot) const {
        if (slot == 0 || loaded_slots.contains(slot)) return true;
        return std::ranges::any_of(base_sdk.commands(), [slot](const auto& c) { return c.library_slot == slot; }) ||
               std::ranges::any_of(base_sdk.types(), [slot](const auto& t) { return t.library_slot == slot; }) ||
               std::ranges::any_of(base_sdk.constants(), [slot](const auto& c) { return c.library_slot == slot; });
    }

    // Attempts to load metadata for each referenced extension slot; returns slots still unloaded.
    std::vector<u16> resolve_slots(const std::unordered_set<u16>& slots) {
        std::vector<u16> unloaded;
        for (const u16 slot : slots) {
            if (slot == 0 || slot >= project.program.libraries.size()) continue;
            if (has_slot_loaded(slot)) continue;
            if (attempted_slots.insert(slot).second && search_paths && !search_paths->dirs.empty()) {
                const auto& ref = project.program.libraries[slot];
                const auto candidates = find_extension_library_candidates(ref.file, ref.guid, search_paths->dirs);
                if (!candidates.empty() && ensure_host()) {
                    ensure_init();
                    for (const auto& abs : candidates) {
                        const std::string hash = sha256(abs);
                        if (hash.empty()) continue;
                        auto& scanned = host->scanned_libraries_mut();
                        const size_t pos = scanned.size();
                        app::FneLibrarySummary entry{};
                        entry.file_name = utf8(abs.filename());
                        entry.path_utf8 = utf8(abs);
                        entry.loaded_slot = 0xFFFFu;
                        scanned.push_back(std::move(entry));
                        std::string err;
                        if (!host->load_authorized_library_slot(pos, slot, hash, err))
                            continue;
                        const auto& loaded = host->scanned_libraries()[pos];
                        if (!extension_guid_matches(ref.file, ref.guid, loaded.file_name, loaded.guid)) {
                            host->unload_library_slot(slot);
                            continue;
                        }
                        if (host->populate_library_metadata(slot, enriched_sdk, project.Charset())) {
                            loaded_slots.insert(slot);
                            break;
                        }
                        host->unload_library_slot(slot);
                    }
                }
            }
            if (!has_slot_loaded(slot)) unloaded.push_back(slot);
        }
        return unloaded;
    }

    const core::SdkMetadataIndex* active_sdk() const {
        return loaded_slots.empty() ? &base_sdk : &enriched_sdk;
    }
};

struct Resolver {
    const Context& ctx;
    const Environment* target;
    const sec::Handler& handler;
    Report& report;
    const SavedReconnect& reconnect;
    LazyExtSdk* lazy_ext = nullptr;
    const sec::Assembly* current_assembly = nullptr;
    const sec::Form* current_form = nullptr;
    std::unordered_map<u32, u32> var_types;
    std::unordered_set<u32> live_var_ids;
    std::unordered_set<u32> inherited_var_ids;
    std::unordered_map<u32, const Arg*> nested_receivers;
    std::unordered_map<u32, u32> reconnected_nested;
    u32 row_offset = 0;
    u32 offset = 0;
    bool is_module = false;
    bool is_class_handler = false;
    bool complete = true;
    bool has_extension = false;
    std::unordered_set<u16> extension_slots;
    std::vector<std::string> degrade_reasons;
    std::unordered_map<u32, std::string> fallback_sym_names;
    std::unordered_map<u32, std::string> fallback_member_names;

    void reset_row_state() {
        complete = true;
        has_extension = false;
        extension_slots.clear();
        degrade_reasons.clear();
        fallback_sym_names.clear();
        fallback_member_names.clear();
    }

    void note_extension_slot(u16 slot) {
        has_extension = true;
        if (slot) extension_slots.insert(slot);
    }

    void mark_degraded(std::string reason, u32 missing_id = 0, bool is_member = false, u32 member_owner = 0) {
        complete = false;
        if (!reason.empty() && std::ranges::find(degrade_reasons, reason) == degrade_reasons.end())
            degrade_reasons.push_back(std::move(reason));
        if (!missing_id || saved_name(missing_id)) return;
        if (is_member) {
            if (!fallback_member_names.contains(missing_id)) {
                std::string resolved;
                if (member_owner && ctx.sdk) {
                    if (edk::ids::IsWindowUnitId(member_owner))
                        resolved = ctx.sdk->resolve_property_name(0x00010001u, missing_id);
                    else if (edk::ids::IsMenuItemId(member_owner))
                        resolved = ctx.sdk->resolve_property_name(edk::ids::kFormMenuDataType, missing_id);
                }
                fallback_member_names.emplace(
                    missing_id, resolved.empty() ? ("原成员_" + std::to_string(missing_id)) : std::move(resolved));
            }
        } else {
            fallback_sym_names.try_emplace(missing_id, "原符号_" + std::to_string(missing_id));
        }
    }

    void init_var_types(const sec::Assembly* asm_cur) {
        current_assembly = asm_cur;
        is_module = ctx.proj.systemInfo.fileType == sec::FileType::Module;
        is_class_handler = asm_cur && asm_cur->IsClass();
        current_form = SavedReconnect::form_for_assembly(ctx.proj, asm_cur);
        var_types.clear();
        live_var_ids.clear();
        inherited_var_ids.clear();
        for (const auto& g : ctx.proj.program.globals) {
            var_types.emplace(g.id, g.type);
            live_var_ids.insert(g.id);
        }
        for (const auto& a : ctx.proj.program.assemblies)
            live_var_ids.insert(a.id);
        std::unordered_set<u32> visited_asm;
        for (const sec::Assembly* cur = asm_cur; cur && visited_asm.insert(cur->id).second; ) {
            for (const auto& v : cur->variableList) {
                var_types.emplace(v.id, v.type);
                live_var_ids.insert(v.id);
                if (cur != asm_cur && !v.name.empty())
                    inherited_var_ids.insert(v.id);
            }
            if (!cur->IsClass() || !cur->baseClass || cur->baseClass == 0xFFFFFFFFu)
                break;
            cur = ctx.proj.program.FindAssembly(cur->baseClass);
        }
        for (const auto& v : handler.argumentVariables) {
            var_types.emplace(v.id, v.type);
            live_var_ids.insert(v.id);
        }
        for (const auto& v : handler.localVariables) {
            var_types.emplace(v.id, v.type);
            live_var_ids.insert(v.id);
        }
        for (const auto& form : ctx.proj.resource.forms) {
            live_var_ids.insert(form.id);
            for (const auto& u : form.units) live_var_ids.insert(u.id);
            for (const auto& m : form.menus) live_var_ids.insert(m.id);
        }
    }

    void index_nested_receivers(const prog::Statement& st) {
        nested_receivers.clear();
        reconnected_nested.clear();
        row_offset = st.offset;
        const auto visit = [&](const auto& self, const Arg& a) -> void {
            if (prog::IsAbsentArgument(a)) return;
            if (a.kind == Arg::Kind::Call && a.callOffset >= st.offset && !a.receiver.empty())
                nested_receivers.emplace(a.callOffset - st.offset, &a.receiver.front());
            for (const auto* list : {&a.receiver, &a.args, &a.accessors})
                for (const auto& child : *list) self(self, child);
        };
        visit(visit, st.receiver);
        for (const auto& a : st.arguments) visit(visit, a);
    }

    enum class ScopeMatch { None, Unique, Ambiguous };

    static ScopeMatch find_unique_var(const std::vector<sec::Variable>& vars,
                                      std::string_view var_name, u32& out_id) noexcept {
        u32 matched = 0;
        for (const auto& v : vars) {
            if (v.name != var_name) continue;
            if (matched && matched != v.id) return ScopeMatch::Ambiguous;
            matched = v.id;
        }
        if (!matched) return ScopeMatch::None;
        out_id = matched;
        return ScopeMatch::Unique;
    }

    bool is_ambiguous_lexical_var(std::string_view var_name) const {
        if (var_name.empty()) return false;
        u32 dummy = 0;
        if (const auto m = find_unique_var(handler.localVariables, var_name, dummy); m != ScopeMatch::None)
            return m == ScopeMatch::Ambiguous;
        if (const auto m = find_unique_var(handler.argumentVariables, var_name, dummy); m != ScopeMatch::None)
            return m == ScopeMatch::Ambiguous;
        std::unordered_set<u32> visited_asm;
        for (const sec::Assembly* cur = current_assembly; cur && visited_asm.insert(cur->id).second; ) {
            if (const auto m = find_unique_var(cur->variableList, var_name, dummy); m != ScopeMatch::None)
                return m == ScopeMatch::Ambiguous;
            if (!cur->IsClass() || !cur->baseClass || cur->baseClass == 0xFFFFFFFFu)
                break;
            cur = ctx.proj.program.FindAssembly(cur->baseClass);
        }
        return reconnect.is_ambiguous_global(var_name);
    }

    // Match original e.exe (0x4F1B30 FrontReconnectStoredHandler59) 4-level lexical scope priority:
    //   1) handler.localVariables
    //   2) handler.argumentVariables
    //   3) current_assembly->variableList (if Class, walk baseClass chain derived -> base)
    //   4) ctx.proj.program.globals
    u32 resolve_reference_id(u32 id) const {
        if ((id & 0x0F000000u) == 0x02000000u)
            return reconnect.resolve_form_id(ctx.proj, id);
        if ((id & 0x0F000000u) == 0x06000000u)
            return reconnect.resolve_unit_in_form(ctx.proj, current_form, id);
        if (id == prog::kCallResultReferenceId ||
            edk::ids::GroupType(id) != edk::ids::kKindVariable ||
            live_var_ids.contains(id))
            return 0;

        const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
        if (!saved || saved->name.empty()) return 0;
        const std::string_view var_name = saved->name;

        u32 matched = 0;
        if (const auto m = find_unique_var(handler.localVariables, var_name, matched); m != ScopeMatch::None)
            return m == ScopeMatch::Unique ? matched : 0u;
        if (const auto m = find_unique_var(handler.argumentVariables, var_name, matched); m != ScopeMatch::None)
            return m == ScopeMatch::Unique ? matched : 0u;

        std::unordered_set<u32> visited_asm;
        for (const sec::Assembly* cur = current_assembly; cur && visited_asm.insert(cur->id).second; ) {
            if (const auto m = find_unique_var(cur->variableList, var_name, matched); m != ScopeMatch::None)
                return m == ScopeMatch::Unique ? matched : 0u;
            if (!cur->IsClass() || !cur->baseClass || cur->baseClass == 0xFFFFFFFFu)
                break;
            cur = ctx.proj.program.FindAssembly(cur->baseClass);
        }

        return reconnect.resolve_global_by_name(var_name);
    }

    u32 resolve_receiver_type(const Arg& recv, int depth = 0) const {
        if (depth > 32 || prog::IsAbsentArgument(recv)) return 0;
        u32 cur_type = 0;
        if (recv.kind == Arg::Kind::Variable) {
            u32 vid = recv.id;
            if (const u32 remapped = resolve_reference_id(vid)) vid = remapped;
            if (const auto it = var_types.find(vid); it != var_types.end())
                cur_type = it->second & ~SavedReconnect::kArrayFlag;
            else if ((vid & 0x0F000000u) == 0x02000000u) {
                if (const auto* f = ec::core::find_form(ctx.proj, vid))
                    cur_type = f->record.assemblyId;
            } else if ((vid & 0xFF000000u) == 0x06000000u && current_form && !current_form->units.empty() &&
                       vid == current_form->units.front().id) {
                cur_type = current_form->record.assemblyId ? current_form->record.assemblyId : handler.assembly;
            } else if (is_module && is_class_handler && (vid & 0xF0000000u) == 0x20000000u)
                cur_type = handler.assembly;
        } else if (recv.kind == Arg::Kind::Call && recv.library == prog::CallLibrary::kUserSubprogram) {
            const sec::Handler* h = ctx.proj.program.FindHandler(recv.command);
            if (!h) {
                const bool has_r = !recv.receiver.empty();
                const u32 owner = has_r ? resolve_receiver_type(recv.receiver.front(), depth + 1) : handler.assembly;
                if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, recv.command, owner, has_r))
                    h = ctx.proj.program.FindHandler(mapped);
            }
            if (h) cur_type = h->resultType & ~SavedReconnect::kArrayFlag;
        }
        for (const auto& acc : recv.accessors) {
            if (acc.kind == Arg::Kind::Index) continue;
            if (acc.kind != Arg::Kind::Member) {
                cur_type = 0;
                break;
            }
            u32 owner = acc.owner & ~SavedReconnect::kArrayFlag;
            const u32 remapped_owner = reconnect.remap_type_id(owner);
            if (remapped_owner) owner = remapped_owner;
            if (!owner) owner = cur_type;
            if ((owner & 0x0F000000u) == 0x02000000u) {
                const sec::Form* form_owner = ec::core::find_form(ctx.proj, owner);
                if (!form_owner) {
                    if (const u32 remapped_form = reconnect.resolve_form_id(ctx.proj, owner))
                        form_owner = ec::core::find_form(ctx.proj, remapped_form);
                }
                if (form_owner) {
                    if (const auto* live_var = SavedReconnect::resolve_form_assembly_var(ctx.proj, *form_owner, acc.id)) {
                        cur_type = live_var->type & ~SavedReconnect::kArrayFlag;
                        if (const u32 mapped = reconnect.remap_type_id(cur_type)) cur_type = mapped;
                        continue;
                    }
                    if ((acc.id & 0x0F000000u) == 0x06000000u) {
                        u32 live_child = SavedReconnect::form_has_child(*form_owner, acc.id)
                            ? acc.id
                            : reconnect.resolve_form_child_member(ctx.proj, *form_owner, acc.id);
                        u32 dt = 0;
                        if (live_child) {
                            for (const auto& u : form_owner->units)
                                if (u.id == live_child) { dt = u.dataType; break; }
                            if (!dt) {
                                for (const auto& m : form_owner->menus)
                                    if (m.id == live_child) { dt = m.dataType; break; }
                            }
                        }
                        if (dt) {
                            cur_type = dt & ~SavedReconnect::kArrayFlag;
                            continue;
                        }
                    }
                }
                cur_type = 0;
                break;
            }
            if (edk::ids::AssemblyKindOf(owner) == edk::ids::AssemblyKind::Class) {
                const sec::Variable* matched_var = nullptr;
                std::unordered_set<u32> visited_cls;
                for (u32 cur_cls = owner; cur_cls && cur_cls != 0xFFFFFFFFu && visited_cls.insert(cur_cls).second; ) {
                    const auto it_asm = reconnect.assemblies.find(cur_cls);
                    if (it_asm == reconnect.assemblies.end()) break;
                    for (const auto& v : it_asm->second->variableList) {
                        if (v.id == acc.id) { matched_var = &v; break; }
                    }
                    if (matched_var) break;
                    cur_cls = it_asm->second->baseClass;
                }
                if (!matched_var) {
                    cur_type = 0;
                    break;
                }
                cur_type = matched_var->type & ~SavedReconnect::kArrayFlag;
                if (const u32 mapped = reconnect.remap_type_id(cur_type)) cur_type = mapped;
                continue;
            }
            const auto it_dt = reconnect.data_types.find(owner);
            if (it_dt == reconnect.data_types.end()) {
                cur_type = 0;
                break;
            }
            u32 member_id = acc.id;
            if (remapped_owner)
                if (const u32 mapped = reconnect.resolve_member_on_remapped_owner(ctx.proj, owner, acc.id))
                    member_id = mapped;
            const auto it_m = std::ranges::find(it_dt->second->memberList, member_id, &sec::Variable::id);
            if (it_m == it_dt->second->memberList.end()) {
                cur_type = 0;
                break;
            }
            cur_type = it_m->type & ~SavedReconnect::kArrayFlag;
        }
        if (const u32 mapped = reconnect.remap_type_id(cur_type)) cur_type = mapped;
        return cur_type;
    }

    bool provider(u16 source_slot, u16 new_slot) const {
        return source_slot == new_slot || (source_slot == 0 && new_slot < target->libraries.size() &&
            ids::matches(target->libraries[new_slot].guid, edk::abi::kWin32LibraryGuid));
    }

    bool same_type(u32 from, u32 to) const {
        if ((from ^ to) & 0x20000000u) return false;
        const u32 from_id = from & ~0x20000000u;
        const u32 to_id = to & ~0x20000000u;
        const auto* a = ctx.sdk->find_type_by_id(from_id);
        const auto* b = target->sdk.find_type_by_id(to_id);
        if (!a && !b) return from == to;
        if (a && b && provider(a->library_slot, b->library_slot) && a->name == b->name)
            return true;
        // Win32's metadata keeps a few property value types on the old core
        // slot even though the named type itself moved to the appended Win32
        // library. The numeric ID then resolves to an unnamed ERT placeholder.
        // Only fall back when `to` is actually that unnamed ERT placeholder
        // matching `from`'s slot ordinal.
        if (a && !a->name.empty() && b && b->name.empty() &&
            edk::abi::HasFlag(b->state, edk::abi::DataTypeState::Error) &&
            b->library_slot == 0 && (to_id & 0xFFFFu) == (from_id & 0xFFFFu)) {
            for (const auto& t : target->sdk.types()) {
                if (!t.name.empty() && t.name == a->name &&
                    provider(a->library_slot, t.library_slot) &&
                    !edk::abi::HasFlag(t.state, edk::abi::DataTypeState::Error) &&
                    (t.type_id & 0xFFFFu) == (to_id & 0xFFFFu))
                    return true;
            }
        }
        return false;
    }

    bool signature(const Command& a, const Command& b) const {
        if (a.arg_count < 0 || b.arg_count < a.arg_count ||
            a.args.size() != static_cast<size_t>(a.arg_count) ||
            b.args.size() != static_cast<size_t>(b.arg_count) ||
            a.syntax_key != b.syntax_key || !same_type(a.return_type, b.return_type)) return false;
        if (b.args.size() > a.args.size()) {
            // Variadic legacy commands repeat their last parameter; appending new trailing parameters would shift arity.
            if (edk::abi::HasFlag(a.state, edk::abi::CommandState::AllowAppendNewArg)) return false;
            for (size_t i = a.args.size(); i < b.args.size(); ++i) {
                const auto st = static_cast<edk::abi::ArgState>(b.args[i].state);
                if (!edk::abi::HasFlag(st, edk::abi::ArgState::DefaultValueEmpty) ||
                    edk::abi::HasFlag(st, edk::abi::ArgState::HasDefaultValue))
                    return false;
            }
        }
        for (size_t i = 0; i < a.args.size(); ++i) {
            if (!same_type(a.args[i].type, b.args[i].type) || a.args[i].state != b.args[i].state) return false;
        }
        return true;
    }

    static bool belongs(const core::SdkTypeMeta& type, const Command& cmd) {
        return type.library_slot == cmd.library_slot &&
            std::ranges::find(type.method_cmd_ids, cmd.command_id) != type.method_cmd_ids.end();
    }

    bool same_owner(const Command& a, const Command& b) const {
        for (const auto& old : ctx.sdk->types()) {
            if (!belongs(old, a)) continue;
            if (const auto resolved = resolve_type(old, *target)) {
                if (belongs(**resolved, b)) return true;
                continue;
            }
            for (const auto& t : target->sdk.types())
                if (belongs(t, b) && old.name == t.name) return true;
        }
        return false;
    }

    bool saved_name(u32 id) const {
        const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
        return saved && !saved->name.empty();
    }

    // The formatting context receives saved names for pending text. Keep this
    // binding check on current declarations so a deleted member is never
    // mistaken for a live one just because its historical name is cached.
    bool current_member(u32 owner, u32 id) const {
        const auto base = owner & ~0x20000000u;
        for (const auto& type : ctx.proj.program.dataTypes)
            if ((type.id & ~0x20000000u) == base &&
                std::ranges::any_of(type.memberList, [id](const auto& member) { return member.id == id; }))
                return true;
        if (is_module) {
            std::unordered_set<u32> visited;
            for (const sec::Assembly* a = ctx.proj.program.FindAssembly(base); a && visited.insert(a->id).second; ) {
                if (std::ranges::any_of(a->variableList, [id](const auto& v) { return v.id == id; }))
                    return true;
                if (!a->IsClass() || !a->baseClass || a->baseClass == 0xFFFFFFFFu)
                    break;
                a = ctx.proj.program.FindAssembly(a->baseClass);
            }
        }
        return ctx.find_sym_name(id) != nullptr;
    }

    // A window/form member access is encoded with the form ID (or a unit ID),
    // while SDK metadata is keyed by the unit's data type. Source export and
    // semantic checking already perform this mapping; migration must use it
    // too before the member can be renamed and rewritten for the target SDK.
    const core::SdkTypeMeta* source_type(u32 owner) const {
        if (const auto* type = ctx.sdk->find_type_by_id(owner)) return type;
        for (const auto& form : ctx.proj.resource.forms) {
            u32 dataType = 0;
            if (form.id == owner) {
                if (!form.units.empty()) dataType = form.units.front().dataType;
            } else {
                for (const auto& unit : form.units)
                    if (unit.id == owner) { dataType = unit.dataType; break; }
                if (!dataType)
                    for (const auto& menu : form.menus)
                        if (menu.id == owner) { dataType = menu.dataType; break; }
            }
            if (dataType) return ctx.sdk->find_type_by_id(dataType);
        }
        return nullptr;
    }

    Match call(u16 slot, u32 id, bool method, const Arg* receiver = nullptr, u32* resolved_id = nullptr) {
        if (resolved_id) *resolved_id = id;
        if (slot == prog::CallLibrary::kUserSubprogram) {
            const auto* h = ctx.proj.program.FindHandler(id);
            if (!h || (!is_module && h->name.empty())) {
                const u32 owner = method ? (receiver ? resolve_receiver_type(*receiver) : 0u) : handler.assembly;
                if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, id, owner, method)) {
                    if (resolved_id) *resolved_id = mapped;
                    return nullptr;
                }
                const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                std::string reason = "未找到子程序 " + std::to_string(id);
                if (saved && !saved->name.empty()) {
                    const auto cands = reconnect.collect_handler_candidates(saved->name, owner, method);
                    if (cands.size() >= 2)
                        reason += "（" + saved->name + "，" +
                                  reconnect.format_ambiguous_handler_hint(ctx.proj, cands, handler.assembly) + "）";
                    else
                        reason += "（" + saved->name + "）";
                }
                mark_degraded(std::move(reason), id, false);
                return nullptr;
            }
            return nullptr;
        }
        if (slot == prog::CallLibrary::kDllCommand) {
            const auto* d = ec::core::find_dll_command(ctx.proj, id);
            if (!d || (!is_module && d->name.empty())) {
                if (const u32 mapped = reconnect.resolve_dll_id(ctx.proj, id)) {
                    if (resolved_id) *resolved_id = mapped;
                    return nullptr;
                }
                const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                std::string reason = "未找到 DLL 声明 " + std::to_string(id);
                if (saved && !saved->name.empty()) {
                    if (reconnect.is_ambiguous_dll(saved->name))
                        reason += "（" + saved->name + "，存在多个同名候选，无法自动重连）";
                    else
                        reason += "（" + saved->name + "）";
                }
                mark_degraded(std::move(reason), id, false);
                return nullptr;
            }
            return nullptr;
        }
        if (slot && slot < ctx.proj.program.libraries.size()) {
            note_extension_slot(slot);
            return nullptr;
        }
        const auto* source = ctx.sdk->find_command_by_id(slot, id);
        if (!source || source->name.empty()) {
            mark_degraded("旧库命令不可识别，库位 " + std::to_string(slot) + "，编号 " + std::to_string(id));
            return nullptr;
        }
        if (!target) return nullptr;
        const Command* dest = nullptr;
        bool different_signature = false;
        for (const auto& cmd : target->sdk.commands()) {
            if (cmd.name != source->name || (cmd.category == -1) != (source->category == -1) ||
                (!source->hidden && cmd.hidden) || edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Error))
                continue;
            if (method && !same_owner(*source, cmd)) continue;
            if (!provider(slot, cmd.library_slot)) {
                mark_degraded("存在其他库的同名命令，需要明确限定来源：" + source->name);
                return nullptr;
            }
            // A type can have a constructor and an ordinary method with the same name.
            if (!signature(*source, cmd)) {
                different_signature = true;
                continue;
            }
            if (dest) {
                mark_degraded("目标命令来源不唯一：" + source->name);
                return nullptr;
            }
            dest = &cmd;
        }
        if (!dest && different_signature) {
            mark_degraded("目标命令签名已变：" + source->name);
            return nullptr;
        }
        if (!dest)
            mark_degraded("缺少目标命令，已保留源码：" + source->name);
        return dest;
    }

    // Walk a decoded call in wire order. Only the fixed-width library references
    // change. Leave declaration IDs, async flags, literal bytes and comments intact.
    Result relocate(std::span<const u8> raw, size_t start, eobjparse::ByteWriter& out) {
        using eobjparse::ReadU32At;
        for (size_t at = start; at < raw.size();) {
            const auto token = static_cast<Token>(raw[at]);
            const size_t remaining = raw.size() - at;
            size_t size = 1;
            switch (token) {
            case Token::CallExpression:
            case Token::CallExpressionVariant: {
                if (prog::IsEmptyCallPlaceholder(raw, at)) {
                    out.Raw(raw.subspan(at, 19));
                    at += 19;
                    continue;
                }
                const auto nested = header(raw.subspan(at));
                if (!nested) return std::unexpected(nested.error());
                size = nested->tokens;
                const auto slot = eobjparse::ReadU16At(raw, at + prog::kCallLibraryOffset);
                const auto cmd = ReadU32At(raw, at + prog::kCallCommandOffset);
                const bool has_recv = raw[at + size] != prog::TokenByte(Token::NoCallTarget);
                const Arg* recv = nullptr;
                if (has_recv) {
                    if (const auto it = nested_receivers.find(static_cast<u32>(at)); it != nested_receivers.end())
                        recv = it->second;
                }
                u32 resolved_cmd = cmd;
                auto dest = call(slot, cmd, has_recv, recv, &resolved_cmd);
                if (!dest) return std::unexpected(dest.error());
                if (*dest || resolved_cmd != cmd) {
                    out.U8(raw[at]);
                    out.U32(*dest ? (*dest)->command_id : resolved_cmd);
                    out.U16(*dest ? (*dest)->library_slot : slot);
                    out.Raw(raw.subspan(at + prog::kCallFlagsOffset, size - prog::kCallFlagsOffset));
                    if (resolved_cmd != cmd) reconnected_nested[static_cast<u32>(at)] = resolved_cmd;
                    at += size;
                    continue;
                }
                break;
            }
            case Token::ProjectConstant: {
                if (remaining < 5) return std::unexpected("工程常量引用不完整。");
                size = 5;
                const auto id = ReadU32At(raw, at + 1);
                if (!ec::core::find_constant(ctx.proj, id)) {
                    if (const u32 mapped = reconnect.resolve_constant_id(ctx.proj, id)) {
                        out.U8(raw[at]);
                        out.U32(mapped);
                        at += 5;
                        continue;
                    }
                }
                break;
            }
            case Token::SubprogramAddress: {
                if (remaining < 5) return std::unexpected("子程序指针引用不完整。");
                size = 5;
                const auto id = ReadU32At(raw, at + 1);
                if (!ctx.proj.program.FindHandler(id)) {
                    if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, id, handler.assembly, false)) {
                        out.U8(raw[at]);
                        out.U32(mapped);
                        at += 5;
                        continue;
                    }
                }
                break;
            }
            case Token::LibraryConstant: {
                if (remaining < 5) return std::unexpected("库常量引用不完整。");
                const auto id = ReadU32At(raw, at + 1);
                // Constants store slot + 1 in the low word, unlike data types.
                const auto key = id & 0xffffu;
                if (key > 1 && key <= ctx.proj.program.libraries.size() && (id >> 16)) {
                    note_extension_slot(static_cast<u16>(key - 1));
                    size = 5;
                    break;
                }
                const auto& constants = ctx.sdk->constants();
                const auto source = std::ranges::find(constants, id, &core::SdkConstMeta::encoded_id);
                if (source == constants.end() || source->name.empty()) {
                    mark_degraded("旧库常量不可识别：" + std::to_string(id));
                    size = 5;
                    break;
                }
                const auto& name = source->name;
                const core::SdkConstMeta* dest = nullptr;
                if (target) {
                    bool conflict = false;
                    for (const auto& c : target->sdk.constants()) {
                        if (c.name != name) continue;
                        if (dest || !provider(source->library_slot, c.library_slot)) {
                            mark_degraded("同名常量来源发生变化：" + name);
                            conflict = true;
                            break;
                        }
                        if (c.const_type != source->const_type) {
                            mark_degraded("目标常量类型已变：" + name);
                            conflict = true;
                            break;
                        }
                        dest = &c;
                    }
                    if (!conflict && !dest)
                        mark_degraded("缺少目标常量：" + name);
                }
                out.U8(raw[at]);
                out.U32(dest ? dest->encoded_id : id);
                at += 5;
                continue;
            }
            case Token::MemberAccess:
            case Token::SdkTypeElement: {
                if (remaining < 9) return std::unexpected("属性或成员引用不完整。");
                size = 9;
                const bool member = token == Token::MemberAccess;
                const auto owner = ReadU32At(raw, at + (member ? 5 : 1));
                const auto id = ReadU32At(raw, at + (member ? 1 : 5));
                if (retained_type(ctx.proj, owner)) {
                    note_extension_slot(static_cast<u16>(((owner & ~0x20000000u) >> 16) - 1));
                    break;
                }
                u32 effective_owner = owner;
                if (member && (owner & 0x0F000000u) == 0x02000000u) {
                    const sec::Form* form_owner = ec::core::find_form(ctx.proj, owner);
                    if (!form_owner) {
                        if (const u32 remapped_form = reconnect.resolve_form_id(ctx.proj, owner))
                            form_owner = ec::core::find_form(ctx.proj, remapped_form);
                    }
                    if (form_owner) {
                        effective_owner = form_owner->id;
                        if ((id & 0x0F000000u) == 0x06000000u) {
                            u32 live_child = 0;
                            if (SavedReconnect::form_has_child(*form_owner, id))
                                live_child = id;
                            else
                                live_child = reconnect.resolve_form_child_member(ctx.proj, *form_owner, id);
                            if (live_child) {
                                if (live_child != id || form_owner->id != owner) {
                                    out.U8(raw[at]);
                                    out.U32(live_child);
                                    out.U32(form_owner->id);
                                    at += size;
                                    continue;
                                }
                                break;
                            }
                            const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                            std::string reason = "未找到窗口组件成员：" + form_owner->name + "." + std::to_string(id);
                            if (saved && !saved->name.empty())
                                reason += "（" + saved->name + "）";
                            mark_degraded(std::move(reason), id, true, form_owner->id);
                            break;
                        }
                        if (edk::ids::KindByte(id) == (edk::ids::kKindAssemblyVariable >> edk::ids::kKindShift)) {
                            if (const auto* live_var = SavedReconnect::resolve_form_assembly_var(ctx.proj, *form_owner, id)) {
                                if (live_var->id != id || form_owner->id != owner) {
                                    out.U8(raw[at]);
                                    out.U32(live_var->id);
                                    out.U32(form_owner->id);
                                    at += size;
                                    continue;
                                }
                                break;
                            }
                            const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                            std::string reason = "未找到窗口程序集变量：" + form_owner->name + "." + std::to_string(id);
                            if (saved && !saved->name.empty())
                                reason += "（" + saved->name + "）";
                            mark_degraded(std::move(reason), id, true, form_owner->id);
                            break;
                        }
                    }
                }
                if (member && (effective_owner & 0x0F000000u) == 0x06000000u) {
                    if (const u32 remapped_unit = reconnect.resolve_unit_in_form(ctx.proj, current_form, effective_owner))
                        effective_owner = remapped_unit;
                }
                const auto* source = source_type(effective_owner);
                if (!source) {
                    if (member) {
                        if (const u32 remapped_owner = reconnect.remap_type_id(owner)) {
                            if (const u32 mapped_member = reconnect.resolve_member_on_remapped_owner(
                                    ctx.proj, remapped_owner, id)) {
                                out.U8(raw[at]);
                                out.U32(mapped_member);
                                out.U32(remapped_owner);
                                at += size;
                                continue;
                            }
                        }
                    }
                    if (member && current_member(effective_owner, id)) break;
                    const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                    std::string reason = "未知成员所属类型：" + std::to_string(owner);
                    if (saved && !saved->name.empty())
                        reason += "（" + saved->name + "）";
                    mark_degraded(std::move(reason), member ? id : 0u, member, effective_owner);
                    break;
                }
                const auto& props = source->properties;
                const auto property = std::ranges::find(props, id, &core::SdkPropertyMeta::member_id);
                if (property == props.end() || property->name.empty()) {
                    const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
                    std::string reason = "旧类型属性或成员无法还原：" + source->name + "." + std::to_string(id);
                    if (saved && !saved->name.empty())
                        reason += "（" + saved->name + "）";
                    mark_degraded(std::move(reason), member ? id : 0u, member, owner);
                    break;
                }
                if (!target) break;
                const auto type = resolve_type(*source, *target);
                if (!type) {
                    mark_degraded(type.error());
                    break;
                }
                const core::SdkPropertyMeta* dest = nullptr;
                bool conflict = false;
                for (const auto& candidate : (*type)->properties) {
                    if (candidate.name != property->name || candidate.is_element != property->is_element) continue;
                    if (dest || candidate.prop_kind != property->prop_kind ||
                        !same_type(property->value_type, candidate.value_type)) {
                        mark_degraded("目标成员类型不符或不唯一：" + source->name + "." + property->name);
                        conflict = true;
                        break;
                    }
                    dest = &candidate;
                }
                if (conflict) break;
                if (!dest) {
                    mark_degraded("缺少目标成员：" + source->name + "." + property->name);
                    break;
                }
                out.U8(raw[at]);
                out.U32(member ? dest->member_id : (*type)->type_id);
                out.U32(member ? (*type)->type_id : dest->member_id);
                at += size;
                continue;
            }
            case Token::ReferenceBegin: {
                if (remaining < 5) return std::unexpected("变量引用不完整。");
                size = 5;
                const auto id = ReadU32At(raw, at + 1);
                if (const u32 mapped = resolve_reference_id(id)) {
                    out.U8(raw[at]);
                    out.U32(mapped);
                    at += 5;
                    continue;
                }
                break;
            }
            case Token::IntegerArrayIndex:
                size = 5;
                break;
            case Token::VariableReference:
            case Token::ArrayLiteralBegin:
            case Token::ArrayLiteralEnd:
            case Token::ArrayIndexBegin:
            case Token::NoCallTarget:
            case Token::ReferenceEnd:
            case Token::ArgumentsEnd:
                break;
            default:
                size = prog::EncodedRecordSize(raw, at);
                break;
            }
            if (!size || size > remaining) return std::unexpected("语句令牌超出范围。");
            out.Raw(raw.subspan(at, size));
            at += size;
        }
        return {};
    }

    // Pass 1: validate symbol/constant references across all arguments and
    // finalize `complete` / `degrade_reasons` before any pending-text check.
    Result check_argument_references(Arg& a) {
        if (prog::IsAbsentArgument(a)) return {};
        switch (a.kind) {
        case Arg::Kind::Variable: {
            if (const u32 mapped = resolve_reference_id(a.id)) a.id = mapped;
            const auto* sym_name = ctx.find_sym_name(a.id);
            const bool is_live_form_root = current_form && !current_form->units.empty() &&
                (a.id & 0xFF000000u) == 0x06000000u && a.id == current_form->units.front().id;
            const bool is_live_form_child = current_form &&
                (a.id & 0x0F000000u) == 0x06000000u && (a.id & 0xF0000000u) != 0u &&
                SavedReconnect::form_has_child(*current_form, a.id);
            const bool is_implicit_this = is_module && is_class_handler &&
                (a.id & 0xF0000000u) == 0x20000000u && !live_var_ids.contains(a.id);
            const bool current = is_live_form_root || is_live_form_child ||
                (sym_name && !sym_name->empty()) ||
                inherited_var_ids.contains(a.id) ||
                (is_module && live_var_ids.contains(a.id)) ||
                is_implicit_this ||
                ctx.proj.program.FindHandler(a.id) || ec::core::find_constant(ctx.proj, a.id);
            if (!current) {
                const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
                std::string reason = "原变量或组件无法还原：" + std::to_string(a.id);
                if (saved && !saved->name.empty()) {
                    if (is_ambiguous_lexical_var(saved->name))
                        reason += "（" + saved->name + "，存在多个同名候选，无法自动重连）";
                    else
                        reason += "（" + saved->name + "）";
                }
                mark_degraded(std::move(reason), a.id, false);
            }
            break;
        }
        case Arg::Kind::Constant:
            if (a.token == prog::TokenByte(Token::ProjectConstant) && !ec::core::find_constant(ctx.proj, a.id)) {
                if (const u32 mapped = reconnect.resolve_constant_id(ctx.proj, a.id)) {
                    a.id = mapped;
                } else {
                    const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
                    std::string reason = "未找到工程常量：" + std::to_string(a.id);
                    if (saved && !saved->name.empty()) {
                        if (reconnect.is_ambiguous_constant(a.id, saved->name))
                            reason += "（" + saved->name + "，存在多个同名候选，无法自动重连）";
                        else
                            reason += "（" + saved->name + "）";
                    }
                    mark_degraded(std::move(reason), a.id, false);
                }
            } else if (a.token == prog::TokenByte(Token::SubprogramAddress) && !ctx.proj.program.FindHandler(a.id)) {
                if (const u32 mapped = reconnect.resolve_handler_id(ctx.proj, a.id, handler.assembly, false)) {
                    a.id = mapped;
                } else {
                    const auto* saved = ctx.proj.lostProgram.FindSavedName(a.id);
                    std::string reason = "未找到子程序指针引用：" + std::to_string(a.id);
                    if (saved && !saved->name.empty()) {
                        const auto cands = reconnect.collect_handler_candidates(saved->name, handler.assembly, false);
                        if (cands.size() >= 2)
                            reason += "（" + saved->name + "，" +
                                      reconnect.format_ambiguous_handler_hint(ctx.proj, cands, handler.assembly) + "）";
                        else
                            reason += "（" + saved->name + "）";
                    }
                    mark_degraded(std::move(reason), a.id, false);
                }
            }
            break;
        case Arg::Kind::Call:
            if (a.callOffset >= row_offset) {
                if (const auto it = reconnected_nested.find(a.callOffset - row_offset);
                    it != reconnected_nested.end())
                    a.command = it->second;
            }
            break;
        case Arg::Kind::Member:
            if ((a.owner & 0x0F000000u) == 0x02000000u) {
                const sec::Form* form_owner = ec::core::find_form(ctx.proj, a.owner);
                if (!form_owner) {
                    if (const u32 remapped_form = reconnect.resolve_form_id(ctx.proj, a.owner))
                        form_owner = ec::core::find_form(ctx.proj, remapped_form);
                }
                if (form_owner) {
                    a.owner = form_owner->id;
                    if (const u32 mapped_child = reconnect.resolve_form_child_member(ctx.proj, *form_owner, a.id))
                        a.id = mapped_child;
                    else if (const auto* live_var = SavedReconnect::resolve_form_assembly_var(ctx.proj, *form_owner, a.id))
                        a.id = live_var->id;
                }
            } else if (const u32 remapped_owner = reconnect.remap_type_id(a.owner)) {
                if (const u32 mapped_member = reconnect.resolve_member_on_remapped_owner(
                        ctx.proj, remapped_owner, a.id)) {
                    a.owner = remapped_owner;
                    a.id = mapped_member;
                }
            }
            break;
        case Arg::Kind::Other:
            if (a.token != prog::TokenByte(Token::ArrayLiteralBegin) && a.token != prog::TokenByte(Token::SdkTypeElement))
                mark_degraded("语句包含未识别的表达式或类型元素。");
            break;
        default:
            break;
        }
        for (auto* list : {&a.receiver, &a.args, &a.accessors})
            for (auto& item : *list)
                if (auto r = check_argument_references(item); !r) return r;
        return {};
    }

    // Pass 2: once the whole row is known to fall back to pending text
    // (`!complete`), verify and normalize every literal in the row.
    Result prepare_pending_literals(Arg& a) {
        if (prog::IsAbsentArgument(a)) return {};
        switch (a.kind) {
        case Arg::Kind::ByteSet:
            return std::unexpected("二进制字节集字面量不能作为显示占位符写回。");
        case Arg::Kind::Text:
            if (a.text.find_first_of("\r\n") != std::string::npos ||
                (a.text.find('\0') != std::string::npos && a.text.find('\0') + 1 != a.text.size()) ||
                (a.text.contains('"') && a.text.contains("”")))
                return std::unexpected("文本字面量无法无损还原，请先转为资源常量。");
            break;
        case Arg::Kind::Number:
            // The display formatter uses ten significant digits. Archive source must round-trip the double.
            if (a.token == prog::TokenByte(Token::NumberLiteral)) {
                char buffer[64];
                const auto r = std::to_chars(buffer, buffer + sizeof(buffer), a.number);
                if (!std::isfinite(a.number) || r.ec != std::errc{})
                    return std::unexpected("无法将特殊数值无损还原为源码。");
                a.text.assign(buffer, r.ptr);
            }
            break;
        case Arg::Kind::DateTime: {
            const auto seconds = a.number * 86400.0;
            if (!std::isfinite(a.number) || a.number < -657434 || a.number >= 2958466 ||
                std::abs(seconds - std::round(seconds)) > 0.00005)
                return std::unexpected("日期时间超出可表示范围或含不足一秒的精度。");
            break;
        }
        default:
            break;
        }
        for (auto* list : {&a.receiver, &a.args, &a.accessors})
            for (auto& item : *list)
                if (auto r = prepare_pending_literals(item); !r) return r;
        return {};
    }
};

static std::string synth_module_symbol(const char* prefix, u32 sym_id) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%s_%08X", prefix, sym_id);
    return std::string(buf);
}

struct Writer {
    Resolver resolver;
    eobjparse::ByteWriter out;
    std::unordered_set<u32>* used_module_synth_ids = nullptr;

    Result copy(std::span<const u8> stream, u32 base, u32 depth = 0, bool masked_parent = false) {
        if (depth > 64) return std::unexpected("缩略程序块嵌套过深。");
        const auto cs = resolver.ctx.proj.Charset();
        auto rows = prog::DecodeStatements(stream, cs);
        if (!rows) return std::unexpected(rows.error().ToString());
        for (auto& st : *rows) {
            resolver.offset = base + st.offset;
            auto bytes = stream.subspan(st.offset, st.span);
            if (!st.hasCall) {
                out.Raw(bytes.data(), bytes.size());
                continue;
            }
            if (prog::IsFoldedBlockHeader(st.tag, st.library, st.flags)) {
                if (st.command > st.span || st.span - st.command < prog::kCallFixedHeaderBytes)
                    return std::unexpected("缩略程序块长度或头部无效。");
                const auto at = out.buffer.size();
                const u32 prefix = st.span - st.command;
                out.Raw(bytes.data(), prefix);
                const bool child_masked = masked_parent || prog::IsMaskedStatement(st.flags);
                if (auto r = copy(bytes.subspan(prefix), resolver.offset + prefix, depth + 1, child_masked); !r)
                    return r;
                eobjparse::WriteU32At(out.buffer, at + prog::kCallCommandOffset,
                                      static_cast<u32>(out.buffer.size() - at - prefix));
                continue;
            }
            if (auto r = row(st, bytes, masked_parent); !r) return r;
        }
        return {};
    }

    Result row(prog::Statement& st, std::span<const u8> raw, bool masked_parent = false) {
        const auto& ctx = resolver.ctx;
        auto& report = resolver.report;
        const auto head = header(raw);
        if (!head) return std::unexpected(head.error());
        const auto [comment, tokens] = *head;
        const bool empty = tokens + 2 == raw.size() && raw[tokens] == prog::TokenByte(Token::NoCallTarget) &&
                           raw[tokens + 1] == prog::TokenByte(Token::ArgumentsEnd);
        const bool effectively_masked = masked_parent || prog::IsMaskedStatement(st.flags);
        const bool pending = prog::IsPendingStatementFlags(st.flags) &&
                             comment != prog::kCallFirstTextDataOffset && empty;
        if (st.library == prog::CallLibrary::kPendingText || pending) {
            if (!empty) return std::unexpected("待预编译行仍包含旧调用令牌。");
            if (pending) {
                if (prog::IsPureCommentText(st.firstText)) {
                    if (st.tag == prog::TokenByte(Token::CallStatement)) {
                        const std::string normalized = normalize_pure_comment_text(st.firstText, st.secondText);
                        const auto cs = ctx.proj.Charset();
                        if (normalized.empty()) {
                            out.U8(st.tag);
                            out.U32(0u);
                            out.U16(prog::CallLibrary::kPendingText);
                            out.U16(static_cast<u16>(st.flags & ~0x40u));
                            out.U32(0u);
                            out.U32(0u);
                            out.U8(prog::TokenByte(Token::NoCallTarget));
                            out.U8(prog::TokenByte(Token::ArgumentsEnd));
                            return {};
                        }
                        const std::string encoded = eobjparse::text::EncodeFromUtf8(normalized, cs);
                        if (!encoded.empty() && eobjparse::text::DecodeToUtf8(encoded, cs) == normalized) {
                            out.U8(st.tag);
                            out.U32(0u);
                            out.U16(prog::CallLibrary::kPendingText);
                            out.U16(static_cast<u16>(st.flags & ~0x40u));
                            out.U32(0u);
                            out.U32(static_cast<u32>(encoded.size() + 1u));
                            out.ZeroTerminatedRaw(encoded);
                            out.U8(prog::TokenByte(Token::NoCallTarget));
                            out.U8(prog::TokenByte(Token::ArgumentsEnd));
                            return {};
                        }
                    }
                    // Pure-comment pending row could not be normalized cleanly; preserve verbatim without repair.
                } else {
                    ++report.pending;
                    if (resolver.target && !effectively_masked)
                        report.problem("repair", "原工程含待预编译行，请编译核对正文。", &resolver.handler, resolver.offset);
                }
            }
            // Re-save textual rows without a historical provider, including saved control statements.
            out.U8(st.tag);
            out.U32(0);
            out.U16(prog::CallLibrary::kPendingText);
            out.Raw(raw.data() + prog::kCallFlagsOffset, raw.size() - prog::kCallFlagsOffset);
            return {};
        }
        const auto method = st.receiver.kind != Arg::Kind::None;
        resolver.reset_row_state();
        const u32 orig_cmd = st.command;
        u32 resolved_cmd = st.command;
        auto dest = resolver.call(st.library, st.command, method, method ? &st.receiver : nullptr, &resolved_cmd);
        if (!dest) return std::unexpected(dest.error());
        st.command = resolved_cmd;
        const auto start = out.buffer.size();
        out.U8(st.tag);
        out.U32(*dest ? (*dest)->command_id : resolved_cmd);
        out.U16(*dest ? (*dest)->library_slot : st.library);
        out.Raw(raw.subspan(prog::kCallFlagsOffset, tokens - prog::kCallFlagsOffset));
        resolver.index_nested_receivers(st);
        if (auto r = resolver.relocate(raw, tokens, out); !r) return r;
        if (auto r = resolver.check_argument_references(st.receiver); !r) return r;
        for (auto& a : st.arguments)
            if (auto r = resolver.check_argument_references(a); !r) return r;
        if (!resolver.complete) {
            if (auto r = resolver.prepare_pending_literals(st.receiver); !r) return r;
            for (auto& a : st.arguments)
                if (auto r = resolver.prepare_pending_literals(a); !r) return r;
        }
        const bool control = st.tag != prog::TokenByte(Token::CallStatement);
        if (control && resolver.target && (!*dest || (*dest)->library_slot != 0))
            return std::unexpected("控制流命令未能绑定到 ERT。");
        auto* binding = report.append(report.bindings);
        report.put(binding, "handlerId", resolver.handler.id);
        report.put(binding, "offset", resolver.offset);
        report.put(binding, "slot", st.library);
        report.put(binding, "command", orig_cmd);
        if (st.library && st.library < ctx.proj.program.libraries.size()) {
            report.put(binding, "newSlot", st.library);
            report.put(binding, "newCommand", orig_cmd);
        } else {
            report.put(binding, "name", ctx.resolve_cmd(st.library, resolved_cmd));
        }
        if (*dest) {
            report.put(binding, "newSlot", (*dest)->library_slot);
            report.put(binding, "newCommand", (*dest)->command_id);
        } else if (resolved_cmd != orig_cmd) {
            report.put(binding, "newSlot", st.library);
            report.put(binding, "newCommand", resolved_cmd);
        }
        ++report.restored;
        if (!resolver.target) return {};
        report.put(binding, "newOffset", start);
        if (resolver.complete) return {};
        out.buffer.resize(start);
        ++report.pending;

        // Kept names are authoritative only for the human-readable pending
        // text; they must not turn a stale binary reference into a live one.
        Context format = ctx;
        std::vector<u16> unloaded_ext_slots;
        if (resolver.has_extension && resolver.lazy_ext) {
            unloaded_ext_slots = resolver.lazy_ext->resolve_slots(resolver.extension_slots);
            format.sdk = resolver.lazy_ext->active_sdk();
        } else if (resolver.has_extension) {
            for (const u16 s : resolver.extension_slots) {
                const bool has_meta =
                    std::ranges::any_of(ctx.sdk->commands(), [s](const auto& c) { return c.library_slot == s; }) ||
                    std::ranges::any_of(ctx.sdk->types(), [s](const auto& t) { return t.library_slot == s; }) ||
                    std::ranges::any_of(ctx.sdk->constants(), [s](const auto& c) { return c.library_slot == s; });
                if (!has_meta) unloaded_ext_slots.push_back(s);
            }
        }
        if (resolver.current_assembly && resolver.current_assembly->IsClass()) {
            std::unordered_set<u32> visited_cls;
            visited_cls.insert(resolver.current_assembly->id);
            for (u32 cur_id = resolver.current_assembly->baseClass;
                 cur_id && cur_id != 0xFFFFFFFFu && visited_cls.insert(cur_id).second; ) {
                const auto* base_asm = ctx.proj.program.FindAssembly(cur_id);
                if (!base_asm) break;
                for (const auto& v : base_asm->variableList) {
                    if (!v.name.empty()) {
                        format.sym_names.try_emplace(v.id, v.name);
                        format.sym_types.try_emplace(v.id, v.type);
                    }
                }
                cur_id = base_asm->baseClass;
            }
        }
        for (const auto& asm_item : ctx.proj.program.assemblies) {
            if (!asm_item.IsWindow()) continue;
            for (const auto& v : asm_item.variableList) {
                if (!v.name.empty()) format.member_names.try_emplace(v.id, v.name);
            }
        }
        for (const auto& entry : ctx.proj.lostProgram.savedNames) {
            if (entry.name.empty()) continue;
            format.sym_names.try_emplace(entry.id, entry.name);
            format.member_names.try_emplace(entry.id, entry.name);
        }
        auto set_if_empty_sym = [&](u32 sym_id, std::string value) {
            if (auto lit = format.local_names.find(sym_id); lit != format.local_names.end()) {
                if (lit->second.empty()) lit->second = std::move(value);
                return;
            }
            auto it = format.sym_names.find(sym_id);
            if (it == format.sym_names.end() || it->second.empty())
                format.sym_names[sym_id] = std::move(value);
        };
        for (const auto& [sym_id, placeholder] : resolver.fallback_sym_names) {
            set_if_empty_sym(sym_id, placeholder);
        }
        for (const auto& [mem_id, placeholder] : resolver.fallback_member_names) {
            auto it = format.member_names.find(mem_id);
            if (it == format.member_names.end() || it->second.empty())
                format.member_names[mem_id] = placeholder;
        }
        if (resolver.is_module) {
            // Synthesize deterministic names when a compiled .ec stripped private symbol
            // names and a row must fall back to pending text, and record referenced IDs
            // so the persisted .ert.ec declarations remain resolvable by easycl.
            auto ensure_sym = [&](u32 sym_id, const char* prefix) {
                set_if_empty_sym(sym_id, synth_module_symbol(prefix, sym_id));
            };
            for (const auto& v : resolver.handler.localVariables) ensure_sym(v.id, "_loc");
            for (const auto& v : resolver.handler.argumentVariables) ensure_sym(v.id, "_arg");
            for (const auto& g : ctx.proj.program.globals) ensure_sym(g.id, "_glb");
            for (const auto& a : ctx.proj.program.assemblies) {
                ensure_sym(a.id, "_asm");
                for (const auto& v : a.variableList) {
                    ensure_sym(v.id, "_var");
                    auto mit = format.member_names.find(v.id);
                    if (mit == format.member_names.end() || mit->second.empty())
                        format.member_names[v.id] = synth_module_symbol("_var", v.id);
                }
            }
            for (const auto& dt : ctx.proj.program.dataTypes) {
                for (const auto& m : dt.memberList) {
                    auto mit = format.member_names.find(m.id);
                    if (mit == format.member_names.end() || mit->second.empty())
                        format.member_names[m.id] = synth_module_symbol("_mem", m.id);
                }
            }
            for (const auto& h : ctx.proj.program.handlers) ensure_sym(h.id, "_sub");
            for (const auto& d : ctx.proj.program.dllCommands) ensure_sym(d.id, "_dll");
            if (used_module_synth_ids) {
                if (st.library == prog::CallLibrary::kUserSubprogram || st.library == prog::CallLibrary::kDllCommand)
                    used_module_synth_ids->insert(st.command);
                const auto record_ids = [&](const auto& self, const Arg& a) -> void {
                    if (a.kind == Arg::Kind::Variable || a.kind == Arg::Kind::Member ||
                        (a.kind == Arg::Kind::Constant && a.token == prog::TokenByte(Token::SubprogramAddress))) {
                        used_module_synth_ids->insert(a.id);
                    } else if (a.kind == Arg::Kind::Call &&
                               (a.library == prog::CallLibrary::kUserSubprogram ||
                                a.library == prog::CallLibrary::kDllCommand)) {
                        used_module_synth_ids->insert(a.command);
                    }
                    for (const auto* list : {&a.receiver, &a.args, &a.accessors})
                        for (const auto& child : *list) self(self, child);
                };
                record_ids(record_ids, st.receiver);
                for (const auto& a : st.arguments) record_ids(record_ids, a);
            }
            if (resolver.is_class_handler) {
                const auto fill_implicit_this = [&](const auto& self, const Arg& a) -> void {
                    if (a.kind == Arg::Kind::Variable && (a.id & 0xF0000000u) == 0x20000000u &&
                        !resolver.live_var_ids.contains(a.id))
                        format.sym_names[a.id] = "_自身";
                    for (const auto* list : {&a.receiver, &a.args, &a.accessors})
                        for (const auto& child : *list) self(self, child);
                };
                fill_implicit_this(fill_implicit_this, st.receiver);
                for (const auto& a : st.arguments) fill_implicit_this(fill_implicit_this, a);
            }
        }
        const auto text = format.format_call(st.library, st.command, method ? &st.receiver : nullptr, st.arguments);
        const auto cs = ctx.proj.Charset();
        const auto encoded = eobjparse::text::EncodeFromUtf8(text, cs);
        if (encoded.empty() || eobjparse::text::DecodeToUtf8(encoded, cs) != text)
            return std::unexpected("当前工程字符集无法无损保留语句。");
        if (!effectively_masked) {
            std::string summary;
            for (const auto& reason : resolver.degrade_reasons) {
                if (!summary.empty()) summary += "；";
                summary += reason;
            }
            if (summary.empty()) summary = "悬空引用已恢复为待预编译文本，请编译核对。";
            if (!unloaded_ext_slots.empty()) {
                std::string libs;
                for (const u16 s : unloaded_ext_slots) {
                    if (s >= ctx.proj.program.libraries.size()) continue;
                    if (!libs.empty()) libs += "、";
                    libs += ctx.proj.program.libraries[s].file;
                }
                if (!libs.empty())
                    summary += "；同时含未加载第三方库（" + libs + "）引用，补齐支持库后请核对";
            }
            if (!summary.ends_with("。") && !summary.contains("已保留源码"))
                summary += "，已恢复为待预编译文本，请编译核对。";
            report.problem("repair", summary, &resolver.handler, resolver.offset);
        }
        // Control prefixes carry the verified new syntax command. Text is recompiled by the normal compiler.
        out.U8(st.tag);
        out.U32(control ? (*dest)->command_id : 0u);
        out.U16(control ? 0u : prog::CallLibrary::kPendingText);
        out.U16(static_cast<u16>(st.flags | 0x40u));
        out.U32(static_cast<u32>(encoded.size() + 1));
        out.ZeroTerminatedRaw(encoded);
        out.Raw(raw.subspan(comment, tokens - comment));
        out.U8(prog::TokenByte(Token::NoCallTarget));
        out.U8(prog::TokenByte(Token::ArgumentsEnd));
        return {};
    }
};
} // namespace

namespace {
std::string_view strip_library_ext(std::string_view file_ref) noexcept {
    std::string_view s = ids::stem(file_ref);
    if (s.size() >= 4 && ids::equal(s.substr(s.size() - 4), ".fnl"))
        s.remove_suffix(4);
    return s;
}
} // namespace

bool extension_guid_matches(std::string_view ref_file, std::string_view ref_guid,
                            std::string_view loaded_file, std::string_view loaded_guid) noexcept {
    if (ref_guid.empty()) return true;
    const std::string_view ref_stem = strip_library_ext(ref_file);
    const std::string_view loaded_stem = strip_library_ext(loaded_file);
    if (ids::same(ref_stem, ref_guid, loaded_stem, loaded_guid)) return true;
    return !ids::shared_guid(loaded_guid) && !ids::shared_guid(ref_guid) &&
           ids::matches(loaded_guid, ref_guid);
}

ExtSearchPaths build_ext_search_dirs(const fs::path& legacy_dir, const fs::path& target_dir,
                                     const fs::path& input_file) {
    ExtSearchPaths result;
    result.legacy_core_dir = legacy_dir;
    std::vector<std::string> seen;
    auto push_unique = [&](const fs::path& dir) {
        if (dir.empty()) return;
        std::error_code ec;
        fs::path norm = fs::canonical(dir, ec);
        if (ec) {
            ec.clear();
            norm = fs::weakly_canonical(dir, ec);
        }
        if (ec) norm = dir.lexically_normal();
        const std::string key = utf8(norm);
        if (std::ranges::any_of(seen, [&](const std::string& prev) { return ids::equal(prev, key); }))
            return;
        seen.push_back(key);
        result.dirs.push_back(dir);
    };
    push_unique(legacy_dir);
    push_unique(target_dir);
    if (!input_file.empty()) {
        std::error_code ec;
        fs::path parent = fs::absolute(input_file, ec).parent_path();
        if (ec || parent.empty()) parent = input_file.parent_path();
        push_unique(parent);
    }
    return result;
}

std::vector<fs::path> find_extension_library_candidates(std::string_view file_ref, std::string_view guid,
                                                        const std::vector<fs::path>& search_dirs) {
    std::vector<fs::path> out;
    if (file_ref.empty() ||
        ids::matches(guid, edk::abi::kCoreLibraryGuid) ||
        ids::matches(guid, edk::abi::kErtLibraryGuid))
        return out;
    if (file_ref.find('\0') != std::string_view::npos ||
        file_ref.find("..") != std::string_view::npos ||
        file_ref.find_first_of("/\\:*?\"<>|") != std::string_view::npos)
        return out;
    if (file_ref.size() >= 4) {
        const std::string_view tail = file_ref.substr(file_ref.size() - 4);
        if (ids::equal(tail, ".npk") || ids::equal(tail, ".opk")) return out;
    }
    const std::string_view stem = strip_library_ext(file_ref);
    if (stem.empty() || stem == "." || stem == ".." ||
        edk::runtime::from_stem(ascii_lower(stem)) != edk::runtime::CoreKind::Unknown)
        return out;

    std::vector<std::string> seen;
    for (const auto& dir : search_dirs) {
        if (dir.empty()) continue;
        std::error_code ec;
        const auto home = fs::canonical(dir, ec);
        if (ec || !fs::is_directory(home, ec)) continue;
        // 4602E0 / easycl support_library.cpp:302-303: probe .fnl before .fne in each directory.
        for (const char* ext : {".fnl", ".fne"}) {
            const auto cand = edk::pkg::find_fne_in_root(home, std::string(stem) + ext, "win32");
            if (cand.empty()) continue;
            const auto abs = fs::canonical(cand, ec);
            if (ec || !path_is_within(home, abs)) {
                ec.clear();
                continue;
            }
            const std::string key = utf8(abs);
            if (std::ranges::any_of(seen, [&](const std::string& prev) { return ids::equal(prev, key); }))
                continue;
            seen.push_back(key);
            out.push_back(abs);
        }
    }
    return out;
}

Result restore_statements(Project& p, const Environment& old, const Environment* target, Report& report,
                          const ExtSearchPaths* ext_search) {
    SavedReconnect reconnect;
    reconnect.reconnect_declarations(p);
    LazyExtSdk lazy_ext{p, old.sdk, ext_search};
    std::unordered_set<u32> used_module_synth_ids;
    for (auto& h : p.program.handlers) {
        if (h.code.statements.empty()) continue;
        const auto* asm_cur = p.program.FindAssembly(h.assembly);
        const Context ctx(p, asm_cur, &h, &old.sdk);
        Writer w{{ctx, target, h, report, reconnect, &lazy_ext}, {}, &used_module_synth_ids};
        w.resolver.init_var_types(asm_cur);
        if (auto r = w.copy({h.code.statements.data(), h.code.statements.size()}, 0); !r)
            return std::unexpected(h.name + " (" + std::to_string(h.id) + ", +" +
                                   std::to_string(w.resolver.offset) + ")：" + r.error());
        if (!target) continue;
        h.code.statements = std::move(w.out.buffer);
        if (!prog::ReindexHandlerBlocks(h.code))
            return std::unexpected(h.name + "：无法重建语句与引用索引。");
        h.code.offsets = prog::DecodeStatementOffsets(h.code.statementOffsets);
    }
    if (target && !used_module_synth_ids.empty()) {
        auto persist_if_empty = [&](u32 id, std::string& name, const char* prefix) {
            if (name.empty() && used_module_synth_ids.contains(id))
                name = synth_module_symbol(prefix, id);
        };
        for (auto& h : p.program.handlers) {
            persist_if_empty(h.id, h.name, "_sub");
            for (auto& v : h.localVariables) persist_if_empty(v.id, v.name, "_loc");
            for (auto& v : h.argumentVariables) persist_if_empty(v.id, v.name, "_arg");
        }
        for (auto& g : p.program.globals) persist_if_empty(g.id, g.name, "_glb");
        for (auto& a : p.program.assemblies) {
            persist_if_empty(a.id, a.name, "_asm");
            for (auto& v : a.variableList) persist_if_empty(v.id, v.name, "_var");
        }
        for (auto& dt : p.program.dataTypes) {
            for (auto& m : dt.memberList) persist_if_empty(m.id, m.name, "_mem");
        }
        for (auto& d : p.program.dllCommands) persist_if_empty(d.id, d.name, "_dll");
    }
    return {};
}
} // namespace migrate
