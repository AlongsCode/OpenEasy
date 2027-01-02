#include "ide_statement_env.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core::detail {

// 易语言语句与表达式编译环境适配器：调用、对象方法、常量及子程序地址解析

std::optional<easy_lang::ResolvedCall> IdeStatementCompileEnv::find_call(std::string_view spelling,
                                                                         std::string& out_error) {
    const ProjectSymbolIndex& sym = symbols();
    const auto target_os = project_target_os(proj_);
    const auto ext_os = edk::platform::from_legacy_os(target_os);

    struct Entry {
        enum class Kind : uint8_t { Handler, Dll, PendingModuleText, Sdk };
        Kind                                   kind = Kind::Handler;
        const eobjparse::sections::Handler*    handler = nullptr;
        const eobjparse::sections::DllCommand* dll = nullptr;
        const SdkCommandMeta*                  sdk = nullptr;
    };
    std::vector<Entry> entries;

    struct Adapter final : easy_lang::CallLookupAdapter {
        const IdeStatementCompileEnv& self;
        const ProjectSymbolIndex&     sym;
        std::string_view              spelling;
        edk::abi::OsFlag              target_os;
        edk::platform::ExtOs          ext_os;
        std::vector<Entry>&           entries;
        std::vector<easy_lang::StatementWarning>& warnings;

        Adapter(const IdeStatementCompileEnv& s,
                const ProjectSymbolIndex& si,
                std::string_view sp,
                edk::abi::OsFlag tos,
                edk::platform::ExtOs eos,
                std::vector<Entry>& e,
                std::vector<easy_lang::StatementWarning>& w) noexcept
            : self(s), sym(si), spelling(sp), target_os(tos), ext_os(eos), entries(e), warnings(w) {}

        void preserve() const noexcept {
            if (self.layout_) self.layout_->used = true;
        }

        uint64_t push_handler(const eobjparse::sections::Handler* h) {
            entries.push_back(Entry{Entry::Kind::Handler, h, nullptr, nullptr});
            return static_cast<uint64_t>(entries.size() - 1u);
        }
        uint64_t push_dll(const eobjparse::sections::DllCommand* d) {
            entries.push_back(Entry{Entry::Kind::Dll, nullptr, d, nullptr});
            return static_cast<uint64_t>(entries.size() - 1u);
        }
        uint64_t push_pending_module() {
            entries.push_back(Entry{Entry::Kind::PendingModuleText, nullptr, nullptr, nullptr});
            return static_cast<uint64_t>(entries.size() - 1u);
        }
        uint64_t push_sdk(const SdkCommandMeta* cmd) {
            entries.push_back(Entry{Entry::Kind::Sdk, nullptr, nullptr, cmd});
            return static_cast<uint64_t>(entries.size() - 1u);
        }

        void on_preserve() override {
            preserve();
        }

        void on_warning(const easy_lang::CallWarning& w) override {
            warnings.push_back(easy_lang::StatementWarning{w.code, w.message});
        }

        // Tier 1: 当前类自身方法与基类继承链方法（仅未限定）
        void lookup_current_class_method(const easy_lang::QualifiedCallName& key,
                                         easy_lang::CallCandidateCollector& out) override {
            if (!self.cur_asm_.IsClass()) return;
            const std::string key_name_low = to_lower_ascii(key.name);
            if (const auto cit = sym.cur_asm_handlers_by_low_name.find(key_name_low);
                cit != sym.cur_asm_handlers_by_low_name.end()) {
                for (const auto* h : cit->second) {
                    if (self.layout_ && sym.pending_enable_cond_targets.contains(h->id)) {
                        preserve();
                        if (sym.pending_cond_disabled_targets.contains(h->id)) continue;
                    }
                    out.add_payload(push_handler(h));
                    return;
                }
            }
            if (self.cur_asm_.baseClass != 0u && self.cur_asm_.baseClass != 0xFFFFFFFFu) {
                if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
                    hit != sym.handlers_by_low_name.end()) {
                    uint32_t base_id = self.cur_asm_.baseClass;
                    std::unordered_set<uint32_t> seen_cls{self.cur_asm_.id};
                    while (base_id != 0u && base_id != 0xFFFFFFFFu && seen_cls.insert(base_id).second) {
                        const auto* base_asm = sym.find_assembly(base_id);
                        if (!base_asm || !base_asm->IsClass()) break;
                        for (const auto* h : hit->second) {
                            if (h->assembly == base_id) {
                                out.add_payload(push_handler(h));
                                return;
                            }
                        }
                        base_id = base_asm->baseClass;
                    }
                }
            }
        }

        // Tier 2: 当前非类程序集子程序（裸调或 程序集名::子程序名）
        void lookup_current_assembly_handler(const easy_lang::QualifiedCallName& key,
                                             easy_lang::CallCandidateCollector& out) override {
            if (self.cur_asm_.IsClass()) return;
            const auto same = eobjparse::text::CaseInsensitiveEqualUtf8;
            if (key.is_qualified() && !same(key.qualifier, self.cur_asm_.name)) return;
            const std::string key_name_low = to_lower_ascii(key.name);
            if (const auto cit = sym.cur_asm_handlers_by_low_name.find(key_name_low);
                cit != sym.cur_asm_handlers_by_low_name.end()) {
                for (const auto* h : cit->second) {
                    if (self.layout_ && sym.pending_enable_cond_targets.contains(h->id)) {
                        preserve();
                        if (sym.pending_cond_disabled_targets.contains(h->id)) continue;
                    }
                    out.add_payload(push_handler(h));
                    return;
                }
            }
        }

        // Tier 3: 宿主工程本地 DLL 命令（实时扩展 + 非隐藏已保存）
        void lookup_local_dll_command(const easy_lang::QualifiedCallName& key,
                                      easy_lang::CallCandidateCollector& out) override {
            const auto same = eobjparse::text::CaseInsensitiveEqualUtf8;
            if (self.live_extra_) {
                for (const auto& d : self.live_extra_->dll_cmds) {
                    if (!same(d.name, key.name)) continue;
                    out.add_payload(push_dll(&d));
                    return;
                }
            }
            const std::string key_name_low = to_lower_ascii(key.name);
            if (const auto dit = sym.dlls_by_low_name.find(key_name_low);
                dit != sym.dlls_by_low_name.end()) {
                for (const auto* d : dit->second) {
                    if (d->IsHidden()) continue;
                    if (sym.targets_with_enable_cond.contains(d->id)) {
                        preserve();
                        if (sym.has_compile_target && !sym.is_decl_enabled(self.proj_, *d)) continue;
                    } else if (sym.has_compile_target && !sym.is_decl_enabled(self.proj_, *d)) {
                        continue;
                    }
                    out.add_payload(push_dll(d));
                    return;
                }
            }
        }

        // Tier 4: 导入易模块公开 DLL 命令桩（单模块立即命中；多模块报歧义）
        void lookup_imported_module_dll_command(const easy_lang::QualifiedCallName& key,
                                                easy_lang::CallCandidateCollector& out) override {
            const std::string key_name_low = to_lower_ascii(key.name);
            const auto dit = sym.dlls_by_low_name.find(key_name_low);
            if (dit == sym.dlls_by_low_name.end()) return;
            for (const auto* d : dit->second) {
                if (!d->IsHidden()) continue;
                if (sym.targets_with_enable_cond.contains(d->id)) {
                    preserve();
                }
                if (sym.has_compile_target && !sym.is_decl_enabled(self.proj_, *d)) continue;
                size_t mod_idx = 0u;
                const auto* mod_rec = sym.find_module_for_id(self.proj_, d->id, &mod_idx);
                if (key.is_qualified() && (!mod_rec || !module_record_matches_qualifier(*mod_rec, key.qualifier))) {
                    continue;
                }
                easy_lang::CallCandidate cand;
                cand.payload = push_dll(d);
                if (mod_rec) {
                    cand.canonical_dedup_key = "#" + std::to_string(mod_idx);
                }
                cand.requires_preserve = true;
                out.add(std::move(cand));
            }
        }

        // Tier 5: 跨程序集/导入模块子程序、待解析模块文本命令与 live_extra_ 子程序
        void lookup_cross_assembly_or_module_handler(const easy_lang::QualifiedCallName& key,
                                                     easy_lang::CallCandidateCollector& out) override {
            const auto same = eobjparse::text::CaseInsensitiveEqualUtf8;
            const std::string key_name_low = to_lower_ascii(key.name);
            const std::string key_source_low = key.is_qualified() ? to_lower_ascii(key.qualifier) : std::string{};

            if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
                hit != sym.handlers_by_low_name.end()) {
                for (const auto* h : hit->second) {
                    if (h->assembly == self.cur_asm_.id) continue;
                    const auto* owner = sym.find_assembly(h->assembly);
                    if (!owner || owner->IsClass()) continue;
                    if (!key.is_qualified() && !h->IsPublic() && owner->IsWindow()) continue;
                    if (owner->IsWindow() && !sym.windows_enabled) continue;
                    if (sym.has_compile_target &&
                        (!sym.is_decl_enabled(self.proj_, *owner) || !sym.is_decl_enabled(self.proj_, *h))) {
                        continue;
                    }
                    std::string_view mod_name;
                    const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
                    size_t mod_idx = 0u;
                    if (sym.is_imported_handler(self.proj_, *h, owner, &mod_name, &mod_rec, &mod_idx)) {
                        if (key.is_qualified()) {
                            const bool matched_mod = mod_rec
                                ? module_record_matches_qualifier(*mod_rec, key.qualifier)
                                : (!mod_name.empty() && same(key.qualifier, mod_name));
                            if (!matched_mod) continue;
                        }
                        const std::string canonical_mod = mod_rec
                            ? ("#" + std::to_string(mod_idx))
                            : to_lower_ascii(mod_name);
                        easy_lang::CallCandidate cand;
                        cand.payload = push_handler(h);
                        if (!canonical_mod.empty()) {
                            cand.canonical_dedup_key = "mod:" + canonical_mod;
                        }
                        cand.requires_preserve = true;
                        out.add(std::move(cand));
                        continue;
                    }
                    if (key.is_qualified() && !same(key.qualifier, owner->name)) {
                        continue;
                    }
                    out.add_payload(push_handler(h));
                }
            }

            if (!self.proj_.moduleRecords.modules.empty()) {
                if (const auto mit = sym.sdk_mod_cmds_by_low_name.find(key_name_low);
                    mit != sym.sdk_mod_cmds_by_low_name.end()) {
                    for (const auto* cmd : mit->second) {
                        std::string canonical_mod;
                        if (!sym.matches_module_source_alias(cmd->source, key_source_low, canonical_mod)) {
                            continue;
                        }
                        easy_lang::CallCandidate cand;
                        cand.payload = push_pending_module();
                        if (!canonical_mod.empty()) {
                            cand.canonical_dedup_key = "mod:" + canonical_mod;
                        }
                        cand.requires_preserve = true;
                        out.add(std::move(cand));
                    }
                }
            }

            if (self.live_extra_) {
                for (const auto& es : self.live_extra_->subs) {
                    if (!same(es.handler.name, key.name)) continue;
                    if (key.is_qualified() && !same(es.assembly_name, key.qualifier)) continue;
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
                    out.add_payload(push_handler(&es.handler));
                }
            }
        }

        // Tier 6: 支持库全局命令（含英文别名、隐藏 spec:: 兼容回退与平台检查）
        void lookup_sdk_global_command(const easy_lang::QualifiedCallName& key,
                                       easy_lang::CallCandidateCollector& out) override {
            auto emit_sdk_cmd = [&](const SdkCommandMeta* sc) {
                const auto* lib_info = self.sdk_.find_library_info(sc->library_slot);
                const bool is_spec_compat = sc->hidden && lib_info &&
                    eobjparse::library_identity::matches(lib_info->guid, "A512548E76954B6E92C21055517615B0");
                easy_lang::CallCandidate cand;
                cand.payload = push_sdk(sc);
                cand.canonical_dedup_key =
                    std::to_string(sc->library_slot) + ":" + std::to_string(sc->command_id);
                cand.is_hidden_compat = is_spec_compat;
                out.add(std::move(cand));
            };

            std::string reason;
            bool sdk_ambiguous = false;
            const SdkCommandMeta* sdk_cmd = self.sdk_.find_global_command(spelling, target_os, &reason, &sdk_ambiguous);
            if (sdk_cmd) {
                emit_sdk_cmd(sdk_cmd);
                return;
            }
            if (sdk_ambiguous) {
                easy_lang::CallCandidate amb;
                amb.is_pre_ambiguous = true;
                amb.diagnostic_reason = std::move(reason);
                out.add(std::move(amb));
                return;
            }
            if (key.is_qualified()) {
                const std::string key_source_low = to_lower_ascii(key.qualifier);
                if (const auto lit = sym.lib_slots_by_alias.find(key_source_low);
                    lit != sym.lib_slots_by_alias.end()) {
                    bool any_emitted = false;
                    bool any_unavailable = false;
                    for (const uint16_t slot : lit->second) {
                        bool slot_unavail = false;
                        if (const auto* sc = self.sdk_.find_global_command_in_slot(slot, key.name, ext_os, &slot_unavail)) {
                            emit_sdk_cmd(sc);
                            any_emitted = true;
                        } else if (slot_unavail) {
                            any_unavailable = true;
                        }
                    }
                    if (any_emitted) return;
                    if (any_unavailable && reason.empty()) {
                        reason = easy_lang::CallResolver::format_unavailable_error(
                            spelling, target_os_display_name(ext_os));
                    }
                }
            }
            if (!reason.empty()) {
                easy_lang::CallCandidate unavail;
                unavail.is_unavailable = true;
                unavail.diagnostic_reason = std::move(reason);
                out.add(std::move(unavail));
            }
        }

        // Tier 7: 经典窗口省略窗口名隐式调用根窗口方法（触发 W2001 警告）
        void lookup_implicit_window_root_method(const easy_lang::QualifiedCallName& key,
                                                easy_lang::CallCandidateCollector& out) override {
            const eobjparse::sections::Form* cur_form = nullptr;
            if (!self.is_classic_window_assembly(&cur_form) || !cur_form) return;
            const uint32_t root_type = window_root_type(&self.sdk_);
            const auto* root_tm = root_type != 0u ? self.sdk_.find_type_by_id(root_type) : nullptr;
            const auto* method = (root_tm && self.sdk_.type_available(*root_tm, target_os))
                ? self.sdk_.find_method(root_type, key.name) : nullptr;
            if (method && self.sdk_.command_available(*method, target_os)) {
                easy_lang::CallCandidate cand;
                cand.payload = push_sdk(method);
                cand.implicit_form_label = cur_form->name;
                cand.implicit_method_label = method->name;
                out.add(std::move(cand));
            }
        }

        // Tier 8: 跨窗口非公开子程序回退查找（唯一命中）
        void lookup_cross_window_private_handler(const easy_lang::QualifiedCallName& key,
                                                 easy_lang::CallCandidateCollector& out) override {
            if (!sym.windows_enabled) return;
            const std::string key_name_low = to_lower_ascii(key.name);
            if (const auto hit = sym.handlers_by_low_name.find(key_name_low);
                hit != sym.handlers_by_low_name.end()) {
                for (const auto* h : hit->second) {
                    if (h->assembly == self.cur_asm_.id || h->IsPublic()) continue;
                    const auto* owner = sym.find_assembly(h->assembly);
                    if (!owner || !owner->IsWindow()) continue;
                    if (sym.is_imported_handler(self.proj_, *h, owner)) continue;
                    if (sym.has_compile_target &&
                        (!sym.is_decl_enabled(self.proj_, *owner) || !sym.is_decl_enabled(self.proj_, *h))) {
                        continue;
                    }
                    out.add_payload(push_handler(h));
                }
            }
        }
    };

    Adapter adapter(*this, sym, spelling, target_os, ext_os, entries, env_warnings_);
    easy_lang::CallResolveOptions opts;
    opts.unavailable_sdk_policy = easy_lang::UnavailableSdkPolicy::ReportDiagnostic;
    opts.emit_implicit_window_warning = true;
    opts.target_platform_label = target_os_display_name(ext_os);

    const easy_lang::CallResolveResult res = easy_lang::resolve_call(spelling, adapter, opts);
    if (!res.resolved()) {
        if (!res.error.empty()) {
            out_error = res.error;
        }
        return std::nullopt;
    }

    const Entry& chosen = entries[static_cast<size_t>(res.selected->payload)];
    switch (chosen.kind) {
        case Entry::Kind::Handler:
            return make_user_call(*chosen.handler);
        case Entry::Kind::Dll:
            return make_dll_call(*chosen.dll);
        case Entry::Kind::PendingModuleText: {
            easy_lang::ResolvedCall pending_call;
            pending_call.command_id = 0u;
            pending_call.library_slot = eobjparse::program::CallLibrary::kPendingText;
            pending_call.expected_args = -1;
            pending_call.varargs = true;
            return pending_call;
        }
        case Entry::Kind::Sdk:
            return make_sdk_call(*chosen.sdk);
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

} // namespace easycore_ide::core::detail
