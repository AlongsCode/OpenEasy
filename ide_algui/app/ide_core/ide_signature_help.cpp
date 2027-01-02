#include "ide_signature_help_internal.hpp"
#include "ide_window_types.hpp"

#include "easy_lang/call_resolver.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/library_identity.hpp"

#include <algorithm>
#include <unordered_set>

namespace easycore_ide::core {

namespace completion_detail {

using namespace signature_help_detail;

bool resolve_callee_signature_impl(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   std::string_view callee_expr,
                                   SignatureHelpResult& out) {
    callee_expr = trim_easy_ws_sv(callee_expr);
    if (callee_expr.empty()) return false;
    if (callee_expr.front() == '.') callee_expr.remove_prefix(1);
    else if (callee_expr.starts_with("．")) callee_expr.remove_prefix(3);
    callee_expr = trim_easy_ws_sv(callee_expr);
    if (callee_expr.empty()) return false;

    const std::string norm_callee_buf = easy_lang::normalize_qualified_call_spelling(callee_expr);
    callee_expr = norm_callee_buf;

    // 3a) 对象方法 / 类方法调用：`recv.方法 (...)`
    size_t dot_pos = 0, dot_len = 0;
    if (find_last_dot_utf8(callee_expr, dot_pos, dot_len) && dot_pos > 0) {
        const std::string_view recv_expr = callee_expr.substr(0, dot_pos);
        const std::string_view method_name = trim_easy_ws_sv(callee_expr.substr(dot_pos + dot_len));
        if (method_name.empty()) return false;

        const ResolvedType owner = resolve_receiver_expr(req, live, recv_expr);
        if (owner.valid()) {
            if (owner.live_class) {
                for (const auto& m : owner.live_class->methods) {
                    if (m.name == method_name) {
                        fill_sig_from_live_sub(m, "类方法", out);
                        out.callee_name = owner.live_class->name + "." + m.name;
                        return true;
                    }
                }
            }
            if (req.project && edk::ids::AssemblyKindOf(owner.type_id) == edk::ids::AssemblyKind::Class) {
                uint32_t cur_cls = owner.type_id;
                std::unordered_set<uint32_t> seen_cls;
                while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
                    for (const auto& h : req.project->program.handlers) {
                        if (h.assembly == cur_cls && h.name == method_name) {
                            fill_sig_from_handler(h, req.project, req.sdk, "类方法", out);
                            out.callee_name = owner.display_name + "." + h.name;
                            return true;
                        }
                    }
                    const auto* cls_asm = req.project->program.FindAssembly(cur_cls);
                    cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
                }
            }
            const uint32_t sdk_tid = (edk::ids::AllType(owner.type_id) == edk::ids::kKindForm)
                ? window_root_type(req.sdk) : owner.type_id;
            if (req.sdk && edk::ids::IsLibraryDataType(sdk_tid)) {
                if (const auto* cmd = find_sdk_method_for_req(req, sdk_tid, method_name)) {
                    fill_sig_from_sdk_cmd(*cmd, req.project, req.sdk, "对象方法", out);
                    if (!owner.display_name.empty()) out.callee_name = owner.display_name + "." + cmd->name;
                    return true;
                }
            }
        }
        return false;
    }

    // 3b) 直接调用：统一委托给 easy_lang::CallResolver 8 层规范优先级策略引擎
    const bool windows_on = !req.project || project_windows_enabled(*req.project);
    const auto target_os = request_target_os(req);
    const auto ext_os = edk::platform::from_legacy_os(target_os);

    struct SigEntry {
        enum class Kind : uint8_t {
            LiveSub,
            LiveDll,
            SavedHandler,
            SavedDll,
            SdkModuleCmd,
            SdkCmd,
            WindowRootMethod,
            SyntheticCondSwitch,
            SyntheticSwitch,
        };
        Kind                                     kind = Kind::LiveSub;
        const LiveSubDecl*                       live_sub = nullptr;
        const LiveDllDecl*                       live_dll = nullptr;
        const eobjparse::sections::Handler*      handler = nullptr;
        const eobjparse::sections::DllCommand*   dll = nullptr;
        const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
        const ModuleCommand*                     sdk_mod = nullptr;
        const SdkCommandMeta*                    sdk_cmd = nullptr;
        std::string                              kind_tag;
        std::string                              mod_display;
    };
    std::vector<SigEntry> entries;

    struct Adapter final : easy_lang::CallLookupAdapter {
        const CompletionRequest& req;
        const LiveSymbolIndex&   live;
        std::string_view         callee_expr;
        bool                     windows_on;
        edk::platform::ExtOs     ext_os;
        std::vector<SigEntry>&   entries;

        Adapter(const CompletionRequest& r,
                const LiveSymbolIndex& l,
                std::string_view expr,
                bool win_on,
                edk::platform::ExtOs eos,
                std::vector<SigEntry>& e) noexcept
            : req(r), live(l), callee_expr(expr), windows_on(win_on), ext_os(eos), entries(e) {}

        uint64_t push(SigEntry entry) {
            entries.push_back(std::move(entry));
            return static_cast<uint64_t>(entries.size() - 1u);
        }

        bool is_cur_live_sub(const LiveSubDecl& s) const noexcept {
            return s.in_active_assembly ||
                   (!s.owner_assembly.empty() && req.assembly && ascii_iequal(s.owner_assembly, req.assembly->name)) ||
                   (!s.owner_assembly.empty() && !live.active_asm_name.empty() &&
                    ascii_iequal(s.owner_assembly, live.active_asm_name));
        }

        // Tier 1: 当前类及基类方法（实时优先，其次已保存当前类及基类链）
        void lookup_current_class_method(const easy_lang::QualifiedCallName& key,
                                         easy_lang::CallCandidateCollector& out) override {
            if (live.active_is_class) {
                for (const auto& cls : live.classes) {
                    if (!ascii_iequal(cls.name, live.active_asm_name)) continue;
                    for (const auto& m : cls.methods) {
                        if (ascii_iequal(m.name, key.name)) {
                            SigEntry e;
                            e.kind = SigEntry::Kind::LiveSub;
                            e.live_sub = &m;
                            e.kind_tag = "类方法";
                            out.add_payload(push(std::move(e)));
                            return;
                        }
                    }
                }
            }
            if (req.project && req.assembly && req.assembly->IsClass() &&
                declaration_enabled(*req.project, *req.assembly)) {
                uint32_t cur_cls = req.assembly->id;
                std::unordered_set<uint32_t> seen_cls;
                while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
                    for (const auto& h : req.project->program.handlers) {
                        if (h.assembly != cur_cls) continue;
                        if (!ascii_iequal(h.name, key.name) || !declaration_enabled(*req.project, h)) continue;
                        SigEntry e;
                        e.kind = SigEntry::Kind::SavedHandler;
                        e.handler = &h;
                        e.kind_tag = "类方法";
                        out.add_payload(push(std::move(e)));
                        return;
                    }
                    const auto* cls_asm = req.project->program.FindAssembly(cur_cls);
                    cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
                }
            }
        }

        // Tier 2: 当前非类程序集子程序（实时活动页优先，其次已保存当前程序集）
        void lookup_current_assembly_handler(const easy_lang::QualifiedCallName& key,
                                             easy_lang::CallCandidateCollector& out) override {
            for (const auto& s : live.subs) {
                if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
                if (s.owner_is_window && !windows_on) continue;
                if (!is_cur_live_sub(s)) continue;
                if (key.is_qualified() && (live.active_is_class || !ascii_iequal(s.owner_assembly, key.qualifier))) {
                    continue;
                }
                if (ascii_iequal(s.name, key.name)) {
                    SigEntry e;
                    e.kind = SigEntry::Kind::LiveSub;
                    e.live_sub = &s;
                    e.kind_tag = "子程序";
                    out.add_payload(push(std::move(e)));
                    return;
                }
            }
            if (req.project && req.assembly && !req.assembly->IsClass() &&
                declaration_enabled(*req.project, *req.assembly) &&
                !(req.assembly->IsWindow() && !windows_on) &&
                (!key.is_qualified() || ascii_iequal(req.assembly->name, key.qualifier))) {
                for (const auto& h : req.project->program.handlers) {
                    if (h.assembly != req.assembly->id) continue;
                    if (!ascii_iequal(h.name, key.name) || !declaration_enabled(*req.project, h)) continue;
                    SigEntry e;
                    e.kind = SigEntry::Kind::SavedHandler;
                    e.handler = &h;
                    e.kind_tag = "子程序";
                    out.add_payload(push(std::move(e)));
                    return;
                }
            }
        }

        // Tier 3: 宿主工程本地 DLL 命令（实时优先，其次已保存非隐藏）
        void lookup_local_dll_command(const easy_lang::QualifiedCallName& key,
                                      easy_lang::CallCandidateCollector& out) override {
            for (const auto& d : live.dll_cmds) {
                if (ascii_iequal(d.name, key.name) || (!d.api.empty() && ascii_iequal(d.api, key.name))) {
                    SigEntry e;
                    e.kind = SigEntry::Kind::LiveDll;
                    e.live_dll = &d;
                    out.add_payload(push(std::move(e)));
                    return;
                }
            }
            if (req.project) {
                for (const auto& d : req.project->program.dllCommands) {
                    if (d.IsHidden() || !declaration_enabled(*req.project, d)) continue;
                    if (ascii_iequal(d.name, key.name)) {
                        SigEntry e;
                        e.kind = SigEntry::Kind::SavedDll;
                        e.dll = &d;
                        out.add_payload(push(std::move(e)));
                        return;
                    }
                }
            }
        }

        // Tier 4: 导入易模块公开 DLL 命令桩（单模块立即命中；多模块歧义不回退到支持库英文别名）
        void lookup_imported_module_dll_command(const easy_lang::QualifiedCallName& key,
                                                easy_lang::CallCandidateCollector& out) override {
            if (!req.project) return;
            for (const auto& d : req.project->program.dllCommands) {
                if (!d.IsHidden() || !declaration_enabled(*req.project, d)) continue;
                if (!ascii_iequal(d.name, key.name)) continue;
                const eobjparse::sections::ModuleRecord* mod_rec = find_module_record_for_id(*req.project, d.id);
                if (key.is_qualified() && (!mod_rec || !module_record_matches_qualifier(*mod_rec, key.qualifier))) {
                    continue;
                }
                SigEntry e;
                e.kind = SigEntry::Kind::SavedDll;
                e.dll = &d;
                e.mod_rec = mod_rec;
                std::string dedup_key;
                if (mod_rec) {
                    const size_t mod_idx = static_cast<size_t>(mod_rec - req.project->moduleRecords.modules.data());
                    dedup_key = "#" + std::to_string(mod_idx);
                }
                out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
            }
        }

        // Tier 5: 跨程序集/导入模块公开子程序、非活动实时页子程序与待解析模块文本命令
        void lookup_cross_assembly_or_module_handler(const easy_lang::QualifiedCallName& key,
                                                     easy_lang::CallCandidateCollector& out) override {
            // 5a) 非活动编辑页中的实时子程序（优先覆盖同程序集已保存版本）
            for (const auto& s : live.subs) {
                if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
                if (s.owner_is_window && !windows_on) continue;
                if (is_cur_live_sub(s)) continue;
                if (!key.is_qualified() && s.owner_is_window && !s.is_public) continue;
                if (!ascii_iequal(s.name, key.name)) continue;
                if (key.is_qualified() && !ascii_iequal(s.owner_assembly, key.qualifier)) continue;
                SigEntry e;
                e.kind = SigEntry::Kind::LiveSub;
                e.live_sub = &s;
                e.kind_tag = "子程序";
                std::string dedup_key = !s.owner_assembly.empty()
                    ? ("asm:" + fold_ident_key(s.owner_assembly)) : std::string{};
                out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
            }

            // 5b) 已保存跨程序集子程序与导入模块公开子程序桩
            if (req.project) {
                for (const auto& h : req.project->program.handlers) {
                    if (req.assembly && h.assembly == req.assembly->id) continue;
                    if (!ascii_iequal(h.name, key.name) || !declaration_enabled(*req.project, h)) continue;
                    const auto* owner = req.project->program.FindAssembly(h.assembly);
                    if (owner && !declaration_enabled(*req.project, *owner)) continue;
                    std::string_view mod_name;
                    const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
                    if (is_imported_module_handler(*req.project, h, owner, &mod_name, &mod_rec)) {
                        if (owner && owner->IsClass()) continue;
                        if (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class) {
                            continue;
                        }
                        if (key.is_qualified()) {
                            const bool matched_mod = mod_rec
                                ? module_record_matches_qualifier(*mod_rec, key.qualifier)
                                : (!mod_name.empty() && ascii_iequal(mod_name, key.qualifier));
                            if (!matched_mod) continue;
                        }
                        const std::string cur_mod_key = mod_rec
                            ? ("mod:#" + std::to_string(static_cast<size_t>(mod_rec - req.project->moduleRecords.modules.data())))
                            : (!mod_name.empty() ? ("mod:" + fold_ident_key(mod_name)) : std::string{});
                        const std::string cur_mod_disp = !mod_name.empty()
                            ? std::string(mod_name)
                            : (mod_rec ? std::string(module_path_stem(mod_rec->path)) : std::string{});
                        SigEntry e;
                        e.kind = SigEntry::Kind::SavedHandler;
                        e.handler = &h;
                        e.kind_tag = cur_mod_disp.empty() ? "子程序" : "易模块";
                        e.mod_display = cur_mod_disp;
                        out.add_payload(push(std::move(e)), 0u, cur_mod_key);
                        continue;
                    }
                    const bool is_class = (owner && owner->IsClass()) ||
                        (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
                    if (is_class) continue;
                    if (owner && owner->IsWindow() && !windows_on) continue;
                    if (key.is_qualified()) {
                        if (!owner || !ascii_iequal(owner->name, key.qualifier)) continue;
                    } else if (owner && owner->IsWindow() && !h.IsPublic()) {
                        continue;
                    }
                    SigEntry e;
                    e.kind = SigEntry::Kind::SavedHandler;
                    e.handler = &h;
                    e.kind_tag = "子程序";
                    std::string dedup_key = owner ? ("asm:" + fold_ident_key(owner->name)) : std::string{};
                    out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
                }
            }

            // 5c) SDK 模块命令索引（与已保存模块桩按规范模块键去重）
            if (req.sdk) {
                for (const auto& entry : req.sdk->module_commands()) {
                    if (!ascii_iequal(entry.name, key.name)) continue;
                    std::string canonical_mod_key;
                    bool matched_qual = !key.is_qualified() || ascii_iequal(entry.source, key.qualifier);
                    if (req.project) {
                        for (size_t mi = 0; mi < req.project->moduleRecords.modules.size(); ++mi) {
                            const auto& mod = req.project->moduleRecords.modules[mi];
                            if (module_record_matches_qualifier(mod, entry.source)) {
                                if (canonical_mod_key.empty()) {
                                    canonical_mod_key = "mod:#" + std::to_string(mi);
                                }
                                if (key.is_qualified() && module_record_matches_qualifier(mod, key.qualifier)) {
                                    matched_qual = true;
                                    canonical_mod_key = "mod:#" + std::to_string(mi);
                                    break;
                                }
                            }
                        }
                    }
                    if (!matched_qual) continue;
                    if (canonical_mod_key.empty() && !entry.source.empty()) {
                        canonical_mod_key = "mod:" + fold_ident_key(entry.source);
                    }
                    SigEntry e;
                    e.kind = SigEntry::Kind::SdkModuleCmd;
                    e.sdk_mod = &entry;
                    out.add_payload(push(std::move(e)), 0u, std::move(canonical_mod_key));
                }
            }
        }

        // Tier 6: 支持库全局命令（含英文别名 eg、隐藏 spec:: 兼容与合成流控关键字）
        void lookup_sdk_global_command(const easy_lang::QualifiedCallName& key,
                                       easy_lang::CallCandidateCollector& out) override {
            if (!key.is_qualified()) {
                if (key.name == "条件判断" || key.name == "条件判断开始") {
                    SigEntry e;
                    e.kind = SigEntry::Kind::SyntheticCondSwitch;
                    out.add_payload(push(std::move(e)));
                    return;
                }
                if (key.name == "判断开始") {
                    SigEntry e;
                    e.kind = SigEntry::Kind::SyntheticSwitch;
                    out.add_payload(push(std::move(e)));
                    return;
                }
            }
            if (!req.sdk) return;

            auto emit_sdk = [&](const SdkCommandMeta* sc) {
                const auto* li = req.sdk->find_library_info(sc->library_slot);
                const bool is_spec_compat = sc->hidden && li &&
                    eobjparse::library_identity::matches(li->guid, "A512548E76954B6E92C21055517615B0");
                SigEntry e;
                e.kind = SigEntry::Kind::SdkCmd;
                e.sdk_cmd = sc;
                easy_lang::CallCandidate cand;
                cand.payload = push(std::move(e));
                cand.canonical_dedup_key =
                    std::to_string(sc->library_slot) + ":" + std::to_string(sc->command_id);
                cand.is_hidden_compat = is_spec_compat;
                out.add(std::move(cand));
            };

            std::string reason;
            bool sdk_ambiguous = false;
            const SdkCommandMeta* cmd = req.sdk->find_global_command(callee_expr, ext_os, &reason, &sdk_ambiguous);
            if (cmd) {
                emit_sdk(cmd);
                return;
            }
            if (sdk_ambiguous) {
                easy_lang::CallCandidate amb;
                amb.is_pre_ambiguous = true;
                amb.diagnostic_reason = std::move(reason);
                out.add(std::move(amb));
                return;
            }
            if (key.is_qualified() && req.project) {
                bool any_emitted = false;
                bool any_unavail = false;
                for (size_t li = 0; li < req.project->program.libraries.size(); ++li) {
                    const uint16_t slot = static_cast<uint16_t>(li);
                    if (!matches_library_descriptor_qualifier(slot, req.project->program.libraries[li], key.qualifier)) {
                        continue;
                    }
                    bool slot_unavail = false;
                    if (const auto* sc = req.sdk->find_global_command_in_slot(slot, key.name, ext_os, &slot_unavail)) {
                        emit_sdk(sc);
                        any_emitted = true;
                    } else if (slot_unavail) {
                        any_unavail = true;
                    }
                }
                if (any_emitted) return;
                if (any_unavail && reason.empty()) {
                    reason = easy_lang::CallResolver::format_unavailable_error(
                        callee_expr, target_os_display_name(ext_os));
                }
            }
            if (!reason.empty()) {
                easy_lang::CallCandidate unavail;
                unavail.is_unavailable = true;
                unavail.diagnostic_reason = std::move(reason);
                out.add(std::move(unavail));
            }
        }

        // Tier 7: 经典窗口省略窗口名隐式调用根窗口方法
        void lookup_implicit_window_root_method(const easy_lang::QualifiedCallName& key,
                                                easy_lang::CallCandidateCollector& out) override {
            if (!req.sdk || !req.project || !req.assembly || !windows_on) return;
            if (!req.assembly->IsWindow() || req.assembly->owner == 0u ||
                req.project->systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
                return;
            }
            if (const uint32_t root_type = window_root_type(req.sdk); root_type != 0u) {
                const SdkTypeMeta* root_tm = req.sdk->find_type_by_id(root_type);
                const SdkCommandMeta* method = (root_tm && sdk_type_allowed(req, *root_tm))
                    ? req.sdk->find_method(root_type, key.name) : nullptr;
                if (method && sdk_cmd_allowed(req, *method)) {
                    SigEntry e;
                    e.kind = SigEntry::Kind::WindowRootMethod;
                    e.sdk_cmd = method;
                    out.add_payload(push(std::move(e)));
                }
            }
        }

        // Tier 8: 跨窗口非公开子程序回退查找（唯一命中）
        void lookup_cross_window_private_handler(const easy_lang::QualifiedCallName& key,
                                                 easy_lang::CallCandidateCollector& out) override {
            if (!windows_on) return;
            for (const auto& s : live.subs) {
                if (!s.owner_class.empty() || !s.owner_is_window || s.is_public) continue;
                if (is_cur_live_sub(s) || !ascii_iequal(s.name, key.name)) continue;
                SigEntry e;
                e.kind = SigEntry::Kind::LiveSub;
                e.live_sub = &s;
                e.kind_tag = "子程序";
                std::string dedup_key = !s.owner_assembly.empty()
                    ? ("asm:" + fold_ident_key(s.owner_assembly)) : std::string{};
                out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
            }
            if (!req.project) return;
            for (const auto& h : req.project->program.handlers) {
                if (!ascii_iequal(h.name, key.name) || h.IsPublic() || !declaration_enabled(*req.project, h)) continue;
                if (req.assembly && h.assembly == req.assembly->id) continue;
                const auto* owner = req.project->program.FindAssembly(h.assembly);
                if (!owner || !owner->IsWindow() || !declaration_enabled(*req.project, *owner)) continue;
                if (is_imported_module_handler(*req.project, h, owner)) continue;
                SigEntry e;
                e.kind = SigEntry::Kind::SavedHandler;
                e.handler = &h;
                e.kind_tag = "子程序";
                out.add_payload(push(std::move(e)), 0u, "asm:" + fold_ident_key(owner->name));
            }
        }
    };

    Adapter adapter(req, live, callee_expr, windows_on, ext_os, entries);
    easy_lang::CallResolveOptions opts;
    opts.unavailable_sdk_policy = easy_lang::UnavailableSdkPolicy::ReportDiagnostic;
    opts.emit_implicit_window_warning = false;

    const easy_lang::CallResolveResult res = easy_lang::resolve_call(callee_expr, adapter, opts);
    if (!res.resolved()) {
        return false;
    }

    const SigEntry& chosen = entries[static_cast<size_t>(res.selected->payload)];
    switch (chosen.kind) {
        case SigEntry::Kind::LiveSub:
            fill_sig_from_live_sub(*chosen.live_sub, chosen.kind_tag, out);
            if (res.split_name.is_qualified()) out.callee_name = std::string(callee_expr);
            return true;
        case SigEntry::Kind::LiveDll:
            fill_sig_from_live_dll(*chosen.live_dll, out);
            return true;
        case SigEntry::Kind::SavedHandler:
            fill_sig_from_handler(*chosen.handler, req.project, req.sdk, chosen.kind_tag, out);
            if (!chosen.mod_display.empty()) {
                out.library_name = chosen.mod_display;
            }
            if (res.split_name.is_qualified()) out.callee_name = std::string(callee_expr);
            return true;
        case SigEntry::Kind::SavedDll:
            fill_sig_from_saved_dll(*chosen.dll, chosen.mod_rec, req.project, req.sdk,
                                    callee_expr, res.split_name.is_qualified(), out);
            return true;
        case SigEntry::Kind::SdkModuleCmd:
            fill_sig_from_sdk_module_cmd(*chosen.sdk_mod, callee_expr, res.split_name.is_qualified(), out);
            return true;
        case SigEntry::Kind::SdkCmd:
            fill_sig_from_sdk_cmd(*chosen.sdk_cmd, req.project, req.sdk,
                                  chosen.sdk_cmd->library_slot == 0u ? "核心命令" : "支持库命令", out);
            if (res.split_name.is_qualified()) out.callee_name = std::string(callee_expr);
            return true;
        case SigEntry::Kind::WindowRootMethod:
            fill_sig_from_sdk_cmd(*chosen.sdk_cmd, req.project, req.sdk, "窗口方法", out);
            return true;
        case SigEntry::Kind::SyntheticCondSwitch:
            fill_sig_synthetic_cond_switch(out);
            return true;
        case SigEntry::Kind::SyntheticSwitch:
            fill_sig_synthetic_switch(out);
            return true;
    }
    return false;
}

} // namespace completion_detail

SignatureHelpResult resolve_signature_help(const CompletionRequest& req) {
    SignatureHelpResult out;
    if (req.role != CompletionCellRole::Statement) return out;

    const size_t caret = std::min(req.caret_byte, req.line_utf8.size());
    const std::string_view before = req.line_utf8.substr(0, caret);
    if (before.empty()) return out;

    // 1) 前向扫描 [0, caret)：跳过字符串字面量、遇注释立即退出，匹配嵌套括号与逗号深度
    struct Frame {
        char    kind = '(';
        size_t  byte_pos = 0;
        int32_t commas = 0;
    };
    std::vector<Frame> stack;
    QuoteScannerState qs;

    auto pop_matching = [&](char open_kind) {
        for (size_t k = stack.size(); k-- > 0; ) {
            if (stack[k].kind == open_kind) {
                stack.resize(k);
                return;
            }
        }
    };

    for (size_t i = 0; i < before.size(); ) {
        if (const size_t n = qs.try_consume(before, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(before[i]);
        // 注释起止：光标位于注释内，不弹参数签名
        if (c == '\'' || (c == '/' && i + 1 < before.size() && before[i + 1] == '/') ||
            before.substr(i).starts_with("‘") || before.substr(i).starts_with("’")) {
            return out;
        }

        if (before.substr(i).starts_with("（")) { stack.push_back({'(', i, 0}); i += 3; continue; }
        if (before.substr(i).starts_with("）")) { pop_matching('('); i += 3; continue; }
        if (before.substr(i).starts_with("［")) { stack.push_back({'[', i, 0}); i += 3; continue; }
        if (before.substr(i).starts_with("］")) { pop_matching('['); i += 3; continue; }
        if (before.substr(i).starts_with("｛")) { stack.push_back({'{', i, 0}); i += 3; continue; }
        if (before.substr(i).starts_with("｝")) { pop_matching('{'); i += 3; continue; }
        if (before.substr(i).starts_with("，")) {
            if (!stack.empty() && stack.back().kind == '(') ++stack.back().commas;
            i += 3;
            continue;
        }

        if (c == '(') stack.push_back({'(', i, 0});
        else if (c == ')') pop_matching('(');
        else if (c == '[') stack.push_back({'[', i, 0});
        else if (c == ']') pop_matching('[');
        else if (c == '{') stack.push_back({'{', i, 0});
        else if (c == '}') pop_matching('{');
        else if (c == ',') {
            if (!stack.empty() && stack.back().kind == '(') ++stack.back().commas;
        }
        ++i;
    }

    // 找到最内层未闭合的调用括号 '('
    size_t call_idx = std::string::npos;
    for (size_t k = stack.size(); k-- > 0; ) {
        if (stack[k].kind == '(') { call_idx = k; break; }
    }
    if (call_idx == std::string::npos) return out;

    const size_t open_pos = stack[call_idx].byte_pos;
    const int32_t active_param = stack[call_idx].commas;

    // 2) 提取左括号之前的被调用表达式
    const std::string_view pre = trim_easy_ws_sv(before.substr(0, open_pos));
    if (pre.empty()) return out;
    const size_t chain_start = completion_detail::find_expr_chain_start(pre);
    const std::string_view callee_expr = trim_easy_ws_sv(pre.substr(chain_start));
    if (callee_expr.empty()) return out;

    const LiveSymbolIndex live = build_live_index(req);
    out.active_param = active_param;
    out.open_paren_byte = open_pos;
    (void)completion_detail::resolve_callee_signature_impl(req, live, callee_expr, out);
    return out;
}

SignatureHelpResult resolve_call_signature(const CompletionRequest& req, std::string_view callee_expr) {
    SignatureHelpResult out;
    callee_expr = trim_easy_ws_sv(callee_expr);
    if (callee_expr.empty()) return out;
    const LiveSymbolIndex live = build_live_index(req);
    (void)completion_detail::resolve_callee_signature_impl(req, live, callee_expr, out);
    return out;
}

} // namespace easycore_ide::core
