#include "statements_internal.hpp"

#include <algorithm>

namespace migrate::stmt_detail {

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

std::expected<CallHeader, std::string> parse_call_header(std::span<const u8> raw) {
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

void SavedReconnect::index_unique(std::unordered_map<std::string, u32>& map, const std::string& name, u32 id) {
    if (name.empty() || !id) return;
    const auto [it, inserted] = map.emplace(name, id);
    if (!inserted && it->second != id) it->second = 0;
}

const sec::Form* SavedReconnect::form_for_assembly(const Project& p, const sec::Assembly* a) {
    if (!a) return nullptr;
    if (a->owner) {
        if (const auto* f = ec::core::find_form(p, a->owner)) return f;
    }
    for (const auto& f : p.resource.forms) {
        if (f.record.assemblyId == a->id) return &f;
    }
    return nullptr;
}

bool SavedReconnect::form_has_child(const sec::Form& form, u32 id) {
    return std::ranges::any_of(form.units, [id](const auto& u) { return u.id == id; }) ||
           std::ranges::any_of(form.menus, [id](const auto& m) { return m.id == id; });
}

// 4E56F0: ordered case-insensitive first match strictly within one form (units then menus).
u32 SavedReconnect::find_form_child_by_name(const sec::Form& form, std::string_view name) {
    if (name.empty()) return 0;
    for (const auto& u : form.units)
        if (same_name_ci(u.name, name)) return u.id;
    for (const auto& m : form.menus)
        if (same_name_ci(m.name, name)) return m.id;
    return 0;
}

void SavedReconnect::rebuild_index(const Project& p) {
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
u32 SavedReconnect::remap_type_id(u32 encoded) const {
    const u32 base = encoded & ~kArrayFlag;
    const auto it = type_remap.find(base);
    if (it == type_remap.end() || !it->second) return 0;
    return (encoded & kArrayFlag) | it->second;
}

void SavedReconnect::reconnect_declarations(Project& p) {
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
const sec::Handler* SavedReconnect::find_method(u32 owner, std::string_view name, bool& ambiguous) const {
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
u32 SavedReconnect::resolve_handler_by_name(std::string_view name, u32 owner, bool explicit_receiver) const {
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

std::vector<const sec::Handler*> SavedReconnect::collect_handler_candidates(std::string_view name, u32 owner,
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

std::string_view SavedReconnect::module_name_for_id(const Project& p, u32 id) noexcept {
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

std::string SavedReconnect::format_ambiguous_handler_hint(const Project& p,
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
u32 SavedReconnect::resolve_form_id(const Project& p, u32 id) const {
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
u32 SavedReconnect::resolve_unit_in_form(const Project& p, const sec::Form* form, u32 id) const {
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
u32 SavedReconnect::resolve_form_child_member(const Project& p, const sec::Form& form, u32 id) const {
    if ((id & 0x0F000000u) != 0x06000000u || form_has_child(form, id)) return 0;
    const auto* saved = p.lostProgram.FindSavedName(id);
    if (!saved || saved->name.empty()) return 0;
    return find_form_child_by_name(form, saved->name);
}

const sec::Assembly* SavedReconnect::assembly_for_form(const Project& p, const sec::Form& form) {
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
const sec::Variable* SavedReconnect::resolve_form_assembly_var(const Project& p, const sec::Form& form, u32 id) {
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

bool SavedReconnect::is_ambiguous_dll(std::string_view name) const {
    if (name.empty()) return false;
    const auto it = unique_dll.find(std::string(name));
    return it != unique_dll.end() && it->second == 0;
}

bool SavedReconnect::is_ambiguous_global(std::string_view name) const {
    if (name.empty()) return false;
    const auto it = unique_global.find(std::string(name));
    return it != unique_global.end() && it->second == 0;
}

bool SavedReconnect::is_ambiguous_constant(u32 id, std::string_view name) const {
    if (name.empty()) return false;
    const auto it = constant_by_key.find({edk::ids::KindByte(id), std::string(name)});
    return it != constant_by_key.end() && it->second == 0;
}

u32 SavedReconnect::resolve_handler_id(const Project& p, u32 id, u32 owner, bool explicit_receiver) const {
    const auto* saved = p.lostProgram.FindSavedName(id);
    if (!saved || saved->name.empty()) return 0;
    return resolve_handler_by_name(saved->name, owner, explicit_receiver);
}

u32 SavedReconnect::resolve_dll_id(const Project& p, u32 id) const {
    const auto* saved = p.lostProgram.FindSavedName(id);
    if (!saved || saved->name.empty()) return 0;
    const auto it = unique_dll.find(saved->name);
    return (it != unique_dll.end() && it->second) ? it->second : 0;
}

u32 SavedReconnect::resolve_global_by_name(std::string_view name) const {
    if (name.empty()) return 0;
    const auto it = unique_global.find(std::string(name));
    return (it != unique_global.end() && it->second) ? it->second : 0;
}

u32 SavedReconnect::resolve_global_id(const Project& p, u32 id) const {
    if (edk::ids::KindByte(id) != (edk::ids::kKindVariable >> edk::ids::kKindShift) || globals.contains(id))
        return 0;
    const auto* saved = p.lostProgram.FindSavedName(id);
    if (!saved || saved->name.empty()) return 0;
    return resolve_global_by_name(saved->name);
}

u32 SavedReconnect::resolve_constant_id(const Project& p, u32 id) const {
    if (constants.contains(id)) return 0;
    const auto* saved = p.lostProgram.FindSavedName(id);
    if (!saved || saved->name.empty()) return 0;
    const auto it = constant_by_key.find({edk::ids::KindByte(id), saved->name});
    return (it != constant_by_key.end() && it->second) ? it->second : 0;
}

u32 SavedReconnect::resolve_member_on_remapped_owner(const Project& p, u32 new_owner, u32 old_member_id) const {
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

void LazyExtSdk::ensure_init() {
    if (initialized) return;
    initialized = true;
    enriched_sdk = base_sdk;
}

bool LazyExtSdk::ensure_host() {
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

bool LazyExtSdk::has_slot_loaded(u16 slot) const {
    if (slot == 0 || loaded_slots.contains(slot)) return true;
    return std::ranges::any_of(base_sdk.commands(), [slot](const auto& c) { return c.library_slot == slot; }) ||
           std::ranges::any_of(base_sdk.types(), [slot](const auto& t) { return t.library_slot == slot; }) ||
           std::ranges::any_of(base_sdk.constants(), [slot](const auto& c) { return c.library_slot == slot; });
}

// Attempts to load metadata for each referenced extension slot; returns slots still unloaded.
std::vector<u16> LazyExtSdk::resolve_slots(const std::unordered_set<u16>& slots) {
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

const core::SdkMetadataIndex* LazyExtSdk::active_sdk() const {
    return loaded_slots.empty() ? &base_sdk : &enriched_sdk;
}

} // namespace migrate::stmt_detail

namespace migrate {
using stmt_detail::ascii_lower;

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

} // namespace migrate
