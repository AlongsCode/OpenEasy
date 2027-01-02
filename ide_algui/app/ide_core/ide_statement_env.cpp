#include "ide_statement_env.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core::detail {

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

// 易语言语句与表达式编译环境适配器：构造、变量/组件引用及成员属性解析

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
                // 先匹配顶层窗口名返回 Form ID (0x52xxxxxx)，避免同名根单元或与子窗口同名的组件抢先匹配。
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

    // 传统 Win32 窗口程序集内允许省略窗口名直接读写根窗口属性，发射 units[0] + 成员属性访问。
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

} // namespace easycore_ide::core::detail
