#include "statements_internal.hpp"

#include <algorithm>

namespace migrate::stmt_detail {

void Resolver::reset_row_state() {
    complete = true;
    has_extension = false;
    extension_slots.clear();
    degrade_reasons.clear();
    fallback_sym_names.clear();
    fallback_member_names.clear();
}

void Resolver::note_extension_slot(u16 slot) {
    has_extension = true;
    if (slot) extension_slots.insert(slot);
}

void Resolver::mark_degraded(std::string reason, u32 missing_id, bool is_member, u32 member_owner) {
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

void Resolver::init_var_types(const sec::Assembly* asm_cur) {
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

void Resolver::index_nested_receivers(const prog::Statement& st) {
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


Resolver::ScopeMatch Resolver::find_unique_var(const std::vector<sec::Variable>& vars,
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

bool Resolver::is_ambiguous_lexical_var(std::string_view var_name) const {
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
u32 Resolver::resolve_reference_id(u32 id) const {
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

u32 Resolver::resolve_receiver_type(const Arg& recv, int depth) const {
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

bool Resolver::provider(u16 source_slot, u16 new_slot) const {
    return source_slot == new_slot || (source_slot == 0 && new_slot < target->libraries.size() &&
        ids::matches(target->libraries[new_slot].guid, edk::abi::kWin32LibraryGuid));
}

bool Resolver::same_type(u32 from, u32 to) const {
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

bool Resolver::signature(const Command& a, const Command& b) const {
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

bool Resolver::belongs(const core::SdkTypeMeta& type, const Command& cmd) {
    return type.library_slot == cmd.library_slot &&
        std::ranges::find(type.method_cmd_ids, cmd.command_id) != type.method_cmd_ids.end();
}

bool Resolver::same_owner(const Command& a, const Command& b) const {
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

bool Resolver::saved_name(u32 id) const {
    const auto* saved = ctx.proj.lostProgram.FindSavedName(id);
    return saved && !saved->name.empty();
}

// The formatting context receives saved names for pending text. Keep this
// binding check on current declarations so a deleted member is never
// mistaken for a live one just because its historical name is cached.
bool Resolver::current_member(u32 owner, u32 id) const {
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
const core::SdkTypeMeta* Resolver::source_type(u32 owner) const {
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

Match Resolver::call(u16 slot, u32 id, bool method, const Arg* receiver, u32* resolved_id) {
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

} // namespace migrate::stmt_detail
