#include "ide_hover_tip_internal.hpp"
#include "ide_lib_hint_table.hpp"

#include "easy_lang/call_resolver.hpp"
#include "edk/ids.hpp"

#include <cstdint>
#include <unordered_set>

namespace easycore_ide::core::hover_tip_detail {

using namespace completion_detail;

bool build_callable_hover_tip(const CompletionRequest& creq,
                              const LiveSymbolIndex& live,
                              std::string_view expr,
                              bool is_sub_ptr,
                              HoverTipResult& out,
                              const std::string& decl_attr_name,
                              const std::string& decl_attr_value,
                              const std::vector<std::string>& param_attr_names,
                              const std::vector<std::string>& param_attr_values,
                              const std::vector<std::pair<std::string, std::string>>& sub_attrs,
                              const std::vector<std::vector<std::pair<std::string, std::string>>>& param_attrs) {
    SignatureHelpResult sig;
    if (!resolve_callee_signature_impl(creq, live, expr, sig) || !sig.active) {
        return false;
    }

    out.active = true;
    out.kind = is_sub_ptr ? CompletionKind::Keyword : CompletionKind::Command;
    out.kind_tag = is_sub_ptr ? "子程序指针" : sig.kind_tag;
    out.title = is_sub_ptr ? ("&" + sig.callee_name) : sig.callee_name;
    out.return_type = is_sub_ptr ? "子程序指针" : sig.return_type;
    out.signature = format_sig_params_compact(sig);

    // 补充来源元信息、备注与命令中文说明
    std::string meta_a;
    std::string meta_b;
    std::string desc;

    if (is_sub_ptr && !sig.return_type.empty()) {
        meta_a = "目标返回: " + sig.return_type;
    }

    // 1) 非 SDK 命令：点成员类方法走类表匹配；直接调用统一委托给 easy_lang::CallResolver 8 层策略引擎
    bool matched_user = false;
    bool table_public = false; // 子程序/方法是否公开（提示表格「公开」列）
    if (!sig.is_sdk) {
        const bool has_dot = (sig.callee_name.find('.') != std::string::npos);
        if (has_dot) {
            for (const auto& cls : live.classes) {
                for (const auto& m : cls.methods) {
                    if ((cls.name + "." + m.name) == sig.callee_name) {
                        matched_user = true;
                        if (m.is_public) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                        meta_b = "所属类: " + cls.name;
                        desc = m.remark;
                        break;
                    }
                }
                if (matched_user) break;
            }
            if (!matched_user && creq.project) {
                for (const auto& h : creq.project->program.handlers) {
                    if (!declaration_enabled(*creq.project, h)) continue;
                    if (sig.callee_name.size() <= h.name.size() + 1u ||
                        !sig.callee_name.ends_with("." + h.name)) {
                        continue;
                    }
                    const auto* a = creq.project->program.FindAssembly(h.assembly);
                    if (a && !declaration_enabled(*creq.project, *a)) continue;
                    std::string_view mod_name;
                    const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
                    if (is_imported_module_handler(*creq.project, h, a, &mod_name, &mod_rec)) {
                        const std::string mod_disp = !mod_name.empty()
                            ? std::string(mod_name)
                            : (mod_rec ? std::string(module_path_stem(mod_rec->path)) : std::string{});
                        matched_user = true;
                        if (h.IsPublic()) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                        if (a && a->IsClass()) {
                            meta_b = join_meta("所属类: " + a->name,
                                !mod_disp.empty() ? ("所属易模块: " + mod_disp) : std::string{});
                        } else if (!mod_disp.empty()) {
                            meta_b = "所属易模块: " + mod_disp;
                        }
                        desc = h.remark;
                        break;
                    }
                    matched_user = true;
                    if (h.IsPublic()) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                    if (a) {
                        meta_b = std::string(a->IsClass() ? "所属类: " : "所属程序集: ") + a->name;
                    }
                    desc = h.remark;
                    break;
                }
            }
        } else {
            std::string_view norm_sv = trim_easy_ws_sv(expr);
            if (!norm_sv.empty() && norm_sv.front() == '.') norm_sv.remove_prefix(1);
            else if (norm_sv.starts_with("．")) norm_sv.remove_prefix(3);
            norm_sv = trim_easy_ws_sv(norm_sv);
            const std::string norm_expr = easy_lang::normalize_qualified_call_spelling(norm_sv);
            const bool windows_on = !creq.project || project_windows_enabled(*creq.project);

            struct HoverEntry {
                enum class Kind : uint8_t {
                    LiveSub,
                    LiveClassMethod,
                    LiveDll,
                    SavedHandler,
                    SavedDll,
                    SdkModuleCmd,
                };
                Kind                                     kind = Kind::LiveSub;
                const LiveSubDecl*                       live_sub = nullptr;
                const LiveClassDecl*                     live_cls = nullptr;
                const LiveDllDecl*                       live_dll = nullptr;
                const eobjparse::sections::Handler*      handler = nullptr;
                const eobjparse::sections::Assembly*     owner_asm = nullptr;
                const eobjparse::sections::DllCommand*   dll = nullptr;
                const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
                std::string                              mod_display;
                bool                                     is_imported_mod = false;
            };
            std::vector<HoverEntry> entries;

            struct HoverAdapter final : easy_lang::CallLookupAdapter {
                const CompletionRequest&  creq;
                const LiveSymbolIndex&    live;
                bool                      windows_on;
                std::vector<HoverEntry>&  entries;

                HoverAdapter(const CompletionRequest& r,
                             const LiveSymbolIndex& l,
                             bool win_on,
                             std::vector<HoverEntry>& e) noexcept
                    : creq(r), live(l), windows_on(win_on), entries(e) {}

                uint64_t push(HoverEntry e) {
                    entries.push_back(std::move(e));
                    return static_cast<uint64_t>(entries.size() - 1u);
                }

                bool is_cur_live_sub(const LiveSubDecl& s) const noexcept {
                    return s.in_active_assembly ||
                           (!s.owner_assembly.empty() && creq.assembly &&
                            ascii_iequal(s.owner_assembly, creq.assembly->name)) ||
                           (!s.owner_assembly.empty() && !live.active_asm_name.empty() &&
                            ascii_iequal(s.owner_assembly, live.active_asm_name));
                }

                // Tier 1: 当前类及基类方法
                void lookup_current_class_method(const easy_lang::QualifiedCallName& key,
                                                 easy_lang::CallCandidateCollector& out) override {
                    if (live.active_is_class) {
                        for (const auto& cls : live.classes) {
                            if (!ascii_iequal(cls.name, live.active_asm_name)) continue;
                            for (const auto& m : cls.methods) {
                                if (ascii_iequal(m.name, key.name)) {
                                    HoverEntry e;
                                    e.kind = HoverEntry::Kind::LiveClassMethod;
                                    e.live_sub = &m;
                                    e.live_cls = &cls;
                                    out.add_payload(push(std::move(e)));
                                    return;
                                }
                            }
                        }
                    }
                    if (creq.project && creq.assembly && creq.assembly->IsClass() &&
                        declaration_enabled(*creq.project, *creq.assembly)) {
                        uint32_t cur_cls = creq.assembly->id;
                        std::unordered_set<uint32_t> seen_cls;
                        while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
                            const auto* cls_asm = creq.project->program.FindAssembly(cur_cls);
                            for (const auto& h : creq.project->program.handlers) {
                                if (h.assembly != cur_cls || !declaration_enabled(*creq.project, h)) continue;
                                if (ascii_iequal(h.name, key.name)) {
                                    HoverEntry e;
                                    e.kind = HoverEntry::Kind::SavedHandler;
                                    e.handler = &h;
                                    e.owner_asm = cls_asm;
                                    out.add_payload(push(std::move(e)));
                                    return;
                                }
                            }
                            cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
                        }
                    }
                }

                // Tier 2: 当前非类程序集子程序
                void lookup_current_assembly_handler(const easy_lang::QualifiedCallName& key,
                                                     easy_lang::CallCandidateCollector& out) override {
                    for (const auto& s : live.subs) {
                        if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
                        if (s.owner_is_window && !windows_on) continue;
                        if (!is_cur_live_sub(s)) continue;
                        if (key.is_qualified() &&
                            (live.active_is_class || !ascii_iequal(s.owner_assembly, key.qualifier))) {
                            continue;
                        }
                        if (ascii_iequal(s.name, key.name)) {
                            HoverEntry e;
                            e.kind = HoverEntry::Kind::LiveSub;
                            e.live_sub = &s;
                            out.add_payload(push(std::move(e)));
                            return;
                        }
                    }
                    if (creq.project && creq.assembly && !creq.assembly->IsClass() &&
                        declaration_enabled(*creq.project, *creq.assembly) &&
                        !(creq.assembly->IsWindow() && !windows_on) &&
                        (!key.is_qualified() || ascii_iequal(key.qualifier, creq.assembly->name))) {
                        for (const auto& h : creq.project->program.handlers) {
                            if (h.assembly != creq.assembly->id || !declaration_enabled(*creq.project, h)) continue;
                            if (ascii_iequal(h.name, key.name)) {
                                HoverEntry e;
                                e.kind = HoverEntry::Kind::SavedHandler;
                                e.handler = &h;
                                e.owner_asm = creq.assembly;
                                out.add_payload(push(std::move(e)));
                                return;
                            }
                        }
                    }
                }

                // Tier 3: 宿主工程本地 DLL 命令
                void lookup_local_dll_command(const easy_lang::QualifiedCallName& key,
                                              easy_lang::CallCandidateCollector& out) override {
                    for (const auto& d : live.dll_cmds) {
                        if (ascii_iequal(d.name, key.name) || (!d.api.empty() && ascii_iequal(d.api, key.name))) {
                            HoverEntry e;
                            e.kind = HoverEntry::Kind::LiveDll;
                            e.live_dll = &d;
                            out.add_payload(push(std::move(e)));
                            return;
                        }
                    }
                    if (creq.project) {
                        for (const auto& d : creq.project->program.dllCommands) {
                            if (d.IsHidden() || !declaration_enabled(*creq.project, d)) continue;
                            if (ascii_iequal(d.name, key.name)) {
                                HoverEntry e;
                                e.kind = HoverEntry::Kind::SavedDll;
                                e.dll = &d;
                                out.add_payload(push(std::move(e)));
                                return;
                            }
                        }
                    }
                }

                // Tier 4: 导入易模块公开 DLL 命令桩（单模块优先；多模块报歧义）
                void lookup_imported_module_dll_command(const easy_lang::QualifiedCallName& key,
                                                        easy_lang::CallCandidateCollector& out) override {
                    if (!creq.project) return;
                    for (const auto& d : creq.project->program.dllCommands) {
                        if (!d.IsHidden() || !declaration_enabled(*creq.project, d)) continue;
                        if (!ascii_iequal(d.name, key.name)) continue;
                        const eobjparse::sections::ModuleRecord* mod_rec =
                            find_module_record_for_id(*creq.project, d.id);
                        if (key.is_qualified() &&
                            (!mod_rec || !module_record_matches_qualifier(*mod_rec, key.qualifier))) {
                            continue;
                        }
                        HoverEntry e;
                        e.kind = HoverEntry::Kind::SavedDll;
                        e.dll = &d;
                        e.mod_rec = mod_rec;
                        std::string dedup_key;
                        if (mod_rec) {
                            const size_t mod_idx =
                                static_cast<size_t>(mod_rec - creq.project->moduleRecords.modules.data());
                            dedup_key = "#" + std::to_string(mod_idx);
                        }
                        out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
                    }
                }

                // Tier 5: 跨程序集 / 导入模块子程序与待解析模块文本命令
                void lookup_cross_assembly_or_module_handler(const easy_lang::QualifiedCallName& key,
                                                             easy_lang::CallCandidateCollector& out) override {
                    for (const auto& s : live.subs) {
                        if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
                        if (s.owner_is_window && !windows_on) continue;
                        if (is_cur_live_sub(s)) continue;
                        if (!key.is_qualified() && s.owner_is_window && !s.is_public) continue;
                        if (!ascii_iequal(s.name, key.name)) continue;
                        if (key.is_qualified() && !ascii_iequal(s.owner_assembly, key.qualifier)) continue;
                        HoverEntry e;
                        e.kind = HoverEntry::Kind::LiveSub;
                        e.live_sub = &s;
                        std::string dedup_key = !s.owner_assembly.empty()
                            ? ("asm:" + fold_ident_key(s.owner_assembly)) : std::string{};
                        out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
                    }
                    if (creq.project) {
                        for (const auto& h : creq.project->program.handlers) {
                            if (creq.assembly && h.assembly == creq.assembly->id) continue;
                            if (!ascii_iequal(h.name, key.name) || !declaration_enabled(*creq.project, h)) continue;
                            const auto* a = creq.project->program.FindAssembly(h.assembly);
                            if (a && !declaration_enabled(*creq.project, *a)) continue;
                            std::string_view mod_name;
                            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
                            if (is_imported_module_handler(*creq.project, h, a, &mod_name, &mod_rec)) {
                                if (a && a->IsClass()) continue;
                                if (h.assembly != 0u &&
                                    edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class) {
                                    continue;
                                }
                                if (key.is_qualified()) {
                                    const bool matched_mod = mod_rec
                                        ? module_record_matches_qualifier(*mod_rec, key.qualifier)
                                        : (!mod_name.empty() && ascii_iequal(key.qualifier, mod_name));
                                    if (!matched_mod) continue;
                                }
                                const std::string cur_mod_key = mod_rec
                                    ? ("mod:#" + std::to_string(
                                          static_cast<size_t>(mod_rec - creq.project->moduleRecords.modules.data())))
                                    : (!mod_name.empty() ? ("mod:" + fold_ident_key(mod_name)) : std::string{});
                                HoverEntry e;
                                e.kind = HoverEntry::Kind::SavedHandler;
                                e.handler = &h;
                                e.owner_asm = a;
                                e.is_imported_mod = true;
                                e.mod_display = !mod_name.empty()
                                    ? std::string(mod_name)
                                    : (mod_rec ? std::string(module_path_stem(mod_rec->path)) : std::string{});
                                out.add_payload(push(std::move(e)), 0u, cur_mod_key);
                                continue;
                            }
                            const bool is_class = (a && a->IsClass()) ||
                                (h.assembly != 0u &&
                                 edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
                            if (is_class) continue;
                            if (a && a->IsWindow() && !windows_on) continue;
                            if (key.is_qualified()) {
                                if (!a || !ascii_iequal(key.qualifier, a->name)) continue;
                            } else if (a && a->IsWindow() && !h.IsPublic()) {
                                continue;
                            }
                            HoverEntry e;
                            e.kind = HoverEntry::Kind::SavedHandler;
                            e.handler = &h;
                            e.owner_asm = a;
                            std::string dedup_key = a ? ("asm:" + fold_ident_key(a->name)) : std::string{};
                            out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
                        }
                    }
                    if (creq.sdk) {
                        for (const auto& entry : creq.sdk->module_commands()) {
                            if (!ascii_iequal(entry.name, key.name)) continue;
                            std::string canonical_mod_key;
                            bool matched_qual = !key.is_qualified() || ascii_iequal(entry.source, key.qualifier);
                            if (creq.project) {
                                for (size_t mi = 0; mi < creq.project->moduleRecords.modules.size(); ++mi) {
                                    const auto& mod = creq.project->moduleRecords.modules[mi];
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
                            HoverEntry e;
                            e.kind = HoverEntry::Kind::SdkModuleCmd;
                            out.add_payload(push(std::move(e)), 0u, std::move(canonical_mod_key));
                        }
                    }
                }

                // Tier 8: 跨窗口非公开子程序回退查找
                void lookup_cross_window_private_handler(const easy_lang::QualifiedCallName& key,
                                                         easy_lang::CallCandidateCollector& out) override {
                    if (!windows_on) return;
                    for (const auto& s : live.subs) {
                        if (!s.owner_class.empty() || !s.owner_is_window || s.is_public) continue;
                        if (is_cur_live_sub(s) || !ascii_iequal(s.name, key.name)) continue;
                        HoverEntry e;
                        e.kind = HoverEntry::Kind::LiveSub;
                        e.live_sub = &s;
                        std::string dedup_key = !s.owner_assembly.empty()
                            ? ("asm:" + fold_ident_key(s.owner_assembly)) : std::string{};
                        out.add_payload(push(std::move(e)), 0u, std::move(dedup_key));
                    }
                    if (!creq.project) return;
                    for (const auto& h : creq.project->program.handlers) {
                        if (!ascii_iequal(h.name, key.name) || h.IsPublic() ||
                            !declaration_enabled(*creq.project, h)) {
                            continue;
                        }
                        if (creq.assembly && h.assembly == creq.assembly->id) continue;
                        const auto* a = creq.project->program.FindAssembly(h.assembly);
                        if (!a || !a->IsWindow() || !declaration_enabled(*creq.project, *a)) continue;
                        if (is_imported_module_handler(*creq.project, h, a)) continue;
                        HoverEntry e;
                        e.kind = HoverEntry::Kind::SavedHandler;
                        e.handler = &h;
                        e.owner_asm = a;
                        out.add_payload(push(std::move(e)), 0u, "asm:" + fold_ident_key(a->name));
                    }
                }
            };

            HoverAdapter hover_adapter(creq, live, windows_on, entries);
            easy_lang::CallResolveOptions opts;
            opts.unavailable_sdk_policy = easy_lang::UnavailableSdkPolicy::ReportDiagnostic;
            opts.emit_implicit_window_warning = false;

            const easy_lang::CallResolveResult res = easy_lang::resolve_call(norm_expr, hover_adapter, opts);
            if (res.resolved()) {
                const HoverEntry& chosen = entries[static_cast<size_t>(res.selected->payload)];
                switch (chosen.kind) {
                    case HoverEntry::Kind::LiveSub: {
                        const auto& s = *chosen.live_sub;
                        matched_user = true;
                        if (s.is_public) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                        const std::string asm_lbl = !s.owner_assembly.empty()
                            ? s.owner_assembly : live.active_asm_name;
                        if (!asm_lbl.empty()) meta_b = "程序集: " + asm_lbl;
                        desc = s.remark;
                        break;
                    }
                    case HoverEntry::Kind::LiveClassMethod: {
                        const auto& m = *chosen.live_sub;
                        matched_user = true;
                        if (m.is_public) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                        meta_b = "所属类: " + chosen.live_cls->name;
                        desc = m.remark;
                        break;
                    }
                    case HoverEntry::Kind::LiveDll: {
                        const auto& d = *chosen.live_dll;
                        matched_user = true;
                        out.kind_tag = "动态库命令";
                        if (!d.library.empty()) meta_a = "库文件: " + d.library;
                        if (!d.api.empty()) meta_b = "导出函数: " + d.api;
                        desc = d.remark;
                        break;
                    }
                    case HoverEntry::Kind::SavedDll: {
                        const auto& d = *chosen.dll;
                        const std::string mod_disp = chosen.mod_rec
                            ? (!chosen.mod_rec->name.empty()
                                   ? chosen.mod_rec->name
                                   : std::string(module_path_stem(chosen.mod_rec->path)))
                            : std::string{};
                        matched_user = true;
                        out.kind_tag = !mod_disp.empty() ? "模块动态库命令" : "动态库命令";
                        if (!d.library.empty()) meta_a = "库文件: " + d.library;
                        std::string api_str = !d.api.empty() ? ("导出函数: " + d.api) : std::string{};
                        meta_b = join_meta(api_str, !mod_disp.empty() ? ("所属易模块: " + mod_disp) : std::string{});
                        desc = d.remark;
                        break;
                    }
                    case HoverEntry::Kind::SavedHandler: {
                        const auto& h = *chosen.handler;
                        matched_user = true;
                        if (h.IsPublic()) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                        if (chosen.is_imported_mod) {
                            if (chosen.owner_asm && chosen.owner_asm->IsClass()) {
                                meta_b = join_meta("所属类: " + chosen.owner_asm->name,
                                    !chosen.mod_display.empty()
                                        ? ("所属易模块: " + chosen.mod_display) : std::string{});
                            } else if (!chosen.mod_display.empty()) {
                                meta_b = "所属易模块: " + chosen.mod_display;
                            }
                        } else if (chosen.owner_asm) {
                            meta_b = std::string(chosen.owner_asm->IsClass() ? "所属类: " : "所属程序集: ") +
                                     chosen.owner_asm->name;
                        }
                        desc = h.remark;
                        break;
                    }
                    case HoverEntry::Kind::SdkModuleCmd:
                        // 待解析模块命令继续交由下方通用分支使用 sig.library_name / sig.explain 渲染。
                        break;
                }
            }
        }
    }
    // 4) 查核心命令 / 支持库命令分类与 LIB_INFO 中文说明
    if (!matched_user) {
        if (!sig.english.empty()) meta_a = "英文名: " + sig.english;
        // 剥离对象前缀 `按钮.移动` -> `移动`
        std::string_view bare = sig.callee_name;
        const size_t dot = bare.rfind('.');
        if (dot != std::string_view::npos) bare.remove_prefix(dot + 1);

        if (!sig.library_name.empty()) {
            meta_b = sig.category_name.empty()
                ? sig.library_name
                : (sig.library_name + " -> " + sig.category_name);
        } else if (sig.kind_tag == "核心命令") {
            meta_b = "系统核心支持库";
        } else if (sig.kind_tag == "支持库命令") {
            meta_b = "扩展支持库";
        }
        if (!sig.explain.empty()) {
            desc = sig.explain;
        } else if (const auto* kw = find_flow_keyword_doc(bare)) {
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            desc = kw->desc;
        }
    }

    const std::string base_desc = desc; // 参数说明单独成表，不混进备注
    const std::string pdocs = format_param_docs_summary(sig.params);
    if (!pdocs.empty()) {
        if (!desc.empty()) desc.push_back('\n');
        desc += pdocs;
    }

    out.meta_line = join_meta(meta_a, meta_b);
    out.description = std::move(desc);

    // 声明表「属性名/属性值」列（来自声明行，非空才在表格里出现）
    if (!decl_attr_name.empty() || !decl_attr_value.empty()) {
        sig.attr_name = decl_attr_name;
        sig.attr_value = decl_attr_value;
    }
    // 多条子程序属性（声明行首条 + 紧随的 .属性 续行）
    if (!sub_attrs.empty()) {
        for (const auto& pr : sub_attrs) {
            if (!pr.first.empty() || !pr.second.empty()) sig.attrs.push_back(pr);
        }
        if (!sig.attrs.empty()) {
            sig.attr_name = sig.attrs[0].first;
            sig.attr_value = sig.attrs[0].second;
        }
    } else if (!sig.attr_name.empty() || !sig.attr_value.empty()) {
        sig.attrs.push_back({sig.attr_name, sig.attr_value});
    }
    // 声明表参数行的「属性名/属性值」列（按参数顺序从单元格采集）
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i < param_attr_names.size() && sig.params[i].attr_name.empty()) sig.params[i].attr_name = param_attr_names[i];
        if (i < param_attr_values.size() && sig.params[i].attr_value.empty()) sig.params[i].attr_value = param_attr_values[i];
        if (i < param_attrs.size()) {
            std::vector<std::pair<std::string, std::string>> keep;
            for (const auto& pr : param_attrs[i]) {
                if (!pr.first.empty() || !pr.second.empty()) keep.push_back(pr);
            }
            if (!keep.empty()) {
                sig.params[i].attrs = keep;
                sig.params[i].attr_name = keep[0].first;
                sig.params[i].attr_value = keep[0].second;
            }
        }
        if (sig.params[i].attrs.empty() &&
            (!sig.params[i].attr_name.empty() || !sig.params[i].attr_value.empty())) {
            sig.params[i].attrs.push_back({sig.params[i].attr_name, sig.params[i].attr_value});
        }
    }
    // 真实结构表格文档：列按真实数据动态出现（公开/参考/可空/数组/属性名/属性值），参数取自 SignatureHelpResult，不靠解析文本
    {
        std::string owner = meta_b;
        if (owner.empty() && !sig.library_name.empty()) {
            owner = sig.category_name.empty() ? sig.library_name
                                              : (sig.library_name + "->" + sig.category_name);
        }
        if (!meta_a.empty() && meta_a != "公开") owner += owner.empty() ? meta_a : ("（" + meta_a + "）");
        out.table_doc = build_sig_hint_table(sig, owner, base_desc, table_public, creq.compact_table);
    }
    return true;
}

} // namespace easycore_ide::core::hover_tip_detail
