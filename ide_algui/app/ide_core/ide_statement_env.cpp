#include "ide_code_compiler_internal.hpp"
#include "ide_window_types.hpp"
#include "ide_universal_symbols.hpp"

#include "eobjparse/program/statement.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace detail {

// ProjectSymbolIndex（工程级 O(1) 符号哈希索引）

void ProjectSymbolIndex::build_project(const eobjparse::Project& proj, const SdkMetadataIndex& sdk) {
    windows_enabled = project_windows_enabled(proj);
    has_compile_target = static_cast<bool>(proj.compileConditions.target);

    asm_by_id.clear();
    class_by_name.clear();
    form_window_asm_id.clear();
    sorted_module_ranges.clear();
    imported_asm_mod_index.clear();
    mod_indices_by_alias.clear();
    top_attrs_by_target.clear();
    targets_with_enable_cond.clear();
    targets_cond_disabled.clear();
    handlers_by_low_name.clear();
    cur_asm_handlers_by_low_name.clear();
    cur_asm_vars_by_name.clear();
    pending_enable_cond_targets.clear();
    pending_cond_disabled_targets.clear();
    dlls_by_low_name.clear();
    sdk_mod_cmds_by_low_name.clear();
    globals_by_name.clear();
    datatype_by_id.clear();
    datatype_by_name.clear();
    const_by_name.clear();
    hidden_consts_by_low_name.clear();
    all_forms_by_id.clear();
    visible_forms_by_id.clear();
    visible_forms_by_name.clear();
    all_form_names.clear();
    lib_slots_by_alias.clear();

    // 1. Assemblies by id + index map
    const auto& assemblies = proj.program.assemblies;
    asm_by_id.reserve(assemblies.size() + 4u);
    std::unordered_map<uint32_t, size_t> asm_pos_by_id;
    asm_pos_by_id.reserve(assemblies.size() + 4u);
    for (size_t i = 0; i < assemblies.size(); ++i) {
        const auto& a = assemblies[i];
        asm_by_id.emplace(a.id, &a);
        asm_pos_by_id.emplace(a.id, i);
        if (a.IsWindow() && a.owner != 0u) {
            form_window_asm_id.try_emplace(a.owner, a.id);
        }
    }

    // 2. Module ranges, aliases (name + filename stem), and imported assemblies
    const auto& mods = proj.moduleRecords.modules;
    if (!mods.empty()) {
        size_t total_ranges = 0u;
        for (const auto& m : mods) total_ranges += m.ranges.size();
        sorted_module_ranges.reserve(total_ranges);
        mod_indices_by_alias.reserve(mods.size() * 2u + 4u);
        auto push_mod_alias = [&](std::string_view alias, size_t mi) {
            if (alias.empty()) return;
            auto& vec = mod_indices_by_alias[to_lower_ascii(alias)];
            if (std::find(vec.begin(), vec.end(), mi) == vec.end()) {
                vec.push_back(mi);
            }
        };
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& mod = mods[mi];
            push_mod_alias(mod.name, mi);
            push_mod_alias(module_path_stem(mod.path), mi);
            for (const auto& r : mod.ranges) {
                if (r.count == 0u) continue;
                const uint32_t start = edk::ids::Low24(r.id);
                const uint64_t end64 = static_cast<uint64_t>(start) + static_cast<uint64_t>(r.count);
                const uint32_t end32 = end64 > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(end64);
                sorted_module_ranges.push_back(ModuleRangeSpan{start, end32, end32, static_cast<uint32_t>(mi)});
                if (auto ait = asm_pos_by_id.find(r.id); ait != asm_pos_by_id.end()) {
                    const size_t end_pos = std::min(assemblies.size(), ait->second + static_cast<size_t>(r.count));
                    for (size_t k = ait->second; k < end_pos; ++k) {
                        imported_asm_mod_index.try_emplace(assemblies[k].id, static_cast<int32_t>(mi));
                    }
                }
            }
        }
        std::stable_sort(sorted_module_ranges.begin(), sorted_module_ranges.end(),
                         [](const ModuleRangeSpan& a, const ModuleRangeSpan& b) {
                             return a.start_low24 < b.start_low24;
                         });
        uint32_t running_max = 0u;
        for (auto& sp : sorted_module_ranges) {
            if (sp.end_low24 > running_max) running_max = sp.end_low24;
            sp.prefix_max_end = running_max;
        }
    }
    for (const auto& a : assemblies) {
        if (imported_asm_mod_index.contains(a.id)) continue;
        size_t mi = 0u;
        if (find_module_for_id(proj, a.id, &mi) != nullptr) {
            imported_asm_mod_index.emplace(a.id, static_cast<int32_t>(mi));
        } else if (a.name == "__HIDDEN_TEMP_MOD__") {
            imported_asm_mod_index.emplace(a.id, -1);
        }
    }

    // Class lookup (host non-hidden non-module classes take precedence over hidden/module stubs)
    class_by_name.reserve(assemblies.size() + 4u);
    for (const auto& a : assemblies) {
        if (a.IsClass() && !a.name.empty() && !(a.classFlags & 2u) && !imported_asm_mod_index.contains(a.id)) {
            class_by_name.try_emplace(a.name, &a);
        }
    }
    for (const auto& a : assemblies) {
        if (a.IsClass() && !a.name.empty()) {
            class_by_name.try_emplace(a.name, &a);
        }
    }

    // 3. Extended attributes (ownerId == 0) & pre-evaluated enable conditions
    if (!proj.extendedAttributes.entries.empty()) {
        top_attrs_by_target.reserve(proj.extendedAttributes.entries.size());
        for (const auto& ea : proj.extendedAttributes.entries) {
            if (ea.ownerId == 0u) {
                top_attrs_by_target[ea.targetId].push_back(&ea);
            }
            if (eobjparse::sections::IsEnableCondition(ea.name)) {
                targets_with_enable_cond.insert(ea.targetId);
                if (has_compile_target && !proj.compileConditions.Evaluate(ea.value).value_or(false)) {
                    targets_cond_disabled.insert(ea.targetId);
                }
            }
        }
    }

    // 4. Handlers by lowercase name
    handlers_by_low_name.reserve(proj.program.handlers.size() + 8u);
    for (const auto& h : proj.program.handlers) {
        if (!h.name.empty()) {
            handlers_by_low_name[to_lower_ascii(h.name)].push_back(&h);
        }
    }

    // 5. DLL commands by lowercase name
    dlls_by_low_name.reserve(proj.program.dllCommands.size() + 4u);
    for (const auto& d : proj.program.dllCommands) {
        if (!d.name.empty()) {
            dlls_by_low_name[to_lower_ascii(d.name)].push_back(&d);
        }
    }

    // 6. SDK module commands (only when project references .ec modules)
    if (!mods.empty()) {
        const auto& mcmds = sdk.module_commands();
        sdk_mod_cmds_by_low_name.reserve(mcmds.size() + 4u);
        for (const auto& mc : mcmds) {
            if (!mc.name.empty()) {
                sdk_mod_cmds_by_low_name[to_lower_ascii(mc.name)].push_back(&mc);
            }
        }
    }

    // 7. Globals (host non-module globals take precedence over module globals)
    globals_by_name.reserve(proj.program.globals.size() + 4u);
    for (const auto& g : proj.program.globals) {
        if (!(g.flags & 0x0200u) && !g.name.empty()) {
            globals_by_name.try_emplace(g.name, &g);
        }
    }
    for (const auto& g : proj.program.globals) {
        if ((g.flags & 0x0200u) && !g.name.empty()) {
            globals_by_name.try_emplace(g.name, &g);
        }
    }

    // 8. User DataTypes
    datatype_by_id.reserve(proj.program.dataTypes.size() + 4u);
    datatype_by_name.reserve(proj.program.dataTypes.size() + 4u);
    for (const auto& dt : proj.program.dataTypes) {
        datatype_by_id.emplace(dt.id, &dt);
        if (!(dt.flags & 0x02u) && !dt.name.empty()) {
            datatype_by_name.try_emplace(dt.name, &dt);
        }
    }
    for (const auto& dt : proj.program.dataTypes) {
        if (!dt.name.empty()) {
            datatype_by_name.try_emplace(dt.name, &dt);
        }
    }

    // 9. Project constants (visible before hidden; hidden also indexed by lowercase name for `#模块::常量`)
    const_by_name.reserve(proj.resource.constants.size() + 4u);
    for (const auto& c : proj.resource.constants) {
        if (!c.hidden && !c.name.empty()) {
            const_by_name.try_emplace(c.name, &c);
        }
    }
    for (const auto& c : proj.resource.constants) {
        if (c.hidden && !c.name.empty()) {
            const_by_name.try_emplace(c.name, &c);
            hidden_consts_by_low_name[to_lower_ascii(c.name)].push_back(&c);
        }
    }

    // 10. Forms, Units, Menus
    all_forms_by_id.reserve(proj.resource.forms.size() + 4u);
    all_form_names.reserve(proj.resource.forms.size() + 4u);
    for (const auto& f : proj.resource.forms) {
        all_forms_by_id.emplace(f.id, &f);
        if (!f.name.empty()) all_form_names.insert(f.name);
    }
    if (windows_enabled) {
        visible_forms_by_id.reserve(proj.resource.forms.size() + 4u);
        visible_forms_by_name.reserve(proj.resource.forms.size() + 4u);
        for (const auto& f : proj.resource.forms) {
            if (!f.name.empty()) visible_forms_by_name.try_emplace(f.name, &f);
            FormIndex fi;
            fi.form = &f;
            fi.window_asm_id = f.record.assemblyId;
            if (fi.window_asm_id == 0u) {
                if (auto it = form_window_asm_id.find(f.id); it != form_window_asm_id.end()) {
                    fi.window_asm_id = it->second;
                }
            }
            fi.units_by_name.reserve(f.units.size() + 2u);
            fi.non_root_units_by_name.reserve(f.units.size() + 2u);
            for (size_t ui = 0u; ui < f.units.size(); ++ui) {
                const auto& u = f.units[ui];
                if (u.name.empty()) continue;
                fi.units_by_name.try_emplace(u.name, &u);
                if (!(ui == 0u && u.name == f.name)) {
                    fi.non_root_units_by_name.try_emplace(u.name, &u);
                }
            }
            fi.menus_by_name.reserve(f.menus.size() + 2u);
            for (const auto& m : f.menus) {
                if (!m.name.empty()) fi.menus_by_name.try_emplace(m.name, &m);
            }
            visible_forms_by_id.emplace(f.id, std::move(fi));
        }
    }

    // 11. Library qualifier aliases (project descriptors + live SDK info + core slot-0 aliases)
    auto add_lib_alias = [&](uint16_t slot, std::string_view alias) {
        if (alias.empty()) return;
        auto push_key = [&](std::string key) {
            auto& slots = lib_slots_by_alias[std::move(key)];
            if (std::find(slots.begin(), slots.end(), slot) == slots.end()) {
                slots.push_back(slot);
            }
        };
        push_key(to_lower_ascii(alias));
        const std::string compact = strip_spaces_utf8(alias);
        if (compact.size() != alias.size() && !compact.empty()) {
            push_key(to_lower_ascii(compact));
        }
    };
    if (!proj.program.libraries.empty() || sdk.find_library_info(0u) != nullptr) {
        add_lib_alias(0u, "ert");
        add_lib_alias(0u, "krnln");
        add_lib_alias(0u, "系统核心支持库");
        add_lib_alias(0u, "核心支持库");
    }
    for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
        const uint16_t slot = static_cast<uint16_t>(li);
        const auto& desc = proj.program.libraries[li];
        add_lib_alias(slot, eobjparse::library_identity::stem(desc.file));
        add_lib_alias(slot, desc.name);
    }
    for (const auto& [slot, info] : sdk.library_infos()) {
        add_lib_alias(slot, info.file_stem);
        if (!info.file_path.empty()) {
            add_lib_alias(slot, eobjparse::library_identity::stem(info.file_path));
        }
        add_lib_alias(slot, info.name);
    }
}

void ProjectSymbolIndex::bind_current_assembly(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly& cur_asm,
    const std::vector<eobjparse::sections::Handler>& cur_handlers,
    const std::vector<eobjparse::sections::ExtendedAttribute>* pending_attrs) {
    cur_asm_handlers_by_low_name.clear();
    cur_asm_handlers_by_low_name.reserve(cur_handlers.size() + 4u);
    for (const auto& h : cur_handlers) {
        if (!h.name.empty()) {
            cur_asm_handlers_by_low_name[to_lower_ascii(h.name)].push_back(&h);
        }
    }
    cur_asm_vars_by_name.clear();
    cur_asm_vars_by_name.reserve(cur_asm.variableList.size() + 4u);
    for (const auto& v : cur_asm.variableList) {
        if (!v.name.empty()) {
            cur_asm_vars_by_name.try_emplace(v.name, &v);
        }
    }
    pending_enable_cond_targets.clear();
    pending_cond_disabled_targets.clear();
    if (pending_attrs && !pending_attrs->empty()) {
        for (const auto& ea : *pending_attrs) {
            if (!eobjparse::sections::IsEnableCondition(ea.name)) continue;
            pending_enable_cond_targets.insert(ea.targetId);
            if (has_compile_target && !proj.compileConditions.Evaluate(ea.value).value_or(false)) {
                pending_cond_disabled_targets.insert(ea.targetId);
            }
        }
    }
}

const eobjparse::sections::Assembly* ProjectSymbolIndex::find_assembly(uint32_t id) const noexcept {
    const auto it = asm_by_id.find(id);
    return it != asm_by_id.end() ? it->second : nullptr;
}

const eobjparse::sections::ModuleRecord* ProjectSymbolIndex::find_module_for_id(
    const eobjparse::Project& proj, uint32_t id, size_t* out_index) const noexcept {
    if (id == 0u || sorted_module_ranges.empty()) return nullptr;
    const uint32_t low = edk::ids::Low24(id);
    const auto it = std::upper_bound(sorted_module_ranges.begin(), sorted_module_ranges.end(), low,
                                     [](uint32_t v, const ModuleRangeSpan& s) { return v < s.start_low24; });
    for (size_t idx = static_cast<size_t>(it - sorted_module_ranges.begin()); idx > 0u; --idx) {
        const auto& sp = sorted_module_ranges[idx - 1u];
        if (sp.prefix_max_end <= low) break;
        if (low < sp.end_low24) {
            if (out_index) *out_index = sp.mod_index;
            return &proj.moduleRecords.modules[sp.mod_index];
        }
    }
    return nullptr;
}

bool ProjectSymbolIndex::is_imported_handler(
    const eobjparse::Project& proj,
    const eobjparse::sections::Handler& h,
    const eobjparse::sections::Assembly* owner,
    std::string_view* out_module_name,
    const eobjparse::sections::ModuleRecord** out_module_record,
    size_t* out_module_index) const noexcept {
    size_t mi = 0u;
    if (const auto* mod = find_module_for_id(proj, h.id, &mi)) {
        if (out_module_name) *out_module_name = mod->name;
        if (out_module_record) *out_module_record = mod;
        if (out_module_index) *out_module_index = mi;
        return true;
    }
    if (owner) {
        if (const auto it = imported_asm_mod_index.find(owner->id); it != imported_asm_mod_index.end()) {
            if (it->second >= 0 && static_cast<size_t>(it->second) < proj.moduleRecords.modules.size()) {
                const size_t idx = static_cast<size_t>(it->second);
                const auto& mod = proj.moduleRecords.modules[idx];
                if (out_module_name) *out_module_name = mod.name;
                if (out_module_record) *out_module_record = &mod;
                if (out_module_index) *out_module_index = idx;
            } else {
                if (out_module_name) *out_module_name = {};
                if (out_module_record) *out_module_record = nullptr;
            }
            return true;
        }
    }
    if (h.assembly != 0u) {
        if (const auto* mod = find_module_for_id(proj, h.assembly, &mi)) {
            if (out_module_name) *out_module_name = mod->name;
            if (out_module_record) *out_module_record = mod;
            if (out_module_index) *out_module_index = mi;
            return true;
        }
    }
    return false;
}

bool ProjectSymbolIndex::is_decl_enabled(const eobjparse::Project& proj,
                                         const eobjparse::sections::Assembly& a) const noexcept {
    if (a.IsWindow() && !windows_enabled) return false;
    if (!proj.compileConditions.IncludesRemark(a.remark)) return false;
    return !targets_cond_disabled.contains(a.id);
}

bool ProjectSymbolIndex::is_decl_enabled(const eobjparse::Project& proj,
                                         const eobjparse::sections::Handler& h) const noexcept {
    if (edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Window && !windows_enabled) return false;
    if (!proj.compileConditions.IncludesRemark(h.remark)) return false;
    return !targets_cond_disabled.contains(h.id);
}

bool ProjectSymbolIndex::is_decl_enabled(const eobjparse::Project& proj,
                                         const eobjparse::sections::DllCommand& d) const noexcept {
    if (!proj.compileConditions.IncludesRemark(d.remark)) return false;
    return !targets_cond_disabled.contains(d.id);
}

bool ProjectSymbolIndex::matches_module_source_alias(std::string_view mod_source,
                                                     std::string_view qualifier_low,
                                                     std::string& out_canonical_mod_key) const {
    const std::string src_low = to_lower_ascii(mod_source);
    const auto sit = mod_indices_by_alias.find(src_low);
    if (sit != mod_indices_by_alias.end() && !sit->second.empty()) {
        out_canonical_mod_key = "#" + std::to_string(sit->second.front());
    } else {
        out_canonical_mod_key = src_low;
    }
    if (qualifier_low.empty()) return true;
    if (src_low == qualifier_low) return true;
    if (sit == mod_indices_by_alias.end()) return false;
    const auto qit = mod_indices_by_alias.find(std::string(qualifier_low));
    if (qit == mod_indices_by_alias.end()) return false;
    for (const size_t si : sit->second) {
        for (const size_t qi : qit->second) {
            if (si == qi) {
                out_canonical_mod_key = "#" + std::to_string(si);
                return true;
            }
        }
    }
    return false;
}

// E 语言语句与表达式编译环境适配器（桥接 easy_lang::StatementCompileEnv）

IdeStatementCompileEnv::IdeStatementCompileEnv(
    const eobjparse::Project& proj_in,
    const SdkMetadataIndex& sdk_in,
    const eobjparse::sections::Assembly& cur_asm_in,
    const eobjparse::sections::Handler& cur_handler_in,
    const std::vector<eobjparse::sections::Handler>& asm_handlers_in,
    const std::unordered_map<uint32_t, HandlerFlowTraits>* handler_traits_in,
    LayoutReferences* layout_in,
    const LiveExtraScope* live_extra_in,
    eobjparse::sections::Handler* mutable_handler_in,
    uint32_t* alloc_cursor_in,
    const ProjectSymbolIndex* sym_index_in)
    : proj_(proj_in),
      sdk_(sdk_in),
      cur_asm_(cur_asm_in),
      cur_handler_(cur_handler_in),
      asm_handlers_(asm_handlers_in),
      handler_traits_(handler_traits_in),
      layout_(layout_in),
      live_extra_(live_extra_in),
      mutable_handler_(mutable_handler_in),
      alloc_cursor_(alloc_cursor_in),
      sym_index_(sym_index_in) {}

const ProjectSymbolIndex& IdeStatementCompileEnv::symbols() const {
    if (sym_index_) return *sym_index_;
    if (!owned_sym_index_) {
        owned_sym_index_.emplace();
        owned_sym_index_->build_project(proj_, sdk_);
        owned_sym_index_->bind_current_assembly(
            proj_, cur_asm_, asm_handlers_, layout_ ? &layout_->pending_attrs : nullptr);
    }
    return *owned_sym_index_;
}

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::find_call(std::string_view spelling,
                                                                         std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    const CallName key(spelling);
    const std::string key_name_low = to_lower_ascii(key.name);
    const std::string key_source_low = key.source.empty() ? std::string{} : to_lower_ascii(key.source);
    const auto same = eobjparse::text::CaseInsensitiveEqualUtf8;
    const auto preserve = [&] { if (layout_) layout_->used = true; };
    if (!key.source.empty()) preserve();

    // Local subprograms, base class methods, and DLL declarations have precedence over imported names.
    // Non-class assemblies (both ordinary and window assemblies) accept `程序集名::子程序名 ()`.
    if (key.source.empty() || (!cur_asm_.IsClass() && same(key.source, cur_asm_.name))) {
        if (const auto cit = sym.cur_asm_handlers_by_low_name.find(key_name_low);
            cit != sym.cur_asm_handlers_by_low_name.end()) {
            for (const auto* h : cit->second) {
                if (layout_ && sym.pending_enable_cond_targets.contains(h->id)) {
                    preserve();
                    if (sym.pending_cond_disabled_targets.contains(h->id)) continue;
                }
                return make_user_call(*h);
            }
        }
    }
    if (key.source.empty() && cur_asm_.IsClass() &&
        cur_asm_.baseClass != 0u && cur_asm_.baseClass != 0xFFFFFFFFu) {
        if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
            hit != sym.handlers_by_low_name.end()) {
            uint32_t base_id = cur_asm_.baseClass;
            std::unordered_set<uint32_t> seen_cls{cur_asm_.id};
            while (base_id != 0u && base_id != 0xFFFFFFFFu && seen_cls.insert(base_id).second) {
                const auto* base_asm = sym.find_assembly(base_id);
                if (!base_asm || !base_asm->IsClass()) break;
                for (const auto* h : hit->second) {
                    if (h->assembly == base_id) {
                        return make_user_call(*h);
                    }
                }
                base_id = base_asm->baseClass;
            }
        }
    }
    if (live_extra_ && key.source.empty()) {
        for (const auto& d : live_extra_->dll_cmds) {
            if (!same(d.name, key.name)) continue;
            return make_dll_call(d);
        }
    }
    if (key.source.empty()) {
        if (const auto dit = sym.dlls_by_low_name.find(key_name_low);
            dit != sym.dlls_by_low_name.end()) {
            for (const auto* d : dit->second) {
                if (d->IsHidden()) continue;
                if (sym.targets_with_enable_cond.contains(d->id)) {
                    preserve();
                    if (sym.has_compile_target && !sym.is_decl_enabled(proj_, *d)) continue;
                } else if (sym.has_compile_target && !sym.is_decl_enabled(proj_, *d)) {
                    continue;
                }
                return make_dll_call(*d);
            }
        }
    }

    std::optional<easy_lang::ResolvedCall> candidate;
    auto add = [&](easy_lang::ResolvedCall call) {
        if (candidate) {
            out_error = "命令“" + std::string(spelling) +
                        "”有多个定义，请用 程序集名::子程序、模块名::命令 或 支持库名::命令。";
            return false;
        }
        candidate = std::move(call);
        return true;
    };

    auto make_mod_cmd_key = [&](std::string_view canonical_mod) {
        std::string k;
        k.reserve(canonical_mod.size() + key_name_low.size() + 1u);
        k.append(canonical_mod);
        k.push_back('\x1F');
        k.append(key_name_low);
        return k;
    };
    std::unordered_set<std::string> seen_mod_cmds;

    if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
        hit != sym.handlers_by_low_name.end()) {
        for (const auto* h : hit->second) {
            if (h->assembly == cur_asm_.id) continue;
            const auto* owner = sym.find_assembly(h->assembly);
            if (!owner || owner->IsClass()) continue;
            if (key.source.empty() && !h->IsPublic() && owner->IsWindow()) continue;
            if (owner->IsWindow() && !sym.windows_enabled) continue;
            if (sym.has_compile_target &&
                (!sym.is_decl_enabled(proj_, *owner) || !sym.is_decl_enabled(proj_, *h))) {
                continue;
            }
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            size_t mod_idx = 0u;
            if (sym.is_imported_handler(proj_, *h, owner, &mod_name, &mod_rec, &mod_idx)) {
                // 禁止用内部壳名 __HIDDEN_TEMP_MOD__:: 限定；有前缀时匹配模块名或模块文件名 stem
                if (!key.source.empty()) {
                    const bool matched_mod = mod_rec
                        ? module_record_matches_qualifier(*mod_rec, key.source)
                        : (!mod_name.empty() && same(key.source, mod_name));
                    if (!matched_mod) continue;
                }
                const std::string canonical_mod = mod_rec
                    ? ("#" + std::to_string(mod_idx))
                    : to_lower_ascii(mod_name);
                if (!canonical_mod.empty() && !seen_mod_cmds.insert(make_mod_cmd_key(canonical_mod)).second) {
                    continue;
                }
                preserve();
                if (!add(make_user_call(*h))) return std::nullopt;
                continue;
            }
            // 同工程非类程序集（普通程序集或窗口程序集）无需勾选“公开”即可使用 程序集名::子程序名 ()
            if (!key.source.empty() && !same(key.source, owner->name)) {
                continue;
            }
            if (!add(make_user_call(*h))) return std::nullopt;
        }
    }

    // 导入易模块的公开 DLL 命令桩（带完整参数/返回类型，支持 模块名::命令 与 文件名stem::命令 限定）
    if (const auto dit = sym.dlls_by_low_name.find(key_name_low);
        dit != sym.dlls_by_low_name.end()) {
        for (const auto* d : dit->second) {
            if (!d->IsHidden()) continue;
            if (sym.has_compile_target && !sym.is_decl_enabled(proj_, *d)) continue;
            size_t mod_idx = 0u;
            const auto* mod_rec = sym.find_module_for_id(proj_, d->id, &mod_idx);
            if (!key.source.empty() && (!mod_rec || !module_record_matches_qualifier(*mod_rec, key.source))) {
                continue;
            }
            if (mod_rec) {
                const std::string canonical_mod = "#" + std::to_string(mod_idx);
                if (!seen_mod_cmds.insert(make_mod_cmd_key(canonical_mod)).second) {
                    continue;
                }
            }
            preserve();
            if (!add(make_dll_call(*d))) return std::nullopt;
        }
    }

    // Module handler IDs exist only after EasyCL merges the referenced .ec files.
    // Keep module calls as source, without changing how unrelated SDK calls are stored.
    if (!proj_.moduleRecords.modules.empty()) {
        if (const auto mit = sym.sdk_mod_cmds_by_low_name.find(key_name_low);
            mit != sym.sdk_mod_cmds_by_low_name.end()) {
            for (const auto* cmd : mit->second) {
                std::string canonical_mod;
                if (!sym.matches_module_source_alias(cmd->source, key_source_low, canonical_mod)) {
                    continue;
                }
                if (!canonical_mod.empty() && !seen_mod_cmds.insert(make_mod_cmd_key(canonical_mod)).second) {
                    continue;
                }
                preserve();
                easy_lang::ResolvedCall pending_call;
                pending_call.command_id = 0u;
                pending_call.library_slot = eobjparse::program::CallLibrary::kPendingText;
                pending_call.expected_args = -1;
                pending_call.varargs = true;
                if (!add(std::move(pending_call))) return std::nullopt;
            }
        }
    }

    if (live_extra_) {
        for (const auto& es : live_extra_->subs) {
            if (!same(es.handler.name, key.name)) continue;
            if (!key.source.empty() && !same(es.assembly_name, key.source)) continue;
            bool already_saved = false;
            if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
                hit != sym.handlers_by_low_name.end()) {
                for (const auto* ph : hit->second) {
                    const auto* oa = sym.find_assembly(ph->assembly);
                    if (es.assembly_name.empty() || (oa && same(oa->name, es.assembly_name))) {
                        already_saved = true;
                        break;
                    }
                }
            }
            if (already_saved) continue;
            if (!add(make_user_call(es.handler))) return std::nullopt;
        }
    }

    std::string reason;
    bool sdk_ambiguous = false;
    const auto target_os = project_target_os(proj_);
    const SdkCommandMeta* sdk_cmd = sdk_.find_global_command(spelling, target_os, &reason, &sdk_ambiguous);
    if (!sdk_cmd && !sdk_ambiguous && !key.source.empty()) {
        if (const auto lit = sym.lib_slots_by_alias.find(key_source_low);
            lit != sym.lib_slots_by_alias.end()) {
            const auto ext_os = edk::platform::from_legacy_os(target_os);
            bool any_unavailable = false;
            for (const uint16_t slot : lit->second) {
                bool slot_unavail = false;
                if (const auto* sc = sdk_.find_global_command_in_slot(slot, key.name, ext_os, &slot_unavail)) {
                    if (sdk_cmd) {
                        sdk_cmd = nullptr;
                        sdk_ambiguous = true;
                        reason = "命令“" + std::string(spelling) + "”有多个定义，请使用 支持库名::命令。";
                        break;
                    }
                    sdk_cmd = sc;
                } else if (slot_unavail) {
                    any_unavailable = true;
                }
            }
            if (!sdk_cmd && !sdk_ambiguous && any_unavailable && reason.empty()) {
                reason = "命令「" + std::string(spelling) + "」不支持当前 " +
                         std::string(target_os_display_name(ext_os)) + " 目标平台";
            }
        }
    }
    if (sdk_cmd) {
        if (!add(make_sdk_call(*sdk_cmd))) return std::nullopt;
    } else if (candidate && sdk_ambiguous) {
        out_error = "命令“" + std::string(spelling) +
                    "”有多个定义，请用 程序集名::子程序、模块名::命令 或 支持库名::命令。";
        return std::nullopt;
    } else if (!candidate && !sdk_ambiguous) {
        // Classic Easy Language lets a window assembly call a method of
        // its own form without spelling the implicit receiver. Emit the
        // same receiver-less call the binary format uses; EasyCL inserts
        // the current form at code generation time.
        const eobjparse::sections::Form* cur_form = nullptr;
        const bool classic_window =
            key.source.empty() && is_classic_window_assembly(&cur_form) && cur_form != nullptr;
        const uint32_t root_type = classic_window ? window_root_type(&sdk_) : 0u;
        const auto* root_tm = root_type != 0u ? sdk_.find_type_by_id(root_type) : nullptr;
        const auto* method = (root_tm && sdk_.type_available(*root_tm, target_os))
            ? sdk_.find_method(root_type, key.name) : nullptr;
        if (method && sdk_.command_available(*method, target_os)) {
            if (!add(make_sdk_call(*method))) return std::nullopt;
            const std::string form_label = !cur_form->name.empty() ? cur_form->name : "当前窗口";
            const std::string method_label = !method->name.empty() ? method->name : std::string(key.name);
            env_warnings_.push_back({
                "W2001",
                "省略窗口名隐式调用根窗口方法“" + method_label + "”，建议指定明确窗口对象（如“" +
                form_label + "." + method_label + " ()”）"});
        } else {
            out_error = std::move(reason);
        }
    } else if (!candidate) {
        out_error = std::move(reason);
    }

    // Classic Easy Language allows bare calls to subprograms inside other
    // window assemblies in the same .e project even when 公开 is unchecked
    // (公开 only controls .ec/.dll export). Keep this as a fallback after
    // public/ordinary handlers, module/SDK commands, and own-form methods
    // so private window event handlers never collide with them.
    if (!candidate && !sdk_ambiguous && out_error.empty() && key.source.empty() && sym.windows_enabled) {
        if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
            hit != sym.handlers_by_low_name.end()) {
            for (const auto* h : hit->second) {
                if (h->assembly == cur_asm_.id || h->IsPublic()) continue;
                const auto* owner = sym.find_assembly(h->assembly);
                if (!owner || !owner->IsWindow()) continue;
                if (sym.is_imported_handler(proj_, *h, owner)) continue;
                if (sym.has_compile_target &&
                    (!sym.is_decl_enabled(proj_, *owner) || !sym.is_decl_enabled(proj_, *h))) {
                    continue;
                }
                if (!add(make_user_call(*h))) return std::nullopt;
            }
        }
    }
    return candidate;
}

std::optional<easy_lang::ResolvedReference> IdeStatementCompileEnv::find_reference(
    std::string_view name_utf8,
    bool is_assignment_lhs,
    bool speculative,
    std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    for (const auto& v : cur_handler_.localVariables) {
        if (v.name == name_utf8) {
            return easy_lang::ResolvedReference{v.id, v.type, v.dimensions != 0u, v.dimensions};
        }
    }
    for (const auto& v : cur_handler_.argumentVariables) {
        if (v.name == name_utf8) {
            return easy_lang::ResolvedReference{v.id, v.type, v.dimensions != 0u || (v.flags & 8u) != 0u, v.dimensions};
        }
    }
    const std::string name_key(name_utf8);
    if (const auto vit = sym.cur_asm_vars_by_name.find(name_key); vit != sym.cur_asm_vars_by_name.end()) {
        const auto& v = *vit->second;
        return easy_lang::ResolvedReference{v.id, v.type, v.dimensions != 0u, v.dimensions};
    }
    if (cur_asm_.IsClass() && cur_asm_.baseClass != 0u && cur_asm_.baseClass != 0xFFFFFFFFu) {
        uint32_t base_id = cur_asm_.baseClass;
        std::unordered_set<uint32_t> seen_cls{cur_asm_.id};
        while (base_id != 0u && base_id != 0xFFFFFFFFu && seen_cls.insert(base_id).second) {
            const auto* base_asm = sym.find_assembly(base_id);
            if (!base_asm || !base_asm->IsClass()) break;
            for (const auto& v : base_asm->variableList) {
                if (v.name == name_utf8) {
                    return easy_lang::ResolvedReference{v.id, v.type, v.dimensions != 0u, v.dimensions};
                }
            }
            base_id = base_asm->baseClass;
        }
    }
    if (cur_asm_.owner != 0u && sym.windows_enabled) {
        if (const auto fit = sym.visible_forms_by_id.find(cur_asm_.owner); fit != sym.visible_forms_by_id.end()) {
            const auto& fi = fit->second;
            const auto& f = *fi.form;
            if (layout_ && eobjparse::universal::is_form(f)) {
                for (const auto& symbol : layout_->controls) {
                    if (symbol.name == name_utf8 && symbol.window == f.name) {
                        if (!speculative) layout_->used = true;
                        return easy_lang::ResolvedReference{symbol.id, symbol.type};
                    }
                }
            } else {
                // 先匹配顶层窗口名返回 Form ID (0x52xxxxxx)，避免同名根单元 units[0] 或与子窗口同名的按钮
                // （如主窗口按钮“备份还原”与子窗口“备份还原”）抢先返回控件类型导致 载入(备份还原,,假) 误绑定。
                if (f.name == name_utf8) return easy_lang::ResolvedReference{f.id, f.id};
                if (const auto vfit = sym.visible_forms_by_name.find(name_key);
                    vfit != sym.visible_forms_by_name.end()) {
                    return easy_lang::ResolvedReference{vfit->second->id, vfit->second->id};
                }
                if (const auto uit = fi.units_by_name.find(name_key); uit != fi.units_by_name.end()) {
                    return easy_lang::ResolvedReference{uit->second->id, uit->second->dataType};
                }
                if (const auto mit = fi.menus_by_name.find(name_key); mit != fi.menus_by_name.end()) {
                    return easy_lang::ResolvedReference{mit->second->id, resolve_menu_type(*mit->second)};
                }
            }
        }
    }
    if (live_extra_) {
        for (const auto& g : live_extra_->globals) {
            if (g.name == name_utf8) {
                return easy_lang::ResolvedReference{g.id, g.type, g.dimensions != 0u, g.dimensions};
            }
        }
    }
    if (const auto git = sym.globals_by_name.find(name_key); git != sym.globals_by_name.end()) {
        const auto& g = *git->second;
        return easy_lang::ResolvedReference{g.id, g.type, g.dimensions != 0u, g.dimensions};
    }
    if (layout_) {
        for (const auto& component : layout_->controls) {
            if (component.name == name_utf8) {
                if (!speculative) layout_->used = true;
                return easy_lang::ResolvedReference{component.id, component.type};
            }
        }
    }
    if (sym.windows_enabled) {
        if (const auto fit = sym.visible_forms_by_name.find(name_key); fit != sym.visible_forms_by_name.end()) {
            return easy_lang::ResolvedReference{fit->second->id, fit->second->id};
        }
    }

    // 传统 Win32 窗口程序集内允许省略窗口名直接读写根窗口属性（如 宽度/高度/标题/左边/顶边/可视），
    // 对齐原版 e.exe 5.9 4F1090 与 ec_formatter.h：发射 units[0] (0x06xxxxxx) + 成员属性访问。
    const eobjparse::sections::Form* cur_form = nullptr;
    if (is_classic_window_assembly(&cur_form) && cur_form) {
        const uint32_t root_type = window_root_type(&sdk_);
        if (root_type != 0u) {
            std::string prop_err;
            if (auto mp = find_member(root_type, name_utf8, is_assignment_lhs, speculative, prop_err)) {
                const uint32_t root_unit_id =
                    !cur_form->units.empty() ? cur_form->units.front().id : cur_form->id;
                if (!speculative) {
                    const std::string form_label =
                        !cur_form->name.empty() ? cur_form->name : "当前窗口";
                    env_warnings_.push_back({
                        "W2001",
                        "省略窗口名隐式访问根窗口属性“" + std::string(name_utf8) + "”，建议指定明确窗口对象（如“" +
                        form_label + "." + std::string(name_utf8) + "”）"});
                }
                easy_lang::ResolvedReference rr;
                rr.id = root_unit_id;
                rr.type = mp->value_type;
                rr.is_array = mp->is_array;
                rr.array_dims = mp->array_dims;
                rr.implicit_member_id = mp->member_id;
                rr.implicit_owner_type = (mp->encoded_owner_type != 0u) ? mp->encoded_owner_type : root_type;
                return rr;
            }
            if (!prop_err.empty()) {
                out_error = std::move(prop_err);
                return std::nullopt;
            }
        }
    }

    if (!sym.windows_enabled && sym.all_form_names.contains(name_key)) {
        out_error = "Win32 窗口“" + std::string(name_utf8) + "”未在 Linux 目标启用";
    } else {
        out_error = "未定义的变量或组件: " + std::string(name_utf8);
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedMember> IdeStatementCompileEnv::find_member(
    uint32_t owner_type,
    std::string_view member_utf8,
    bool is_assignment_lhs,
    bool speculative,
    std::string& out_error) {
    (void)speculative;
    const ProjectSymbolIndex& sym = symbols();
    const std::string member_key(member_utf8);
    if (edk::ids::IsUserDataType(owner_type)) {
        if (live_extra_) {
            for (const auto& dt : live_extra_->datatypes) {
                if (dt.id == owner_type) {
                    for (const auto& m : dt.memberList) {
                        if (m.name == member_utf8) {
                            return easy_lang::ResolvedMember{m.id, owner_type, m.type, m.dimensions != 0u, m.dimensions};
                        }
                    }
                }
            }
        }
        if (const auto dtit = sym.datatype_by_id.find(owner_type); dtit != sym.datatype_by_id.end()) {
            for (const auto& m : dtit->second->memberList) {
                if (m.name == member_utf8) {
                    return easy_lang::ResolvedMember{m.id, owner_type, m.type, m.dimensions != 0u, m.dimensions};
                }
            }
        }
    }
    if (edk::ids::AllType(owner_type) == edk::ids::kKindForm) {
        if (sym.windows_enabled) {
            if (const auto fit = sym.visible_forms_by_id.find(owner_type); fit != sym.visible_forms_by_id.end()) {
                const auto& fi = fit->second;
                const auto& f = *fi.form;
                if (const auto uit = fi.non_root_units_by_name.find(member_key);
                    uit != fi.non_root_units_by_name.end()) {
                    return easy_lang::ResolvedMember{uit->second->id, owner_type, uit->second->dataType};
                }
                if (const auto mit = fi.menus_by_name.find(member_key); mit != fi.menus_by_name.end()) {
                    return easy_lang::ResolvedMember{mit->second->id, owner_type, resolve_menu_type(*mit->second)};
                }
                if (is_form_assembly_match(f, cur_asm_)) {
                    if (const auto vit = sym.cur_asm_vars_by_name.find(member_key);
                        vit != sym.cur_asm_vars_by_name.end()) {
                        const auto& v = *vit->second;
                        return easy_lang::ResolvedMember{v.id, owner_type, v.type, v.dimensions != 0u, v.dimensions};
                    }
                } else if (fi.window_asm_id != 0u) {
                    if (const auto* fasm = sym.find_assembly(fi.window_asm_id)) {
                        for (const auto& v : fasm->variableList) {
                            if (v.name == member_utf8) {
                                return easy_lang::ResolvedMember{v.id, owner_type, v.type, v.dimensions != 0u, v.dimensions};
                            }
                        }
                    }
                }
            }
        }
        if (auto mp = check_sdk_prop(window_root_type(&sdk_), member_utf8, is_assignment_lhs, out_error)) {
            return mp;
        }
        if (!out_error.empty()) return std::nullopt;
    }
    if (edk::ids::IsLibraryDataType(owner_type)) {
        if (auto mp = check_sdk_prop(owner_type, member_utf8, is_assignment_lhs, out_error)) {
            return mp;
        }
        if (!out_error.empty()) return std::nullopt;
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::find_member_call(
    uint32_t owner_type,
    std::string_view method_utf8,
    std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    if (edk::ids::IsLibraryDataType(owner_type)) {
        if (auto rc = check_sdk_method(owner_type, method_utf8, out_error)) return rc;
        if (!out_error.empty()) return std::nullopt;
    }
    if (edk::ids::AllType(owner_type) == edk::ids::kKindForm) {
        if (auto rc = check_sdk_method(window_root_type(&sdk_), method_utf8, out_error)) return rc;
        if (!out_error.empty()) return std::nullopt;
        if (sym.windows_enabled) {
            if (const auto fit = sym.visible_forms_by_id.find(owner_type); fit != sym.visible_forms_by_id.end()) {
                const auto& fi = fit->second;
                const std::string method_low = to_lower_ascii(method_utf8);
                if (is_form_assembly_match(*fi.form, cur_asm_)) {
                    if (const auto cit = sym.cur_asm_handlers_by_low_name.find(method_low);
                        cit != sym.cur_asm_handlers_by_low_name.end()) {
                        for (const auto* h : cit->second) {
                            if (h->name == method_utf8) return make_user_call(*h);
                        }
                    }
                } else if (fi.window_asm_id != 0u) {
                    if (const auto hit = sym.handlers_by_low_name.find(method_low);
                        hit != sym.handlers_by_low_name.end()) {
                        for (const auto* h : hit->second) {
                            if (h->assembly == fi.window_asm_id && h->name == method_utf8) return make_user_call(*h);
                        }
                    }
                }
            }
        }
    }
    if (edk::ids::AssemblyKindOf(owner_type) == edk::ids::AssemblyKind::Class) {
        const std::string method_low = to_lower_ascii(method_utf8);
        const auto cur_it = sym.cur_asm_handlers_by_low_name.find(method_low);
        const auto all_it = sym.handlers_by_low_name.find(method_low);
        uint32_t cur_cls = owner_type;
        std::unordered_set<uint32_t> seen_cls;
        while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
            if (cur_cls == cur_asm_.id) {
                if (cur_it != sym.cur_asm_handlers_by_low_name.end()) {
                    for (const auto* h : cur_it->second) {
                        if (h->name == method_utf8) return make_user_call(*h);
                    }
                }
                cur_cls = cur_asm_.baseClass;
            } else {
                if (all_it != sym.handlers_by_low_name.end()) {
                    for (const auto* h : all_it->second) {
                        if (h->assembly == cur_cls && h->name == method_utf8) return make_user_call(*h);
                    }
                }
                const auto* cls_asm = sym.find_assembly(cur_cls);
                cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
            }
        }
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedConstant> IdeStatementCompileEnv::resolve_constant(
    std::string_view cname,
    std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    const auto preserve = [&] { if (layout_) layout_->used = true; };
    const size_t dot = cname.find('.');
    if (dot != std::string_view::npos) {
        const std::string_view type_n = cname.substr(0u, dot);
        const std::string_view elem_n = cname.substr(dot + 1u);
        const auto* tm = sdk_.find_type_by_name(type_n);
        const auto* pm = tm ? sdk_.find_property(tm->type_id, elem_n) : nullptr;
        if (!tm || !pm) {
            out_error = "未找到枚举常量: #" + std::string(cname);
            return std::nullopt;
        }
        const auto target_os = project_target_os(proj_);
        if (!sdk_.type_available(*tm, target_os)) {
            out_error = format_unsupported_type_os_reason(*tm, target_os, "枚举数据类型");
            return std::nullopt;
        }
        if (type_n.find("::") != std::string_view::npos) preserve();
        return easy_lang::ResolvedConstant{
            easy_lang::ResolvedConstant::Kind::SdkTypeElement, pm->member_id, tm->type_id, tm->type_id};
    }

    if (const size_t sep = cname.find("::"); sep != std::string_view::npos) {
        const std::string_view qual = trim_ascii_sv(cname.substr(0u, sep));
        const std::string_view bare = trim_ascii_sv(cname.substr(sep + 2u));
        const std::string low_bare = to_lower_ascii(bare);
        // 1) 导入易模块公开常量 `#模块名::常量` / `#模块文件名::常量`
        if (const auto mit = sym.hidden_consts_by_low_name.find(low_bare);
            mit != sym.hidden_consts_by_low_name.end()) {
            const eobjparse::sections::ResourceConstant* matched = nullptr;
            for (const auto* c : mit->second) {
                const auto* mod = sym.find_module_for_id(proj_, c->id);
                if (!mod || !module_record_matches_qualifier(*mod, qual)) continue;
                if (matched) {
                    out_error = "常量“#" + std::string(cname) + "”有多个定义";
                    return std::nullopt;
                }
                matched = c;
            }
            if (matched) {
                preserve();
                return easy_lang::ResolvedConstant{
                    easy_lang::ResolvedConstant::Kind::ProjectConstant, matched->id, 0u, 0u};
            }
        }
        // 2) 支持库常量 `#支持库名::常量` / `#ert::常量` / `#系统核心支持库::常量`
        if (const auto* lc = sdk_.find_qualified_const(qual, bare)) {
            preserve();
            return easy_lang::ResolvedConstant{
                easy_lang::ResolvedConstant::Kind::LibraryConstant, lc->encoded_id, 0u, 0u};
        }
        if (const auto lit = sym.lib_slots_by_alias.find(to_lower_ascii(qual));
            lit != sym.lib_slots_by_alias.end()) {
            for (const uint16_t slot : lit->second) {
                if (const auto* lc = sdk_.find_const_in_slot(slot, bare)) {
                    preserve();
                    return easy_lang::ResolvedConstant{
                        easy_lang::ResolvedConstant::Kind::LibraryConstant, lc->encoded_id, 0u, 0u};
                }
            }
        }
        out_error = "未找到常量: #" + std::string(cname);
        return std::nullopt;
    }

    if (live_extra_) {
        for (const auto& c : live_extra_->constants) {
            if (c.name == cname) {
                return easy_lang::ResolvedConstant{
                    easy_lang::ResolvedConstant::Kind::ProjectConstant, c.id, 0u, 0u};
            }
        }
    }
    if (const auto cit = sym.const_by_name.find(std::string(cname)); cit != sym.const_by_name.end()) {
        return easy_lang::ResolvedConstant{
            easy_lang::ResolvedConstant::Kind::ProjectConstant, cit->second->id, 0u, 0u};
    }
    if (const auto* lc = sdk_.find_const(cname)) {
        return easy_lang::ResolvedConstant{
            easy_lang::ResolvedConstant::Kind::LibraryConstant, lc->encoded_id, 0u, 0u};
    }
    out_error = "未找到常量: #" + std::string(cname);
    return std::nullopt;
}

std::optional<uint32_t> IdeStatementCompileEnv::resolve_subprogram_address(
    std::string_view sub_name,
    std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    const CallName key(sub_name);
    const std::string key_name_low = to_lower_ascii(key.name);
    const auto same = eobjparse::text::CaseInsensitiveEqualUtf8;
    const auto preserve = [&] { if (layout_) layout_->used = true; };
    if (!key.source.empty()) preserve();

    if (!cur_asm_.IsClass() && (key.source.empty() || same(key.source, cur_asm_.name))) {
        if (const auto cit = sym.cur_asm_handlers_by_low_name.find(key_name_low);
            cit != sym.cur_asm_handlers_by_low_name.end()) {
            for (const auto* h : cit->second) {
                if (layout_ && sym.pending_enable_cond_targets.contains(h->id)) {
                    preserve();
                    if (sym.pending_cond_disabled_targets.contains(h->id)) continue;
                }
                if (same(h->name, key.name)) return h->id;
            }
        }
    }
    if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
        hit != sym.handlers_by_low_name.end()) {
        for (const auto* h : hit->second) {
            if (h->assembly == cur_asm_.id) continue;
            const auto* owner = sym.find_assembly(h->assembly);
            const bool is_class = (owner && owner->IsClass()) ||
                (h->assembly != 0u && edk::ids::AssemblyKindOf(h->assembly) == edk::ids::AssemblyKind::Class);
            if (is_class) continue;
            if (owner && owner->IsWindow() && !sym.windows_enabled) continue;
            if (sym.has_compile_target &&
                ((owner && !sym.is_decl_enabled(proj_, *owner)) || !sym.is_decl_enabled(proj_, *h))) {
                continue;
            }
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            if (sym.is_imported_handler(proj_, *h, owner, &mod_name, &mod_rec)) {
                if (!key.source.empty()) {
                    const bool matched_mod = mod_rec
                        ? module_record_matches_qualifier(*mod_rec, key.source)
                        : (!mod_name.empty() && same(key.source, mod_name));
                    if (!matched_mod) continue;
                }
                preserve();
                return h->id;
            }
            if (!key.source.empty()) {
                if (!owner || !same(key.source, owner->name)) continue;
            }
            return h->id;
        }
    }
    if (live_extra_) {
        for (const auto& es : live_extra_->subs) {
            if (!same(es.handler.name, key.name)) continue;
            if (!key.source.empty() && !same(es.assembly_name, key.source)) continue;
            return es.handler.id;
        }
    }
    out_error = "未找到子程序地址目标: &" + std::string(sub_name);
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::resolve_syntax_call(
    uint16_t syntax_key,
    std::string& out_error) {
    (void)out_error;
    auto rc = easy_lang::default_core_call_for_syntax_key(syntax_key);
    if (!rc) return std::nullopt;
    if (const auto* cmd = sdk_.find_command_by_id(0u, rc->command_id)) {
        rc->display_name = "命令「" + cmd->name + "」";
        rc->is_fallible = edk::abi::HasFlag(cmd->state, edk::abi::CommandState::Fallible);
        populate_sdk_arg_metadata(*rc, *cmd, true);
    }
    return rc;
}

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::resolve_json_ctor(
    bool is_array,
    std::string& out_error) {
    (void)out_error;
    easy_lang::ResolvedCall rc;
    rc.command_id = is_array ? 751u : 750u;
    rc.library_slot = 0u;
    rc.return_type = edk::abi::kJsonDataType;
    rc.expected_args = 0;
    rc.varargs = true;
    if (const auto* cmd = sdk_.find_command_by_id(0u, rc.command_id)) {
        rc.display_name = "命令「" + cmd->name + "」";
        populate_sdk_arg_metadata(rc, *cmd, false);
    }
    return rc;
}

std::optional<uint32_t> IdeStatementCompileEnv::declare_catch_local(
    std::string_view var_name_utf8,
    std::string& out_error) {
    for (const auto& lv : cur_handler_.localVariables) {
        if (lv.name == var_name_utf8) {
            if (lv.type != edk::abi::kErrorInfoDataType || lv.dimensions != 0u) {
                out_error = "'.出错' 绑定变量“" + std::string(var_name_utf8) +
                            "”已存在，但类型不是 '错误信息'";
                return std::nullopt;
            }
            return lv.id;
        }
    }
    for (const auto& pv : cur_handler_.argumentVariables) {
        if (pv.name == var_name_utf8) {
            out_error = "'.出错' 绑定变量“" + std::string(var_name_utf8) + "”与子程序参数重名";
            return std::nullopt;
        }
    }
    if (!mutable_handler_ || !alloc_cursor_) return std::nullopt;

    const uint32_t var_id = StagedIdAllocator::next_from(
        *alloc_cursor_, edk::ids::kScopeLocal | edk::ids::kKindVariable);

    eobjparse::sections::Variable synth;
    synth.decoded = true;
    synth.id = var_id;
    synth.name.assign(var_name_utf8);
    synth.type = edk::abi::kErrorInfoDataType;
    synth.remark = "__easy_catch_var";
    synth.hadRemarkField = true;
    mutable_handler_->localVariables.push_back(std::move(synth));
    return var_id;
}

uint32_t IdeStatementCompileEnv::current_handler_return_type() const {
    return cur_handler_.resultType;
}

std::string IdeStatementCompileEnv::describe_type(uint32_t dt, bool is_arr) const {
    const ProjectSymbolIndex& sym = symbols();
    std::string label;
    if (dt == edk::abi::sdt_sub_ptr) {
        label = "“子程序指针”";
    } else if (edk::ids::KindByte(dt) == 0x41u) {
        label = "自定义数据类型";
        bool found_dt = false;
        if (live_extra_) {
            for (const auto& d : live_extra_->datatypes) {
                if (d.id == dt && !d.name.empty()) {
                    label = "自定义数据类型“" + d.name + "”";
                    found_dt = true;
                    break;
                }
            }
        }
        if (!found_dt) {
            if (const auto dtit = sym.datatype_by_id.find(dt);
                dtit != sym.datatype_by_id.end() && !dtit->second->name.empty()) {
                label = "自定义数据类型“" + dtit->second->name + "”";
            }
        }
    } else if (const auto* asm_cls = sym.find_assembly(dt); asm_cls && asm_cls->IsClass()) {
        label = "类模块“" + asm_cls->name + "”";
    } else if (const auto* tm = sdk_.find_type_by_id(dt)) {
        label = "“" + tm->name + "”";
    } else if (const auto fit = sym.all_forms_by_id.find(dt); fit != sym.all_forms_by_id.end()) {
        label = "窗口“" + fit->second->name + "”";
    } else {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "0x%08X", dt);
        label = std::string("非基础类型(") + buf + ")";
    }
    if (is_arr) label += "数组";
    return label;
}

void IdeStatementCompileEnv::take_env_warnings(std::vector<easy_lang::StatementWarning>& out_warnings) {
    for (auto& w : env_warnings_) {
        out_warnings.push_back(std::move(w));
    }
    env_warnings_.clear();
}

bool IdeStatementCompileEnv::is_form_assembly_match(const eobjparse::sections::Form& f,
                                                    const eobjparse::sections::Assembly& a) noexcept {
    return a.IsWindow() &&
           ((f.record.assemblyId != 0u && f.record.assemblyId == a.id) ||
            (f.id != 0u && a.owner == f.id));
}

uint32_t IdeStatementCompileEnv::resolve_menu_type(const eobjparse::sections::FormMenu& m) const {
    if (const uint32_t mt = window_menu_type(window_root_type(&sdk_)); mt != 0u) return mt;
    return m.dataType;
}

bool IdeStatementCompileEnv::is_classic_window_assembly(const eobjparse::sections::Form** out_form) const {
    if (!cur_asm_.IsWindow() || cur_asm_.owner == 0u ||
        proj_.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
        return false;
    }
    const ProjectSymbolIndex& sym = symbols();
    if (!sym.windows_enabled) return false;
    if (const auto fit = sym.visible_forms_by_id.find(cur_asm_.owner); fit != sym.visible_forms_by_id.end()) {
        const auto* f = fit->second.form;
        if (eobjparse::universal::is_form(*f)) return false;
        if (out_form) *out_form = f;
        return true;
    }
    return false;
}

void IdeStatementCompileEnv::populate_sdk_arg_metadata(easy_lang::ResolvedCall& rc,
                                                       const SdkCommandMeta& cmd,
                                                       bool include_optional) {
    rc.default_tokens.clear();
    rc.param_types.clear();
    rc.param_optional.clear();
    rc.param_names.clear();
    rc.default_tokens.reserve(cmd.args.size());
    rc.param_types.reserve(cmd.args.size());
    if (include_optional) {
        rc.param_optional.reserve(cmd.args.size());
        rc.param_names.reserve(cmd.args.size());
    }
    for (const auto& am : cmd.args) {
        eobjparse::bytes dt;
        if (!am.default_token.empty()) {
            dt.assign(am.default_token.data(), am.default_token.size());
        }
        rc.default_tokens.push_back(std::move(dt));
        rc.param_types.push_back(am.type);
        if (include_optional) {
            const bool opt =
                edk::abi::HasFlag(am.state, edk::abi::ArgState::DefaultValueEmpty) ||
                edk::abi::HasFlag(am.state, edk::abi::ArgState::HasDefaultValue);
            rc.param_optional.push_back(opt);
            rc.param_names.push_back(am.name);
        }
    }
}

easy_lang::ResolvedCall IdeStatementCompileEnv::make_sdk_call(const SdkCommandMeta& cmd) const {
    easy_lang::ResolvedCall rc;
    rc.command_id = cmd.command_id;
    rc.library_slot = cmd.library_slot;
    rc.syntax_key = cmd.syntax_key;
    rc.return_type = cmd.return_type;
    rc.expected_args = std::max<int32_t>(cmd.arg_count, static_cast<int32_t>(cmd.args.size()));
    rc.varargs = edk::abi::HasFlag(cmd.state, edk::abi::CommandState::AllowAppendNewArg);
    rc.returns_array = edk::abi::HasFlag(cmd.state, edk::abi::CommandState::ReturnArray);
    rc.is_fallible = edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Fallible);
    rc.display_name = "命令「" + cmd.name + "」";
    populate_sdk_arg_metadata(rc, cmd, true);
    return rc;
}

easy_lang::ResolvedCall IdeStatementCompileEnv::make_user_call(const eobjparse::sections::Handler& h) const {
    easy_lang::ResolvedCall rc;
    rc.command_id = h.id;
    rc.library_slot = eobjparse::program::CallLibrary::kUserSubprogram;
    rc.return_type = h.resultType;
    rc.expected_args = static_cast<int32_t>(h.argumentVariables.size());
    rc.varargs = false;
    rc.display_name = "子程序「" + h.name + "」";
    if (handler_traits_) {
        if (const auto it = handler_traits_->find(h.id); it != handler_traits_->end()) {
            rc.is_fallible = it->second.is_fallible;
            rc.has_byref_param = it->second.has_byref_param;
        }
    }
    rc.param_types.reserve(h.argumentVariables.size());
    rc.param_optional.reserve(h.argumentVariables.size());
    rc.param_names.reserve(h.argumentVariables.size());
    for (const auto& av : h.argumentVariables) {
        rc.param_types.push_back(av.type);
        rc.param_optional.push_back((av.flags & 0x04u) != 0u);
        rc.param_names.push_back(av.name);
        if ((av.flags & 0x02u) != 0u) rc.has_byref_param = true;
    }
    return rc;
}

easy_lang::ResolvedCall IdeStatementCompileEnv::make_dll_call(const eobjparse::sections::DllCommand& d) const {
    easy_lang::ResolvedCall rc;
    rc.command_id = d.id;
    rc.library_slot = eobjparse::program::CallLibrary::kDllCommand;
    rc.return_type = d.returnType;
    rc.expected_args = static_cast<int32_t>(d.parameterList.size());
    rc.varargs = false;
    rc.display_name = "DLL 命令「" + d.name + "」";
    rc.param_types.reserve(d.parameterList.size());
    rc.param_optional.reserve(d.parameterList.size());
    rc.param_names.reserve(d.parameterList.size());
    for (const auto& pv : d.parameterList) {
        rc.param_types.push_back(pv.type);
        rc.param_optional.push_back(false);
        rc.param_names.push_back(pv.name);
    }
    return rc;
}

std::optional<easy_lang::ResolvedMember> IdeStatementCompileEnv::check_sdk_prop(
    uint32_t tid,
    std::string_view name,
    bool is_assignment_lhs,
    std::string& out_error) const {
    const auto target_os = project_target_os(proj_);
    if (const auto* pm = sdk_.find_property(tid, name)) {
        const auto* tm = sdk_.find_type_by_id(tid);
        if (tm) {
            const bool universal = edk::runtime::is_universal_unit(tm->state);
            if (universal && is_universal_design_property(*pm)) {
                out_error = "属性「" + pm->name + "」只能在设计时设置";
                return std::nullopt;
            }
            if ((universal || !tm->is_window_unit) && !pm->is_element && is_assignment_lhs &&
                edk::abi::HasFlag(pm->prop_state, edk::abi::PropertyState::ReadOnly)) {
                out_error = "属性「" + pm->name + "」为只读，禁止修改";
                return std::nullopt;
            }
            const bool live_slot = sdk_.has_live_lib_info(tm->library_slot);
            if (!sdk_.type_available(*tm, target_os)) {
                out_error = format_unsupported_type_os_reason(*tm, target_os);
                return std::nullopt;
            }
            if (!pm->is_element && (live_slot || pm->prop_state != 0u)) {
                const auto* li = sdk_.find_library_info(tm->library_slot);
                const bool legacy_sys = li && (li->req_sys_major < 3 ||
                                               (li->req_sys_major == 3 && li->req_sys_minor < 6));
                if (!is_property_supported_on_os(*pm, target_os, legacy_sys)) {
                    out_error = "属性「" + pm->name + "」不支持当前 " +
                                std::string(target_os_display_name(target_os)) + " 目标平台（仅支持 " +
                                format_supported_ext_os_list(
                                    pm->explicit_os_mask ? pm->ext_os_mask
                                                         : edk::platform::from_legacy_cmd_state(pm->prop_state),
                                    pm->explicit_os_mask) + "）";
                    return std::nullopt;
                }
            }
        }
        return easy_lang::ResolvedMember{pm->member_id, tid, pm->value_type};
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::check_sdk_method(
    uint32_t tid,
    std::string_view name,
    std::string& out_error) const {
    const auto target_os = project_target_os(proj_);
    if (const auto* cmd = sdk_.find_method(tid, name)) {
        if (!sdk_.command_available(*cmd, target_os)) {
            out_error = "对象方法「" + cmd->name + "」不支持当前 " +
                        std::string(target_os_display_name(target_os)) + " 目标平台（仅支持 " +
                        format_supported_ext_os_list(
                            cmd->explicit_os_mask ? cmd->ext_os_mask
                                                  : edk::platform::from_legacy_cmd_state(cmd->state),
                            cmd->explicit_os_mask) + "）";
            return std::nullopt;
        }
        if (const auto* tm = sdk_.find_type_by_id(tid)) {
            if (!sdk_.type_available(*tm, target_os)) {
                out_error = format_unsupported_type_os_reason(*tm, target_os);
                return std::nullopt;
            }
        }
        return make_sdk_call(*cmd);
    }
    return std::nullopt;
}

// 控制语句必须保留行类型和先于调用头写出的结构标记（如判断分支分隔符）。
void write_pending_row(std::vector<uint8_t>& stream,
                       easy_lang::PendingRowInfo row,
                       std::string_view source,
                       eobjparse::text::Charset charset) {
    stream.resize(row.start);
    const bool control = row.tag != 0x6Au;
    if (control && source.starts_with(".")) source.remove_prefix(1);
    // .判断开始 是首个“判断”调用，块开始由前面的 0x6D 标识。
    std::string first_case;
    if (row.tag == 0x6Eu && starts_with_directive(source, "判断开始")) {
        first_case = "判断";
        first_case += source.substr(std::string_view("判断开始").size());
        source = first_case;
    }
    push_call_header(stream, row.tag, row.command_id,
                     control ? 0u : eobjparse::program::CallLibrary::kPendingText,
                     source.empty() ? 1u : 0x40u, source, {}, charset);
    stream.push_back(0x36u);
    stream.push_back(0x01u);
}

void sync_handler_tables(eobjparse::sections::Handler& h, eobjparse::text::Charset cs) {
    h.localCount = static_cast<uint32_t>(h.localVariables.size());
    h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, cs, false);
    h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
    h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, cs, false);
    h.code.offsets = eobjparse::program::DecodeStatementOffsets(
        {h.code.statementOffsets.data(), h.code.statementOffsets.size()});
}

} // namespace detail

// validate_live_statement（单行语句实时校验）

LiveStatementDiagnostic validate_live_statement(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly* asm_obj,
    const SdkMetadataIndex& sdk,
    std::string_view live_active_source,
    std::string_view live_active_sub,
    std::string_view stmt_utf8,
    std::span<const std::string_view> live_extra_sources,
    bool is_inside_loop,
    bool is_inside_try,
    bool is_inside_concurrent) {
    LiveStatementDiagnostic diag;
    const std::string_view trimmed = trim_ascii_sv(stmt_utf8);
    if (trimmed.empty()) return diag;
    if (trimmed.starts_with("'") || trimmed.starts_with("//") ||
        trimmed.starts_with("‘") || trimmed.starts_with("’")) {
        return diag;
    }

    auto classify_err_code = [](const std::string& msg) -> std::string {
        if (msg.find("最多接受") != std::string::npos) return "E1004";
        if (msg.find("不支持当前") != std::string::npos) return "E1003";
        if (msg.find("未找到") != std::string::npos || msg.find("未定义") != std::string::npos ||
            msg.find("有多个定义") != std::string::npos) {
            return "E1002";
        }
        return "E1001";
    };
    auto make_err = [&](std::string msg) -> LiveStatementDiagnostic {
        LiveStatementDiagnostic r;
        r.ok = false;
        r.is_warning = false;
        r.code = classify_err_code(msg);
        r.message = std::move(msg);
        return r;
    };

    // 剥离可选前导点号（代码编辑器显示流控指令时不带前导 '.'）
    std::string_view body = trimmed;
    const bool had_dot = (!body.empty() && body.front() == '.');
    if (had_dot) body = trim_ascii_sv(body.substr(1));

    // 纯块分隔/结束与条件编译指令行
    auto is_pure_ctrl = [is_inside_concurrent](std::string_view b) noexcept {
        return b == "如果结束" || b == "如果真结束" || b == "否则" || b == "判断结束" || b == "默认" ||
               b == "计次循环尾" || b == "计次循环尾 ()" || b == "计次循环尾()" ||
               b == "判断循环尾" || b == "判断循环尾 ()" || b == "判断循环尾()" ||
               b == "变量循环尾" || b == "变量循环尾 ()" || b == "变量循环尾()" ||
               (!is_inside_concurrent && b == "尝试") || b == "尝试结束" || b == "并发结束" ||
               b == "条件默认" || b == "条件判断结束";
    };
    if (is_pure_ctrl(body)) return diag;
    if (starts_with_directive(body, "条件判断开始") || starts_with_directive(body, "条件判断")) {
        return diag;
    }

    // 离线无支持库元数据时，仅检查纯词法/括号/指令语法错误，不对未知命令误报红
    const bool has_sdk = !sdk.commands().empty();
    if (!has_sdk) {
        if (starts_with_directive(body, "尝试")) {
            if (is_inside_concurrent) {
                return make_err("'.尝试' 块禁止嵌套在 '.并发' 块内（单任务局部容错请封装到子程序内）");
            }
            return diag;
        }
        auto is_empty_paren_tail = [](std::string_view tail) {
            tail = trim_ascii_sv(tail);
            if (tail.empty()) return true;
            if (tail.starts_with("(") && tail.ends_with(")") &&
                trim_ascii_sv(tail.substr(1, tail.size() - 2)).empty()) return true;
            if (tail.starts_with("（") && tail.ends_with("）") && tail.size() >= 6 &&
                trim_ascii_sv(tail.substr(3, tail.size() - 6)).empty()) return true;
            return false;
        };
        static constexpr std::string_view kCtrlHeads[] = {
            "如果真", "如果", "判断开始", "判断", "计次循环首", "判断循环首",
            "循环判断首", "循环判断尾", "变量循环首", "并发", "出错"
        };
        for (const std::string_view kw : kCtrlHeads) {
            if (!starts_with_directive(body, kw)) continue;
            const std::string_view tail = trim_ascii_sv(body.substr(kw.size()));
            if (!had_dot && ((tail.starts_with("=") && !tail.starts_with("==")) || tail.starts_with("＝") ||
                             tail.starts_with("+=") || tail.starts_with("-=") ||
                             tail.starts_with("*=") || tail.starts_with("/=") ||
                             tail.starts_with("\\=") || tail.starts_with("%=") ||
                             tail.starts_with("++") || tail.starts_with("--"))) {
                continue;
            }
            if (is_empty_paren_tail(tail)) return diag;
            const auto lex = easy_lang::lex_statement_tokens(tail);
            if (!lex.ok) return make_err(lex.error_message);
            if (lex.tokens.size() <= 1u) return diag;
            if (kw == "出错") {
                using K = easy_lang::StatementTokenKind;
                size_t ti = 0u;
                const bool has_lp = (lex.tokens[ti].kind == K::LParen);
                if (has_lp) ++ti;
                if (has_lp && lex.tokens[ti].kind == K::RParen) return diag;
                if (lex.tokens[ti].kind != K::Ident) {
                    return make_err("'.出错' 参数必须为错误变量名（示例：.出错 (错误) 或 .出错）");
                }
                ++ti;
                if (has_lp) {
                    if (lex.tokens[ti].kind != K::RParen) return make_err("'.出错' 缺少闭合右括号 ')'");
                    ++ti;
                }
                if (lex.tokens[ti].kind != K::End) {
                    return make_err("'.出错' 后存在多余内容: " + lex.tokens[ti].text);
                }
            }
            return diag;
        }
        if (had_dot) {
            return make_err("无法识别的控制/声明指令: ." + std::string(body));
        }
        const auto lex = easy_lang::lex_statement_tokens(trimmed);
        if (!lex.ok) return make_err(lex.error_message);
        return diag;
    }

    // 1. 构建当前活动程序集与子程序的轻量实时符号上下文（不拷贝整个 Project）
    eobjparse::sections::Assembly temp_asm;
    if (asm_obj) {
        temp_asm.id = asm_obj->id;
        temp_asm.name = asm_obj->name;
        temp_asm.classFlags = asm_obj->classFlags;
        temp_asm.owner = asm_obj->owner;
        temp_asm.baseClass = asm_obj->baseClass;
    }
    std::vector<eobjparse::sections::Handler> temp_handlers;
    std::unordered_map<uint32_t, detail::HandlerFlowTraits> live_traits;
    detail::ProjectSymbolIndex sym_index;
    sym_index.build_project(proj, sdk);
    uint32_t synth_id = 0x7F000001u;
    const auto next_synth_id = [&](uint32_t kind_hi) {
        return (kind_hi & 0xFF000000u) | ((synth_id++) & 0x00FFFFFFu);
    };

    const uint32_t err_info_type = [&]() -> uint32_t {
        if (const auto* tm = sdk.find_type_by_name("错误信息")) return tm->type_id;
        return edk::abi::sdt_int;
    }();

    live_traits.reserve(proj.program.handlers.size() + 8u);
    auto register_proj_handler_traits = [&](const eobjparse::sections::Handler& ph) {
        detail::HandlerFlowTraits tr;
        tr.name = ph.name;
        for (const auto& p : ph.argumentVariables) {
            if ((p.flags & 0x02u) != 0u) { tr.has_byref_param = true; break; }
        }
        if (const auto ait = sym_index.top_attrs_by_target.find(ph.id);
            ait != sym_index.top_attrs_by_target.end()) {
            for (const auto* ea : ait->second) {
                if (edk::attrs::matches_attr_name("异步", "async", ea->name)) {
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea->value, true);
                } else if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name)) {
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea->value, true);
                }
            }
        }
        live_traits.insert_or_assign(ph.id, std::move(tr));
    };
    for (const auto& ph : proj.program.handlers) {
        if (asm_obj && ph.assembly == asm_obj->id && !live_active_source.empty()) continue;
        register_proj_handler_traits(ph);
    }

    auto parse_live_var = [&](std::string_view rest, uint32_t id_kind)
        -> std::optional<eobjparse::sections::Variable> {
        const auto f = split_decl_fields(rest, 5, true);
        if (f.empty() || f[0].empty()) return std::nullopt;
        eobjparse::sections::Variable v;
        v.decoded = true;
        v.name = f[0];
        v.id = next_synth_id(id_kind);
        std::string terr;
        v.type = (f.size() > 1 && !f[1].empty())
                     ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index)
                     : edk::abi::sdt_int;
        if (v.type == 0u) v.type = edk::abi::sdt_int;
        if (f.size() > 3) detail::parse_array_bounds(f[3], v);
        return v;
    };

    auto parse_live_sub_header = [&](std::string_view rest, uint32_t asm_id, bool reuse_existing_id)
        -> std::optional<eobjparse::sections::Handler> {
        const auto f = split_decl_fields(rest, 5);
        if (f.empty() || f[0].empty()) return std::nullopt;
        eobjparse::sections::Handler h;
        h.name = f[0];
        h.assembly = asm_id;
        h.id = 0u;
        if (reuse_existing_id) {
            if (const auto hit = sym_index.handlers_by_low_name.find(to_lower_ascii(h.name));
                hit != sym_index.handlers_by_low_name.end()) {
                for (const auto* ph : hit->second) {
                    if (ph->assembly == asm_id && ph->name == h.name) { h.id = ph->id; break; }
                }
            }
        }
        if (h.id == 0u) h.id = next_synth_id(edk::ids::kKindSubprogram);
        std::string terr;
        if (f.size() > 1 && !f[1].empty()) {
            h.resultType = detail::declaration_type(proj, sdk, f[1], &terr, &sym_index);
        }
        if (f.size() > 2 && f[2].find("公开") != std::string::npos) h.flags |= 0x08u;
        live_traits[h.id].name = h.name;
        return h;
    };

    auto apply_live_sub_attr = [&](std::string_view ln, const eobjparse::sections::Handler& h) {
        std::string aname, aval;
        if (!detail::parse_attr_directive_line(ln, sdk, aname, aval)) return;
        auto& tr = live_traits[h.id];
        tr.name = h.name;
        if (edk::attrs::matches_attr_name("异步", "async", aname)) {
            tr.is_async = edk::attrs::parse_bool_attr_value(aval, true);
        } else if (edk::attrs::matches_attr_name("可错误", "fallible", aname)) {
            tr.is_fallible = edk::attrs::parse_bool_attr_value(aval, true);
        }
    };

    auto append_live_sub_param = [&](std::string_view rest, eobjparse::sections::Handler& h, bool assign_id) {
        const auto f = split_decl_fields(rest, 4);
        if (f.empty() || f[0].empty()) return;
        eobjparse::sections::Variable v;
        v.decoded = true;
        v.name = f[0];
        if (assign_id) v.id = next_synth_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
        std::string terr;
        v.type = (f.size() > 1 && !f[1].empty())
                     ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index)
                     : edk::abi::sdt_int;
        if (v.type == 0u) v.type = edk::abi::sdt_int;
        if (f.size() > 2) {
            if (f[2].find("参考") != std::string::npos) {
                v.flags |= 0x02u;
                live_traits[h.id].has_byref_param = true;
            }
            if (f[2].find("可空") != std::string::npos) v.flags |= 0x04u;
            if (f[2].find("数组") != std::string::npos) v.flags |= 0x08u;
        }
        h.argumentVariables.push_back(std::move(v));
    };

    auto append_live_catch_var = [&](std::string_view rest, eobjparse::sections::Handler& h) {
        rest = trim_ascii_sv(rest);
        if (rest.starts_with("(") && rest.ends_with(")") && rest.size() >= 2) {
            rest = trim_ascii_sv(rest.substr(1, rest.size() - 2));
        } else if (rest.starts_with("（") && rest.ends_with("）") && rest.size() >= 6) {
            rest = trim_ascii_sv(rest.substr(3, rest.size() - 6));
        }
        if (rest.empty() || rest.find_first_of(" \t,，()") != std::string_view::npos) return;
        auto& locals = h.localVariables;
        const bool exists = std::any_of(locals.begin(), locals.end(),
                                        [&](const auto& lv) { return lv.name == rest; });
        if (!exists) {
            eobjparse::sections::Variable cv;
            cv.decoded = true;
            cv.name.assign(rest);
            cv.id = next_synth_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            cv.type = err_info_type;
            locals.push_back(std::move(cv));
        }
    };

    if (!live_active_source.empty()) {
        std::vector<std::string_view> lines;
        detail::split_lines(live_active_source, lines);
        bool in_sub_attr_anchor = false;
        for (const std::string_view raw_ln : lines) {
            const std::string_view ln = trim_ascii_sv(raw_ln);
            if (ln.empty()) continue;
            if (starts_with_directive(ln, ".程序集") && !starts_with_directive(ln, ".程序集变量")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".程序集").size()), 3);
                if (!f.empty() && !f[0].empty() && temp_asm.name.empty()) temp_asm.name = f[0];
                in_sub_attr_anchor = false;
                continue;
            }
            if (starts_with_directive(ln, ".类")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".类").size()), 3);
                if (!f.empty() && !f[0].empty() && temp_asm.name.empty()) temp_asm.name = f[0];
                in_sub_attr_anchor = false;
                continue;
            }
            if (starts_with_directive(ln, ".程序集变量")) {
                in_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".程序集变量").size()),
                                            edk::ids::kKindAssemblyVariable)) {
                    temp_asm.variableList.push_back(std::move(*v));
                }
                continue;
            }
            if (starts_with_directive(ln, ".子程序")) {
                if (auto h = parse_live_sub_header(ln.substr(std::string_view(".子程序").size()),
                                                   temp_asm.id, true)) {
                    temp_handlers.push_back(std::move(*h));
                    in_sub_attr_anchor = true;
                } else {
                    in_sub_attr_anchor = false;
                }
                continue;
            }
            if (in_sub_attr_anchor && starts_with_directive(ln, ".属性") && !temp_handlers.empty()) {
                apply_live_sub_attr(ln, temp_handlers.back());
                continue;
            }
            if (starts_with_directive(ln, ".参数") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                append_live_sub_param(ln.substr(std::string_view(".参数").size()), temp_handlers.back(), true);
                continue;
            }
            if (starts_with_directive(ln, ".局部变量") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".局部变量").size()),
                                            edk::ids::kScopeLocal | edk::ids::kKindVariable)) {
                    temp_handlers.back().localVariables.push_back(std::move(*v));
                }
                continue;
            }
            if (starts_with_directive(ln, ".出错") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                append_live_catch_var(ln.substr(std::string_view(".出错").size()), temp_handlers.back());
            }
        }
    } else if (asm_obj) {
        temp_asm = *asm_obj;
        for (const auto& ph : proj.program.handlers) {
            if (ph.assembly == asm_obj->id) temp_handlers.push_back(ph);
        }
    }

    // 2. 收集其他未保存代码页的实时全局/常量/DLL/自定义类型/公开子程序
    detail::LiveExtraScope extra;
    constexpr std::string_view kResourceDirectives[] = {
        ".常量", ".图片资源", ".声音资源", ".图片", ".声音"
    };
    for (const std::string_view esrc : live_extra_sources) {
        if (esrc.empty()) continue;
        std::vector<std::string_view> lines;
        detail::split_lines(esrc, lines);
        std::string cur_asm_name;
        bool cur_asm_is_class = false;
        bool extra_sub_attr_anchor = false;
        eobjparse::sections::DllCommand* cur_dll = nullptr;
        eobjparse::sections::DataType* cur_dt = nullptr;
        eobjparse::sections::Handler* cur_extra_sub = nullptr;
        for (const std::string_view raw_ln : lines) {
            const std::string_view ln = trim_ascii_sv(raw_ln);
            if (ln.empty()) continue;
            if (starts_with_directive(ln, ".程序集") && !starts_with_directive(ln, ".程序集变量")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".程序集").size()), 3);
                cur_asm_name = (!f.empty()) ? f[0] : "";
                cur_asm_is_class = false;
                extra_sub_attr_anchor = false;
                cur_dll = nullptr; cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".类")) {
                cur_asm_is_class = true;
                extra_sub_attr_anchor = false;
                cur_dll = nullptr; cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".全局变量")) {
                extra_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".全局变量").size()),
                                            edk::ids::kKindVariable)) {
                    extra.globals.push_back(std::move(*v));
                }
                continue;
            }
            std::string_view matched_res_kw;
            for (const std::string_view kw : kResourceDirectives) {
                if (starts_with_directive(ln, kw)) {
                    matched_res_kw = kw;
                    break;
                }
            }
            if (!matched_res_kw.empty()) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(matched_res_kw.size()), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ResourceConstant rc;
                rc.name = f[0];
                rc.id = next_synth_id(edk::ids::kKindResource);
                extra.constants.push_back(std::move(rc));
                continue;
            }
            if (starts_with_directive(ln, ".DLL命令")) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(std::string_view(".DLL命令").size()), 5);
                if (f.empty() || f[0].empty()) { cur_dll = nullptr; continue; }
                eobjparse::sections::DllCommand d;
                d.name = f[0];
                d.id = next_synth_id(edk::ids::kKindDllCommand);
                std::string terr;
                if (f.size() > 1 && !f[1].empty()) d.returnType = detail::declaration_type(proj, sdk, f[1], &terr, &sym_index);
                extra.dll_cmds.push_back(std::move(d));
                cur_dll = &extra.dll_cmds.back();
                cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".DLL参数") && cur_dll) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".DLL参数").size()), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::Variable p;
                p.decoded = true;
                p.name = f[0];
                std::string terr;
                p.type = (f.size() > 1 && !f[1].empty()) ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index) : edk::abi::sdt_int;
                if (p.type == 0u) p.type = edk::abi::sdt_int;
                cur_dll->parameterList.push_back(std::move(p));
                continue;
            }
            if (starts_with_directive(ln, ".数据类型")) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(std::string_view(".数据类型").size()), 3);
                if (f.empty() || f[0].empty()) { cur_dt = nullptr; continue; }
                eobjparse::sections::DataType dt;
                dt.name = f[0];
                dt.id = 0u;
                if (const auto dtit = sym_index.datatype_by_name.find(dt.name);
                    dtit != sym_index.datatype_by_name.end()) {
                    dt.id = dtit->second->id;
                }
                if (dt.id == 0u) dt.id = next_synth_id(edk::ids::kKindDataType);
                extra.datatypes.push_back(std::move(dt));
                cur_dt = &extra.datatypes.back();
                cur_dll = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".成员") && cur_dt) {
                if (auto m = parse_live_var(ln.substr(std::string_view(".成员").size()),
                                            edk::ids::kScopeLocal | edk::ids::kKindVariable)) {
                    cur_dt->memberList.push_back(std::move(*m));
                }
                continue;
            }
            if (starts_with_directive(ln, ".子程序") && !cur_asm_is_class) {
                if (auto h = parse_live_sub_header(ln.substr(std::string_view(".子程序").size()),
                                                   0u, false)) {
                    detail::LiveExtraScope::ExtraSub es;
                    es.assembly_name = cur_asm_name;
                    es.handler = std::move(*h);
                    extra.subs.push_back(std::move(es));
                    cur_extra_sub = &extra.subs.back().handler;
                    extra_sub_attr_anchor = true;
                    cur_dll = nullptr; cur_dt = nullptr;
                } else {
                    cur_extra_sub = nullptr;
                    extra_sub_attr_anchor = false;
                }
                continue;
            }
            if (extra_sub_attr_anchor && starts_with_directive(ln, ".属性") && cur_extra_sub) {
                apply_live_sub_attr(ln, *cur_extra_sub);
                continue;
            }
            if (starts_with_directive(ln, ".参数") && cur_extra_sub) {
                extra_sub_attr_anchor = false;
                append_live_sub_param(ln.substr(std::string_view(".参数").size()), *cur_extra_sub, false);
                continue;
            }
        }
    }

    eobjparse::sections::Handler fallback_cur;
    const eobjparse::sections::Handler* cur_h = &fallback_cur;
    if (!live_active_sub.empty()) {
        for (const auto& h : temp_handlers) {
            if (h.name == live_active_sub) { cur_h = &h; break; }
        }
    } else if (!temp_handlers.empty()) {
        cur_h = &temp_handlers.back();
    }

    eobjparse::universal::Scope uni_scope;
    std::vector<eobjparse::sections::ExtendedAttribute> empty_attrs;
    detail::LayoutReferences uni_layout{uni_scope.locals, empty_attrs};
    detail::LayoutReferences* layout_ptr = nullptr;
    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
        uni_scope = {universal_controls(proj, &sdk), eobjparse::universal::windows(proj.resource), temp_asm.id};
        layout_ptr = &uni_layout;
    }

    // 3. 委托统一语句编译器执行完整单行校验（支持流控/赋值/连续赋值/异步/JSON/参数数量与必需参数提示）
    const bool cur_fallible =
        live_traits.count(cur_h->id) && live_traits.at(cur_h->id).is_fallible;

    auto is_non_assign_directive = [&](std::string_view kw) -> bool {
        if (!starts_with_directive(body, kw)) return false;
        if (had_dot) return true;
        const std::string_view tail = trim_ascii_sv(body.substr(kw.size()));
        return !((tail.starts_with("=") && !tail.starts_with("==")) || tail.starts_with("＝"));
    };
    const bool is_switch_branch =
        is_non_assign_directive("判断") &&
        !starts_with_directive(body, "判断开始") &&
        !starts_with_directive(body, "判断结束") &&
        !starts_with_directive(body, "判断循环首") &&
        !starts_with_directive(body, "判断循环尾");
    const bool is_branch_or_tail =
        is_non_assign_directive("出错") ||
        is_switch_branch ||
        is_non_assign_directive("循环判断尾");

    std::vector<easy_lang::ControlFrame> live_stack;
    if (!is_branch_or_tail) {
        if (is_inside_try) {
            easy_lang::ControlFrame tf;
            tf.kind = easy_lang::ControlFrame::Kind::Try;
            live_stack.push_back(std::move(tf));
        }
        if (is_inside_loop) {
            easy_lang::ControlFrame lf;
            lf.kind = easy_lang::ControlFrame::Kind::Loop;
            live_stack.push_back(std::move(lf));
        }
        if (is_inside_concurrent) {
            easy_lang::ControlFrame cf;
            cf.kind = easy_lang::ControlFrame::Kind::Concurrent;
            live_stack.push_back(std::move(cf));
        }
    }

    sym_index.bind_current_assembly(proj, temp_asm, temp_handlers, nullptr);
    detail::IdeStatementCompileEnv env(proj, sdk, temp_asm, *cur_h, temp_handlers,
                                       &live_traits, layout_ptr, &extra, nullptr, nullptr, &sym_index);
    easy_lang::StatementCompileOptions opts;
    opts.target_charset = proj.Charset();
    opts.check_arity_overflow = true;
    opts.check_missing_required_args = true;
    opts.validate_json_value_types = true;
    opts.allow_empty_control_args = true;
    opts.enforce_modern_keywords = true;
    opts.enforce_flow_rules = true;
    opts.handler_is_fallible = cur_fallible || is_inside_try;

    std::vector<uint8_t> tmp_stream;
    const auto res = easy_lang::compile_statement_line(
        env, trimmed, live_stack.empty() ? nullptr : &live_stack, tmp_stream, opts);
    if (!res.ok) {
        return make_err(res.error_message);
    }
    if (!res.warnings.empty()) {
        diag.ok = true;
        diag.is_warning = true;
        diag.code = res.warnings.front().code;
        diag.message = res.warnings.front().message;
    }
    return diag;
}

} // namespace easycore_ide::core
