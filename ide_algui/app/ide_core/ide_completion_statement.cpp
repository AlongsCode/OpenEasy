#include "ide_completion_collect_internal.hpp"
#include "ide_universal_symbols.hpp"
#include "ide_window_types.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <iterator>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace easycore_ide::core::completion_collect {

using namespace completion_detail;

void StatementCompletionContext::try_add(std::string name, std::string eng, std::string detail, std::string ret_type,
                                         std::string kind_tag, CompletionKind kind, bool callable, int32_t bonus,
                                         std::string insert_override, std::string label_override) {
    SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
    if (!raw_q.empty()) {
        m = match_symbol_utf8(name, eng, raw_q, explicit_py, false);
        if (!m) return;
    }
    CompletionCandidate c;
    c.label = label_override.empty() ? name : std::move(label_override);
    c.insert_text = insert_override.empty() ? std::move(name) : std::move(insert_override);
    c.detail = std::move(detail);
    c.return_type = std::move(ret_type);
    c.kind_tag = std::move(kind_tag);
    c.kind = kind;
    c.score = m.score + bonus;
    c.is_callable = callable;
    c.match_kind = m.kind;
    push_unique_candidate(res.items, seen, std::move(c));
}

bool StatementCompletionContext::is_current_assembly_name(std::string_view asm_name) const {
    if (asm_name.empty()) return false;
    if (live.has_active_asm && !live.active_asm_name.empty())
        return ascii_iequal(asm_name, live.active_asm_name);
    if (req.assembly && !req.assembly->name.empty())
        return ascii_iequal(asm_name, req.assembly->name);
    return false;
}

bool StatementCompletionContext::is_algui_internal_cmd(const SdkCommandMeta& cmd) const {
    return req.project && (cmd.english == "SetText" || cmd.english == "GetText" ||
           cmd.english == "RegisterDesign" || cmd.english == "DestroyDesign") &&
           is_algui_slot(*req.project, cmd.library_slot);
}

bool StatementCompletionContext::is_global_sdk_cmd_eligible(const SdkCommandMeta& cmd) const {
    if (cmd.hidden || cmd.category == -1) return false;
    if (is_algui_internal_cmd(cmd)) return false;
    if (!sdk_cmd_allowed(req, cmd)) return false;
    if (cmd.library_slot == 0u &&
        (cmd.command_id == 746u || cmd.command_id == 748u ||
         cmd.name == "等待" || cmd.name == "等待全部")) {
        return false;
    }
    return true;
}

void StatementCompletionContext::record_callable_source(std::string_view bare_name, std::string_view source_id) {
    if (bare_name.empty()) return;
    auto& bucket = callable_sources[fold_ident_key(bare_name)];
    if (bucket.ambiguous) return;
    if (bucket.first_source.empty()) {
        bucket.first_source = std::string(source_id);
    } else if (bucket.first_source != source_id) {
        bucket.ambiguous = true;
    }
}

bool StatementCompletionContext::is_callable_ambiguous(std::string_view bare_name) const {
    if (bare_name.empty()) return false;
    const auto it = callable_sources.find(fold_ident_key(bare_name));
    return it != callable_sources.end() && it->second.ambiguous;
}

bool StatementCompletionContext::live_sub_visible(const LiveSubDecl& s) const {
    if (s.owner_is_window && !windows_on) return false;
    const bool is_cur = s.in_active_assembly || is_current_assembly_name(s.owner_assembly);
    if (s.owner_is_window && !s.is_public && !is_cur) return false;
    return true;
}

std::string_view StatementCompletionContext::live_sub_owner_name(const LiveSubDecl& s) const {
    if (s.in_active_assembly && live.has_active_asm && !live.active_asm_name.empty())
        return live.active_asm_name;
    return s.owner_assembly;
}

std::string StatementCompletionContext::saved_handler_owner_name(const eobjparse::sections::Handler& h,
                                                                 const eobjparse::sections::Assembly* owner) const {
    if (live.has_active_asm && req.assembly && h.assembly == req.assembly->id && !live.active_asm_name.empty())
        return live.active_asm_name;
    if (owner && !owner->name.empty()) return owner->name;
    return {};
}

std::string_view StatementCompletionContext::mod_display_name(const eobjparse::sections::ModuleRecord& mod) {
    return !mod.name.empty() ? std::string_view(mod.name) : module_path_stem(mod.path);
}

std::string StatementCompletionContext::canonical_mod_source(const eobjparse::sections::ModuleRecord* mod,
                                                             std::string_view fallback_name) const {
    if (mod && req.project) {
        const size_t idx = static_cast<size_t>(mod - req.project->moduleRecords.modules.data());
        return "mod:#" + std::to_string(idx);
    }
    if (req.project && !fallback_name.empty()) {
        for (size_t i = 0; i < req.project->moduleRecords.modules.size(); ++i) {
            if (module_record_matches_qualifier(req.project->moduleRecords.modules[i], fallback_name)) {
                return "mod:#" + std::to_string(i);
            }
        }
    }
    return "mod:" + fold_ident_key(fallback_name);
}

void collect_qualified_call_completions(StatementCompletionContext& ctx, std::string_view qualifier) {
    const auto& req = ctx.req;
    const auto& live = ctx.live;
    ctx.res.context_label = std::string(qualifier) + "::";
    const bool windows_on_qual = ctx.windows_on;

    for (const auto& sub : live.subs) {
        if (!sub.owner_class.empty() || sub.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
        if (sub.owner_is_window && !windows_on_qual) continue;
        if (ascii_iequal(sub.owner_assembly, qualifier)) {
            ctx.try_add(sub.name, {}, format_live_sub_sig(sub), sub.return_type, "子程序",
                        CompletionKind::Command, true, 40);
        }
    }
    if (req.project) {
        for (const auto& a : req.project->program.assemblies) {
            if (is_imported_module_assembly(*req.project, a)) continue;
            if (a.IsClass() || (a.IsWindow() && !windows_on_qual) || !ascii_iequal(a.name, qualifier) ||
                !declaration_enabled(*req.project, a)) continue;
            for (const auto& h : req.project->program.handlers) {
                if (h.assembly != a.id || !declaration_enabled(*req.project, h)) continue;
                ctx.try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                            describe_type(req.project, req.sdk, h.resultType), "子程序", CompletionKind::Command, true, 40);
            }
        }
    }

    std::unordered_set<std::string> seen_prefix_mod_cmds;
    if (req.project) {
        for (const auto& h : req.project->program.handlers) {
            const auto* owner = req.project->program.FindAssembly(h.assembly);
            if (owner && owner->IsClass()) continue;
            if (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class) continue;
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            if (!is_imported_module_handler(*req.project, h, owner, &mod_name, &mod_rec)) continue;
            const bool matched_mod = mod_rec
                ? module_record_matches_qualifier(*mod_rec, qualifier)
                : (!mod_name.empty() && ascii_iequal(mod_name, qualifier));
            if (!matched_mod) continue;
            if (owner && !declaration_enabled(*req.project, *owner)) continue;
            if (!declaration_enabled(*req.project, h)) continue;
            if (!seen_prefix_mod_cmds.insert(fold_ident_key(h.name)).second) continue;
            ctx.try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType), "易模块", CompletionKind::Command, true, 32);
        }
        for (const auto& d : req.project->program.dllCommands) {
            if (!d.IsHidden() || d.name.empty() || !declaration_enabled(*req.project, d)) continue;
            const auto* mod_rec = find_module_record_for_id(*req.project, d.id);
            if (!mod_rec || !module_record_matches_qualifier(*mod_rec, qualifier)) continue;
            if (!seen_prefix_mod_cmds.insert(fold_ident_key(d.name)).second) continue;
            std::string det = d.library.empty() ? d.api : (d.library + "!" + d.api);
            ctx.try_add(d.name, d.api, std::move(det),
                        describe_type(req.project, req.sdk, d.returnType), "易模块", CompletionKind::Command, true, 32);
        }
    }
    if (req.sdk) {
        auto mod_source_matches = [&](std::string_view src) -> bool {
            if (ascii_iequal(src, qualifier)) return true;
            if (req.project) {
                for (const auto& mod : req.project->moduleRecords.modules) {
                    if (module_record_matches_qualifier(mod, src) &&
                        module_record_matches_qualifier(mod, qualifier)) {
                        return true;
                    }
                }
            }
            return false;
        };
        for (const auto& sub : req.sdk->module_commands()) {
            if (mod_source_matches(sub.source)) {
                if (!seen_prefix_mod_cmds.insert(fold_ident_key(sub.name)).second) continue;
                ctx.try_add(sub.name, {}, sub.signature, {}, "易模块", CompletionKind::Command, true, 32);
            }
        }
        auto lib_slot_matches = [&](uint16_t slot) -> bool {
            if (req.sdk->matches_library(slot, qualifier)) return true;
            if (req.project && slot < req.project->program.libraries.size()) {
                return matches_library_descriptor_qualifier(slot, req.project->program.libraries[slot], qualifier);
            }
            return false;
        };
        for (const auto& cmd : req.sdk->commands()) {
            if (cmd.hidden || cmd.category == -1 || ctx.is_algui_internal_cmd(cmd) ||
                !lib_slot_matches(cmd.library_slot) ||
                !sdk_cmd_allowed(req, cmd)) continue;
            ctx.try_add(cmd.name, cmd.english, format_sdk_cmd_detail(cmd),
                        describe_type(req.project, req.sdk, cmd.return_type), "支持库命令", CompletionKind::Command, true, 30);
        }
    }
    finalize_candidates(ctx.res.items, req.max_items, ctx.raw_q.empty());
    suppress_noop_exact_match(ctx.res.items, ctx.raw_q, {}, req.manual_trigger);
}

void index_callable_ambiguity_sources(StatementCompletionContext& ctx) {
    const auto& req = ctx.req;
    const auto& live = ctx.live;

    for (const auto& s : live.subs) {
        if (!ctx.live_sub_visible(s)) continue;
        ctx.record_callable_source(s.name, "sub:" + fold_ident_key(ctx.live_sub_owner_name(s)));
    }
    if (live.active_is_class) {
        const std::string cls_src = "sub:" + fold_ident_key(live.active_asm_name);
        for (const auto& cls : live.classes) {
            if (!ascii_iequal(cls.name, live.active_asm_name)) continue;
            for (const auto& m : cls.methods) {
                if (m.name == "_初始化" || m.name == "_销毁") continue;
                ctx.record_callable_source(m.name, cls_src);
            }
        }
    }
    for (const auto& d : live.dll_cmds) {
        ctx.record_callable_source(d.name, "dll");
    }
    if (req.project) {
        for (const auto& h : req.project->program.handlers) {
            const auto* owner = req.project->program.FindAssembly(h.assembly);
            const bool is_class = (owner && owner->IsClass()) ||
                (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
            if (is_class) {
                if (!req.assembly || h.assembly != req.assembly->id) continue;
                if (h.name == "_初始化" || h.name == "_销毁") continue;
            }
            const bool is_window = (owner && owner->IsWindow()) ||
                (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Window);
            if (is_window && !h.IsPublic() && (!req.assembly || h.assembly != req.assembly->id)) continue;
            if (owner && !declaration_enabled(*req.project, *owner)) continue;
            if (!declaration_enabled(*req.project, h)) continue;
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            if (is_imported_module_handler(*req.project, h, owner, &mod_name, &mod_rec)) {
                if (mod_rec || !mod_name.empty()) {
                    ctx.record_callable_source(h.name, ctx.canonical_mod_source(mod_rec, mod_name));
                }
                continue;
            }
            const std::string owner_nm = ctx.saved_handler_owner_name(h, owner);
            const std::string src_id = !owner_nm.empty()
                ? ("sub:" + fold_ident_key(owner_nm))
                : ("sub:#" + std::to_string(h.assembly));
            ctx.record_callable_source(h.name, src_id);
        }
        for (const auto& d : req.project->program.dllCommands) {
            if (!declaration_enabled(*req.project, d)) continue;
            if (d.IsHidden()) {
                if (const auto* mod_rec = find_module_record_for_id(*req.project, d.id)) {
                    ctx.record_callable_source(d.name, ctx.canonical_mod_source(mod_rec, StatementCompletionContext::mod_display_name(*mod_rec)));
                }
                continue;
            }
            ctx.record_callable_source(d.name, "dll");
        }
    }
    if (req.sdk) {
        for (const auto& sub : req.sdk->module_commands()) {
            ctx.record_callable_source(sub.name, ctx.canonical_mod_source(nullptr, sub.source));
        }
        for (const auto& cmd : req.sdk->commands()) {
            if (!ctx.is_global_sdk_cmd_eligible(cmd)) continue;
            if (cmd.library_slot == 0u && (cmd.command_id == 745u || cmd.name == "异步")) continue;
            if (lookup_krnln_operator_symbol(cmd.library_slot, cmd.command_id, cmd.name)) continue;
            ctx.record_callable_source(cmd.name, "sdk:" + std::to_string(cmd.library_slot));
        }
    }
}

void collect_local_and_scope_vars(StatementCompletionContext& ctx) {
    const auto& req = ctx.req;
    const auto& live = ctx.live;

    if (live.has_active_sub) {
        for (const auto& v : live.active_locals) {
            ctx.try_add(v.name, {}, format_var_detail(v.type_name, v.array_spec, v.remark), {},
                        "局部变量", CompletionKind::LocalVar, false, 68);
        }
        for (const auto& v : live.active_params) {
            ctx.try_add(v.name, {}, format_var_detail(v.type_name, v.flags, v.remark), {},
                        "参数", CompletionKind::Param, false, 65);
        }
    } else if (req.handler) {
        for (const auto& v : req.handler->localVariables) {
            ctx.try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                        "局部变量", CompletionKind::LocalVar, false, 64);
        }
        for (const auto& v : req.handler->argumentVariables) {
            ctx.try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                        "参数", CompletionKind::Param, false, 62);
        }
    }

    if (live.has_active_asm) {
        for (const auto& v : live.active_asm_vars) {
            ctx.try_add(v.name, {}, format_var_detail(v.type_name, v.array_spec, v.remark), {},
                        "程序集变量", CompletionKind::AssemblyVar, false, 56);
        }
    } else if (req.assembly) {
        for (const auto& v : req.assembly->variableList) {
            ctx.try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                        "程序集变量", CompletionKind::AssemblyVar, false, 52);
        }
    }
    if (req.assembly && req.project && req.assembly->owner != 0u) {
        for (const auto& f : visible_forms(*req.project)) {
            if (f.id == req.assembly->owner) {
                for (const auto& u : f.units) {
                    ctx.try_add(u.name, {}, describe_type(req.project, req.sdk, u.dataType), {},
                                "窗口组件", CompletionKind::Member, false, 50);
                }
            }
        }
    }
}

void collect_live_project_symbols(StatementCompletionContext& ctx) {
    const auto& live = ctx.live;

    for (const auto& g : live.globals) {
        ctx.try_add(g.name, {}, format_var_detail(g.type_name, g.array_spec, g.remark), {},
                    "全局变量", CompletionKind::GlobalVar, false, 48);
    }
    for (const auto& s : live.subs) {
        if (!ctx.live_sub_visible(s)) continue;
        const std::string owner_nm(ctx.live_sub_owner_name(s));
        const bool is_cur = s.in_active_assembly || ctx.is_current_assembly_name(owner_nm);
        std::string det = format_live_sub_sig(s);
        std::string kind_tag = "子程序";
        std::string qualified;
        if (ctx.is_callable_ambiguous(s.name)) {
            if (!owner_nm.empty()) kind_tag = "子程序 · " + owner_nm;
            if (s.owner_class.empty() && !owner_nm.empty()) {
                qualified = owner_nm + "::" + s.name;
            }
        }
        ctx.try_add(s.name, {}, std::move(det), s.return_type,
                    std::move(kind_tag), CompletionKind::Command, true, is_cur ? 42 : 36,
                    qualified, qualified);
    }
    if (live.active_is_class) {
        for (const auto& cls : live.classes) {
            if (ascii_iequal(cls.name, live.active_asm_name)) {
                for (const auto& m : cls.methods) {
                    if (m.name == "_初始化" || m.name == "_销毁") continue;
                    ctx.try_add(m.name, {}, format_live_sub_sig(m), m.return_type,
                                "类方法", CompletionKind::Command, true, 42);
                }
            }
        }
    }
    for (const auto& d : live.dll_cmds) {
        std::string det = d.library.empty() ? d.api : (d.library + "!" + d.api);
        if (!d.params.empty()) {
            det += " (";
            for (size_t i = 0; i < d.params.size(); ++i) {
                if (i > 0) det += ", ";
                det += d.params[i].name;
            }
            det += ")";
        }
        ctx.try_add(d.name, d.api, std::move(det), d.return_type,
                    "动态库", CompletionKind::Command, true, 34);
    }
}

void collect_saved_project_symbols(StatementCompletionContext& ctx) {
    const auto& req = ctx.req;
    if (!req.project) return;

    for (const auto& g : req.project->program.globals) {
        if (g.name.empty()) continue;
        if (g.flags & 0x0200u) {
            const std::string_view mod_name = find_module_name_for_id(*req.project, g.id);
            if (mod_name.empty()) continue;
            ctx.try_add(g.name, {}, describe_type(req.project, req.sdk, g.type), {},
                        "模块全局变量 · " + std::string(mod_name), CompletionKind::GlobalVar, false, 36);
            continue;
        }
        ctx.try_add(g.name, {}, describe_type(req.project, req.sdk, g.type), {},
                    "全局变量", CompletionKind::GlobalVar, false, 44);
    }
    for (const auto& f : visible_forms(*req.project)) {
        const bool page = eobjparse::universal::is_page(f);
        ctx.try_add(f.name, {}, page ? "页面对象" : "窗口对象", {}, page ? "页面" : "窗口", CompletionKind::Member, false, 42);
    }
    for (const auto& h : req.project->program.handlers) {
        const auto* owner = req.project->program.FindAssembly(h.assembly);
        const bool is_class = (owner && owner->IsClass()) ||
            (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
        if (is_class) {
            if (!req.assembly || h.assembly != req.assembly->id) continue;
            if (h.name == "_初始化" || h.name == "_销毁") continue;
        }
        const bool is_window = (owner && owner->IsWindow()) ||
            (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Window);
        if (is_window && !h.IsPublic() && (!req.assembly || h.assembly != req.assembly->id)) continue;
        if (owner && !declaration_enabled(*req.project, *owner)) continue;
        if (!declaration_enabled(*req.project, h)) continue;
        if (is_imported_module_handler(*req.project, h, owner)) continue;

        const std::string owner_nm = ctx.saved_handler_owner_name(h, owner);
        const bool is_cur = (req.assembly && h.assembly == req.assembly->id) || ctx.is_current_assembly_name(owner_nm);
        const int32_t bonus = is_cur ? 40 : 32;
        if (is_class) {
            ctx.try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType),
                        "类方法", CompletionKind::Command, true, bonus);
            continue;
        }
        std::string det = format_handler_sig(h, req.project, req.sdk);
        std::string kind_tag = "子程序";
        std::string qualified;
        if (ctx.is_callable_ambiguous(h.name)) {
            if (!owner_nm.empty()) kind_tag = "子程序 · " + owner_nm;
            if (!owner_nm.empty()) {
                qualified = owner_nm + "::" + h.name;
            }
        }
        ctx.try_add(h.name, {}, std::move(det),
                    describe_type(req.project, req.sdk, h.resultType),
                    std::move(kind_tag), CompletionKind::Command, true, bonus,
                    qualified, qualified);
    }
    for (const auto& d : req.project->program.dllCommands) {
        if ((d.flags & 0x04u) || !declaration_enabled(*req.project, d)) continue;
        ctx.try_add(d.name, d.api, d.library + "!" + d.api,
                    describe_type(req.project, req.sdk, d.returnType),
                    "动态库", CompletionKind::Command, true, 28);
    }
}

void collect_keyword_completions(StatementCompletionContext& ctx) {
    static constexpr struct { const char* name; const char* eng; const char* desc; bool call; } kKeywords[] = {
        {"如果",       "ife",        "(条件)  双分支条件块",         true},
        {"如果真",     "if",         "(条件)  单分支条件块",         true},
        {"判断",       "switch",     "(条件)  多路条件分支（首条开启判断块，块内追加分支）", true},
        {"条件判断",   "condswitch", "(启用条件)  编译首个满足条件的分支", true},
        {"计次循环首", "counter",    "(循环次数, 已循环次数变量)",   true},
        {"判断循环首", "while",      "(条件)  前测条件循环",         true},
        {"循环判断首", "dowhile",    "()  后测条件循环",             true},
        {"变量循环首", "for",        "(起始, 目标, 步长, 变量)",     true},
        {"尝试",       "try",        "错误边界块（.尝试 ... .出错 ([错误]) ... .尝试结束）", false},
        {"出错",       "catch",      "([错误])  捕获 .尝试 块内的错误", false},
        {"并发",       "concurrent", "([超时毫秒])  结构化并发域（.并发 ... .并发结束）", false},
        {"返回",       "return",     "(返回值)",                     true},
        {"返回错误",   "err",        "(错误信息, [错误代码])  在 @可错误 或 .尝试 内返回错误", true},
        {"跳出循环",   "break",      "()  退出当前循环",             true},
        {"到循环尾",   "continue",   "()  进入下一轮循环",           true},
        {"真",         "true",       "逻辑真值",                     false},
        {"假",         "false",      "逻辑假值",                     false},
        {"且",         "and",        "逻辑与运算符",                 false},
        {"或",         "or",         "逻辑或运算符",                 false},
        {"非",         "not",        "逻辑取反运算符",               false},
    };
    ctx.emitted_keywords.reserve(std::size(kKeywords));
    for (const auto& kw : kKeywords) {
        const size_t before_n = ctx.res.items.size();
        ctx.try_add(kw.name, kw.eng, kw.desc, {}, "流程/关键字", CompletionKind::Keyword, kw.call, 24);
        if (ctx.res.items.size() > before_n) {
            ctx.emitted_keywords.insert(kw.name);
        }
    }
}

void collect_module_callable_completions(StatementCompletionContext& ctx) {
    const auto& req = ctx.req;
    std::unordered_set<std::string> seen_mod_cmds;
    if (req.project) {
        for (const auto& h : req.project->program.handlers) {
            const auto* owner = req.project->program.FindAssembly(h.assembly);
            const bool is_class = (owner && owner->IsClass()) ||
                (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
            if (is_class) continue;
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            if (!is_imported_module_handler(*req.project, h, owner, &mod_name, &mod_rec)) continue;
            const std::string_view disp = !mod_name.empty()
                ? mod_name
                : (mod_rec ? StatementCompletionContext::mod_display_name(*mod_rec) : std::string_view{});
            if (disp.empty()) continue;
            if (owner && !declaration_enabled(*req.project, *owner)) continue;
            if (!declaration_enabled(*req.project, h)) continue;
            const std::string mod_key = ctx.canonical_mod_source(mod_rec, disp) + '\x1F' + fold_ident_key(h.name);
            if (!seen_mod_cmds.insert(mod_key).second) continue;
            const bool qualify = ctx.is_callable_ambiguous(h.name);
            const std::string qualified = qualify ? (std::string(disp) + "::" + h.name) : std::string{};
            ctx.try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType),
                        "易模块 · " + std::string(disp),
                        CompletionKind::Command, true, 28, qualified, qualified);
        }
        for (const auto& d : req.project->program.dllCommands) {
            if (!d.IsHidden() || d.name.empty() || !declaration_enabled(*req.project, d)) continue;
            const auto* mod_rec = find_module_record_for_id(*req.project, d.id);
            if (!mod_rec) continue;
            const std::string_view disp = StatementCompletionContext::mod_display_name(*mod_rec);
            if (disp.empty()) continue;
            const std::string mod_key = ctx.canonical_mod_source(mod_rec, disp) + '\x1F' + fold_ident_key(d.name);
            if (!seen_mod_cmds.insert(mod_key).second) continue;
            const bool qualify = ctx.is_callable_ambiguous(d.name);
            const std::string qualified = qualify ? (std::string(disp) + "::" + d.name) : std::string{};
            std::string det = d.library.empty() ? d.api : (d.library + "!" + d.api);
            ctx.try_add(d.name, d.api, std::move(det),
                        describe_type(req.project, req.sdk, d.returnType),
                        "易模块 · " + std::string(disp),
                        CompletionKind::Command, true, 28, qualified, qualified);
        }
    }
    if (req.sdk) {
        for (const auto& sub : req.sdk->module_commands()) {
            if (!sub.source.empty()) {
                const std::string mod_key = ctx.canonical_mod_source(nullptr, sub.source) + '\x1F' + fold_ident_key(sub.name);
                if (!seen_mod_cmds.insert(mod_key).second) continue;
            }
            const bool qualify = ctx.is_callable_ambiguous(sub.name) && !sub.source.empty();
            const std::string qualified = qualify ? (sub.source + "::" + sub.name) : std::string{};
            ctx.try_add(sub.name, {}, sub.signature, {}, "易模块 · " + sub.source,
                        CompletionKind::Command, true, 28, qualified, qualified);
        }
    }
}

void collect_sdk_and_window_method_completions(StatementCompletionContext& ctx) {
    const auto& req = ctx.req;
    if (!req.sdk) return;

    const auto target_os = request_target_os(req);
    for (const auto& cmd : req.sdk->commands()) {
        if (!ctx.is_global_sdk_cmd_eligible(cmd)) continue;
        if (cmd.library_slot == 0u && ctx.emitted_keywords.contains(cmd.name)) {
            continue;
        }
        SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
        if (!ctx.raw_q.empty()) {
            m = match_symbol_utf8(cmd.name, cmd.english, ctx.raw_q, ctx.explicit_py, false);
            if (!m) continue;
        }
        if (cmd.library_slot == 0u &&
            (cmd.command_id == 745u || cmd.name == "异步")) {
            CompletionCandidate c;
            c.label = cmd.name;
            c.insert_text = cmd.name + " ";
            c.detail = format_sdk_cmd_detail(cmd);
            c.return_type = describe_type(req.project, req.sdk, cmd.return_type);
            c.kind_tag = "流程控制";
            c.kind = CompletionKind::Keyword;
            c.score = m.score + 22;
            c.is_callable = false;
            c.match_kind = m.kind;
            push_unique_candidate(ctx.res.items, ctx.seen, std::move(c));
            continue;
        }
        if (const char* op_sym = lookup_krnln_operator_symbol(cmd.library_slot, cmd.command_id, cmd.name)) {
            std::string op_detail = std::string("运算符 ") + op_sym;
            if (!cmd.english.empty()) {
                op_detail += "  [";
                op_detail += cmd.english;
                op_detail += "]";
            }
            CompletionCandidate c;
            c.label = cmd.name;
            c.insert_text = op_sym;
            c.detail = std::move(op_detail);
            c.kind_tag = "运算符";
            c.kind = CompletionKind::Keyword;
            c.score = m.score + 18;
            c.is_callable = false;
            c.match_kind = m.kind;
            push_unique_candidate(ctx.res.items, ctx.seen, std::move(c));
            continue;
        }
        CompletionCandidate c;
        c.label = cmd.name;
        c.insert_text = cmd.name;
        c.detail = format_sdk_cmd_detail(cmd);
        c.return_type = describe_type(req.project, req.sdk, cmd.return_type);
        c.kind_tag = cmd.library_slot == 0u ? "核心命令" : "支持库命令";
        if (ctx.is_callable_ambiguous(cmd.name) || !req.sdk->find_global_command(cmd.name, target_os)) {
            const auto* lib = req.sdk->find_library_info(cmd.library_slot);
            const std::string qual = lib
                ? (!lib->file_stem.empty() ? lib->file_stem : strip_spaces_utf8(lib->name))
                : std::string{};
            if (!qual.empty()) {
                c.label = c.insert_text = qual + "::" + cmd.name;
                c.kind_tag += " · " + qual;
            } else {
                c.kind_tag += " · #" + std::to_string(cmd.library_slot);
            }
        }
        c.kind = CompletionKind::Command;
        c.score = m.score;
        c.is_callable = true;
        c.match_kind = m.kind;
        push_unique_candidate(ctx.res.items, ctx.seen, std::move(c));
    }

    if (req.project && req.assembly && req.assembly->IsWindow() && req.assembly->owner != 0u &&
        req.project->systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp && ctx.windows_on) {
        if (const uint32_t root_type = window_root_type(req.sdk); root_type != 0u) {
            const SdkTypeMeta* root_tm = req.sdk->find_type_by_id(root_type);
            if (root_tm && sdk_type_allowed(req, *root_tm)) {
                std::string form_label = "当前窗口";
                for (const auto& f : visible_forms(*req.project)) {
                    if (f.id == req.assembly->owner) {
                        if (!f.name.empty()) form_label = f.name;
                        break;
                    }
                }
                const std::string tag = "窗口方法 · " + form_label;
                for (uint32_t cid : root_tm->method_cmd_ids) {
                    const auto* cmd = req.sdk->find_command_by_id(root_tm->library_slot, cid);
                    if (!cmd || cmd->name.empty() ||
                        edk::abi::HasFlag(cmd->state, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error)) {
                        continue;
                    }
                    if (!sdk_cmd_allowed(req, *cmd)) continue;
                    if (ctx.emitted_keywords.contains(cmd->name)) continue;
                    if (ctx.callable_sources.contains(fold_ident_key(cmd->name))) continue;
                    ctx.try_add(cmd->name, cmd->english, format_sdk_cmd_detail(*cmd),
                                describe_type(req.project, req.sdk, cmd->return_type),
                                tag, CompletionKind::Command, true, -2);
                }
            }
        }
    }
}

} // namespace easycore_ide::core::completion_collect
