#include "ide_completion.hpp"
#include "ide_completion_collect_internal.hpp"
#include "ide_universal_symbols.hpp"
#include "ide_window_types.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace completion_collect {

using namespace completion_detail;

bool is_caret_in_string_or_comment(std::string_view before) noexcept {
    QuoteScannerState qs;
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
        if (c == '\'' || (c == '/' && i + 1 < before.size() && before[i + 1] == '/') ||
            before.substr(i).starts_with("‘") || before.substr(i).starts_with("’")) {
            return true;
        }
        ++i;
    }
    return qs.in_string();
}

std::string format_var_detail(std::string_view type_name,
                              std::string_view array_spec,
                              std::string_view remark) {
    std::string d(type_name);
    if (!array_spec.empty()) {
        d += "[";
        d += array_spec;
        d += "]";
    }
    if (!remark.empty()) {
        if (!d.empty()) d += "  — ";
        d += remark;
    }
    return d;
}

std::string format_live_sub_sig(const LiveSubDecl& s) {
    std::string sig = "(";
    for (size_t i = 0; i < s.params.size(); ++i) {
        if (i > 0) sig += ", ";
        if (!s.params[i].flags.empty()) {
            sig += s.params[i].flags;
            sig += " ";
        }
        sig += s.params[i].name;
        if (!s.params[i].type_name.empty()) {
            sig += ": ";
            sig += s.params[i].type_name;
        }
    }
    sig += ")";
    return sig;
}

std::string format_handler_sig(const eobjparse::sections::Handler& h,
                               const eobjparse::Project* proj,
                               const SdkMetadataIndex* sdk) {
    std::string sig = "(";
    for (size_t i = 0; i < h.argumentVariables.size(); ++i) {
        if (i > 0) sig += ", ";
        const auto& a = h.argumentVariables[i];
        if (a.flags & 0x0002u) sig += "参考 ";
        if (a.flags & 0x0004u) sig += "可空 ";
        if (a.flags & 0x0008u) sig += "数组 ";
        sig += a.name;
        const std::string t = describe_type(proj, sdk, a.type);
        if (!t.empty()) {
            sig += ": ";
            sig += t;
        }
    }
    sig += ")";
    if (proj) {
        bool is_async = false;
        bool is_fallible = false;
        for (const auto* ea : proj->extendedAttributes.FindForTarget(h.id, 0u)) {
            if (ea->name == "异步" || ea->name == "async") {
                is_async = edk::attrs::parse_bool_attr_value(ea->value, true);
            } else if (ea->name == "可错误" || ea->name == "fallible") {
                is_fallible = edk::attrs::parse_bool_attr_value(ea->value, true);
            }
        }
        if (is_async) sig += "  [异步]";
        if (is_fallible) sig += "  [可错误]";
    }
    return sig;
}

std::string format_sdk_cmd_detail(const SdkCommandMeta& cmd) {
    std::string detail;
    if (!cmd.args.empty()) {
        detail = "(";
        for (size_t i = 0; i < cmd.args.size(); ++i) {
            if (i > 0) detail += ", ";
            const auto& a = cmd.args[i];
            const bool opt = edk::abi::HasFlag(a.state, edk::abi::ArgState::DefaultValueEmpty) ||
                             edk::abi::HasFlag(a.state, edk::abi::ArgState::HasDefaultValue);
            if (opt) detail.push_back('[');
            detail += !a.name.empty() ? a.name : ("参数" + std::to_string(i + 1));
            if (opt) detail.push_back(']');
        }
        if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::AllowAppendNewArg)) {
            if (!cmd.args.empty()) detail += ", ";
            detail += "...";
        }
        detail += ")";
    } else {
        detail = "(";
        if (cmd.arg_count > 0) {
            detail += std::to_string(cmd.arg_count) + " 个参数";
        }
        detail += ")";
    }
    if (!cmd.english.empty()) {
        detail += "  [";
        detail += cmd.english;
        detail += "]";
    }
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Async)) {
        detail += "  [异步]";
    }
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Fallible)) {
        detail += "  [可错误]";
    }
    return detail;
}

void push_unique_candidate(std::vector<CompletionCandidate>& out,
                           std::unordered_set<std::string>& seen,
                           CompletionCandidate item) {
    if (item.label.empty()) return;
    const std::string key = item.label + '\x1F' + item.kind_tag;
    if (!seen.insert(key).second) return;
    out.push_back(std::move(item));
}

void finalize_candidates(std::vector<CompletionCandidate>& items,
                         size_t max_items,
                         bool preserve_order_on_tie) {
    std::stable_sort(items.begin(), items.end(), [preserve_order_on_tie](const CompletionCandidate& a,
                                                                         const CompletionCandidate& b) {
        if (a.score != b.score) return a.score > b.score;
        if (preserve_order_on_tie) return false;
        return a.label.size() < b.label.size();
    });
    if (max_items > 0 && items.size() > max_items) {
        items.resize(max_items);
    }
}

void suppress_noop_exact_match(std::vector<CompletionCandidate>& items,
                               std::string_view query,
                               std::string_view strip_prefix,
                               bool manual_trigger) {
    if (manual_trigger || query.empty() || items.size() != 1) return;
    std::string_view lbl = items[0].label;
    if (!strip_prefix.empty() && lbl.starts_with(strip_prefix)) {
        lbl.remove_prefix(strip_prefix.size());
    }
    std::string_view ins = items[0].insert_text;
    while (!ins.empty() && ins.back() == ' ') ins.remove_suffix(1);
    if (ascii_iequal(lbl, query) && ascii_iequal(ins, items[0].label)) {
        items.clear();
    }
}

const char* lookup_krnln_operator_symbol(uint16_t lib_slot,
                                         uint32_t cmd_id,
                                         std::string_view name) noexcept {
    if (lib_slot != 0u) return nullptr;
    switch (cmd_id) {
        case 15u: return "×";
        case 16u: return "÷";
        case 17u: return "\\";
        case 18u: return "%";
        case 19u: return "＋";
        case 20u: return "－";
        case 21u: return "-";
        case 38u: return "＝";
        case 39u: return "≠";
        case 40u: return "＜";
        case 41u: return "＞";
        case 42u: return "≤";
        case 43u: return "≥";
        case 44u: return "≈";
        case 45u: return "且";
        case 46u: return "或";
        case 52u: return "＝";
        default:  break;
    }
    if (name == "相乘")       return "×";
    if (name == "相除")       return "÷";
    if (name == "整除")       return "\\";
    if (name == "求余数")     return "%";
    if (name == "相加")       return "＋";
    if (name == "相减")       return "－";
    if (name == "负")         return "-";
    if (name == "等于")       return "＝";
    if (name == "不等于")     return "≠";
    if (name == "小于")       return "＜";
    if (name == "大于")       return "＞";
    if (name == "小于或等于") return "≤";
    if (name == "大于或等于") return "≥";
    if (name == "近似等于")   return "≈";
    if (name == "并且")       return "且";
    if (name == "或者")       return "或";
    if (name == "赋值")       return "＝";
    return nullptr;
}

} // namespace completion_collect

namespace {

using namespace completion_detail;
using namespace completion_collect;

void collect_member_completions(const CompletionRequest& req,
                                const LiveSymbolIndex& live,
                                const ResolvedType& owner,
                                std::string_view query,
                                bool explicit_pinyin,
                                CompletionResult& res) {
    const std::string owner_name = !owner.display_name.empty()
        ? owner.display_name : describe_type(req.project, req.sdk, owner.type_id);
    res.context_label = owner_name.empty() ? "对象成员" : ("成员 · " + owner_name);
    std::unordered_set<std::string> seen;

    auto try_add = [&](std::string name, std::string eng, std::string detail, std::string ret_type,
                       std::string kind_tag, CompletionKind kind, bool callable, int32_t bonus) {
        SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
        if (!query.empty()) {
            m = match_symbol_utf8(name, eng, query, explicit_pinyin, false);
            if (!m) return;
        }
        CompletionCandidate c;
        c.label = name;
        c.insert_text = std::move(name);
        c.detail = std::move(detail);
        c.return_type = std::move(ret_type);
        c.kind_tag = std::move(kind_tag);
        c.kind = kind;
        c.score = m.score + bonus;
        c.is_callable = callable;
        c.match_kind = m.kind;
        push_unique_candidate(res.items, seen, std::move(c));
    };

    auto add_sdk_type_members = [&](uint32_t tid) {
        if (!req.sdk) return;
        const SdkTypeMeta* tm = req.sdk->find_type_by_id(tid);
        if (!tm || !sdk_type_allowed(req, *tm)) return;
        for (const auto& p : tm->properties) {
            if (!sdk_prop_allowed(req, *tm, p)) continue;
            try_add(p.name, p.english, describe_type(req.project, req.sdk, p.value_type), {},
                    sdk_property_label(*tm, p),
                    tm->is_enum ? CompletionKind::Constant : CompletionKind::Member, false, 40);
        }
        auto add_methods_of = [&](const SdkTypeMeta& mtype, bool inherited, bool func_provider, int bonus) {
            for (uint32_t cid : mtype.method_cmd_ids) {
                if (inherited && !window_base_method_inherited(cid, func_provider)) {
                    continue;
                }
                if (const auto* cmd = req.sdk->find_command_by_id(mtype.library_slot, cid)) {
                    if (cmd->name.empty() ||
                        edk::abi::HasFlag(cmd->state, edk::abi::CommandState::Hidden | edk::abi::CommandState::Error)) {
                        continue;
                    }
                    if (!sdk_cmd_allowed(req, *cmd)) continue;
                    try_add(cmd->name, cmd->english, format_sdk_cmd_detail(*cmd),
                            describe_type(req.project, req.sdk, cmd->return_type),
                            "对象方法", CompletionKind::Command, true, bonus);
                }
            }
        };
        add_methods_of(*tm, false, false, 35);
        const auto root_type = window_root_type(req.sdk);
        if (root_type && tm->is_window_unit && tid != root_type && tid != window_menu_type(root_type)) {
            const bool is_func_provider = edk::abi::HasFlag(tm->state, edk::abi::DataTypeState::FunctionProvider);
            if (const SdkTypeMeta* base_win = req.sdk->find_type_by_id(root_type);
                base_win && sdk_type_allowed(req, *base_win)) {
                add_methods_of(*base_win, true, is_func_provider, 30);
            }
        }
    };

    if (owner.live_struct) {
        for (const auto& m : owner.live_struct->members) {
            try_add(m.name, {}, format_var_detail(m.type_name, m.array_spec, m.remark), {},
                    "结构成员", CompletionKind::Member, false, 52);
        }
    }
    if (owner.live_class) {
        const bool same_class = live.has_active_asm && live.active_is_class &&
                                live.active_asm_name == owner.live_class->name;
        for (const auto& m : owner.live_class->methods) {
            if (!same_class && !m.is_public) continue;
            if (m.name == "_初始化" || m.name == "_销毁") continue;
            try_add(m.name, {}, format_live_sub_sig(m), m.return_type,
                    "类方法", CompletionKind::Command, true, 52);
        }
    }

    if (req.project && edk::ids::IsUserDataType(owner.type_id) &&
        edk::ids::AllType(owner.type_id) != edk::ids::kKindForm &&
        edk::ids::AssemblyKindOf(owner.type_id) != edk::ids::AssemblyKind::Class) {
        for (const auto& dt : req.project->program.dataTypes) {
            if (dt.id == owner.type_id) {
                for (const auto& m : dt.memberList) {
                    try_add(m.name, {}, describe_type(req.project, req.sdk, m.type), {},
                            "结构成员", CompletionKind::Member, false, 50);
                }
            }
        }
    } else if (req.project && edk::ids::AllType(owner.type_id) == edk::ids::kKindForm) {
        for (const auto& f : visible_forms(*req.project)) {
            if (f.id == owner.type_id) {
                const bool page = eobjparse::universal::is_page(f);
                if (eobjparse::universal::is_form(f) && !page)
                    try_add("销毁", {}, "销毁 (立即销毁)", {}, "窗口方法", CompletionKind::Command, true, 45);
                for (const auto& u : f.units) {
                    if (u.parent == 0u) continue;
                    try_add(u.name, {}, describe_type(req.project, req.sdk, u.dataType), {},
                            page ? "页面组件" : "窗口组件", CompletionKind::Member, false, 55);
                }
            }
        }
        if (const auto root = window_root_type(req.sdk)) add_sdk_type_members(root);
    } else if (edk::ids::IsLibraryDataType(owner.type_id)) {
        add_sdk_type_members(owner.type_id);
    } else if (req.project && edk::ids::AssemblyKindOf(owner.type_id) == edk::ids::AssemblyKind::Class) {
        uint32_t cur_cls = owner.type_id;
        std::unordered_set<uint32_t> seen_cls;
        int32_t bonus = 50;
        while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
            const bool same_class = (req.assembly && req.assembly->id == cur_cls);
            for (const auto& h : req.project->program.handlers) {
                if (h.assembly != cur_cls) continue;
                if (!same_class && !h.IsPublic()) continue;
                if (h.name == "_初始化" || h.name == "_销毁") continue;
                try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType),
                        "类方法", CompletionKind::Command, true, bonus);
            }
            const auto* cls_asm = req.project->program.FindAssembly(cur_cls);
            cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
            bonus = std::max<int32_t>(36, bonus - 4);
        }
    }

    finalize_candidates(res.items, req.max_items, query.empty());
    suppress_noop_exact_match(res.items, query, {}, req.manual_trigger);
}

} // namespace

CompletionResult collect_ide_completions(const CompletionRequest& req) {
    using namespace completion_detail;
    using namespace completion_collect;

    CompletionResult res;
    const size_t caret = std::min(req.caret_byte, req.line_utf8.size());
    const std::string_view before = req.line_utf8.substr(0, caret);
    res.replace_end = caret;

    const LiveSymbolIndex live = build_live_index(req);

    // 1. 声明表的扩展属性名/属性值列与类型列
    auto head = trim_easy_ws_sv(before);
    if (head.starts_with('.')) head.remove_prefix(1);
    const auto paren = std::min(head.find('('), head.find("（"));
    const bool macro_flow = req.role == CompletionCellRole::Statement && paren != head.npos &&
        (trim_easy_ws_sv(head.substr(0, paren)) == "条件判断" || trim_easy_ws_sv(head.substr(0, paren)) == "条件判断开始") &&
        !head.ends_with(')') && !head.ends_with("）");
    if (macro_flow || req.role == CompletionCellRole::AttrName || req.role == CompletionCellRole::AttrValue) {
        collect_attr_completions(req, before, caret, macro_flow, res);
        return res;
    }

    if (req.role != CompletionCellRole::Statement) {
        size_t start = 0;
        while (start < before.size() && (before[start] == ' ' || before[start] == '\t')) ++start;
        std::string_view q = before.substr(start);
        bool explicit_py = false;
        if (!q.empty() && (q.front() == ';' || q.front() == ':')) {
            explicit_py = true;
            q.remove_prefix(1);
        }
        res.replace_start = start;
        res.replace_end = req.line_utf8.size();
        res.query_display = std::string(q);
        collect_type_completions(req, live, q, explicit_py, res);
        return res;
    }

    if (is_caret_in_string_or_comment(before)) return res;

    if (!req.manual_trigger && caret < req.line_utf8.size() &&
        starts_with_ident_char(req.line_utf8.substr(caret))) {
        return res;
    }

    const size_t chain_start = find_expr_chain_start(before);
    const std::string_view chain = before.substr(chain_start);
    if (chain.empty() && !req.manual_trigger) return res;

    // 2a. `#` 常量/枚举补全
    if (!chain.empty() && chain.front() == '#') {
        res.replace_start = chain_start;
        std::string_view after_hash = chain.substr(1);
        bool explicit_py = false;
        if (!after_hash.empty() && (after_hash.front() == ';' || after_hash.front() == ':')) {
            explicit_py = true;
            after_hash.remove_prefix(1);
        }
        res.query_display = "#" + std::string(after_hash);
        collect_constant_completions(req, live, after_hash, explicit_py, res);
        return res;
    }

    // 2b. `&` 子程序地址补全
    if (!chain.empty() && chain.front() == '&') {
        collect_sub_address_completions(req, live, chain_start, chain, res);
        return res;
    }

    // 2c. `.` / `．` 点成员/属性/方法补全（排除行首流程指令 `.如果`）
    size_t dot_pos = 0, dot_len = 0;
    if (!chain.empty() && find_last_dot_utf8(chain, dot_pos, dot_len) && dot_pos > 0) {
        const std::string_view recv_expr = chain.substr(0, dot_pos);
        std::string_view member_q = chain.substr(dot_pos + dot_len);
        bool explicit_py = false;
        if (!member_q.empty() && (member_q.front() == ';' || member_q.front() == ':')) {
            explicit_py = true;
            member_q.remove_prefix(1);
        }
        const ResolvedType cur = resolve_receiver_expr(req, live, recv_expr);
        if (cur.valid()) {
            res.replace_start = chain_start + dot_pos + dot_len;
            res.query_display = std::string(member_q);
            collect_member_completions(req, live, cur, member_q, explicit_py, res);
            return res;
        }
    }

    // 2d. 常规符号与命令补全
    size_t tok_start = chain_start;
    std::string_view raw_q = chain;
    const CallName call(chain);
    if (!call.source.empty()) {
        tok_start += call.source.size() + 2;
        raw_q = call.name;
    }
    if (!raw_q.empty() && raw_q.front() == '.') {
        tok_start += 1u;
        raw_q.remove_prefix(1);
    } else if (raw_q.starts_with("．")) {
        tok_start += 3u;
        raw_q.remove_prefix(3);
    }
    bool explicit_py = false;
    if (!raw_q.empty() && (raw_q.front() == ';' || raw_q.front() == ':')) {
        explicit_py = true;
        raw_q.remove_prefix(1);
    }
    if (raw_q.empty() && call.source.empty() && !req.manual_trigger) return res;
    if (!req.manual_trigger && !raw_q.empty() &&
        raw_q.front() >= '0' && raw_q.front() <= '9') {
        return res;
    }

    res.replace_start = tok_start;
    res.query_display = std::string(raw_q);
    res.context_label = explicit_py ? "拼音符号与命令" : "符号与命令";

    StatementCompletionContext ctx{
        req,
        live,
        raw_q,
        explicit_py,
        !req.project || project_windows_enabled(*req.project),
        res,
        {},
        {},
        {},
    };

    if (!call.source.empty()) {
        collect_qualified_call_completions(ctx, call.source);
        return res;
    }

    index_callable_ambiguity_sources(ctx);
    collect_local_and_scope_vars(ctx);
    collect_live_project_symbols(ctx);
    collect_saved_project_symbols(ctx);
    collect_keyword_completions(ctx);
    collect_module_callable_completions(ctx);
    collect_sdk_and_window_method_completions(ctx);

    finalize_candidates(res.items, req.max_items, raw_q.empty());
    suppress_noop_exact_match(res.items, raw_q, {}, req.manual_trigger);
    return res;
}

ExactAutoExpandResult resolve_exact_auto_expand(const CompletionRequest& req) {
    using namespace completion_detail;
    using namespace completion_collect;

    ExactAutoExpandResult out;
    if (req.line_utf8.empty()) return out;

    const size_t caret = std::min(req.caret_byte, req.line_utf8.size());
    const std::string_view before = req.line_utf8.substr(0, caret);
    const std::string_view suffix = req.line_utf8.substr(caret);

    if (caret < req.line_utf8.size() && starts_with_ident_char(suffix)) {
        return out;
    }

    bool has_explicit_qualifier = false;
    if (req.role == CompletionCellRole::Statement) {
        if (is_caret_in_string_or_comment(before)) return out;
        const size_t chain_start = find_expr_chain_start(before);
        const std::string_view chain = before.substr(chain_start);
        if (chain.empty()) return out;
        has_explicit_qualifier = !CallName(chain).source.empty();
    } else {
        if (trim_easy_ws_sv(before).empty()) return out;
    }

    CompletionRequest probe = req;
    probe.manual_trigger = true;
    probe.max_items = 8;
    const CompletionResult res = collect_ide_completions(probe);
    if (res.items.empty()) return out;

    const size_t s0 = std::min(res.replace_start, req.line_utf8.size());
    const size_t s1 = std::min(res.replace_end, req.line_utf8.size());
    if (s0 >= s1) return out;

    const std::string_view raw_token = req.line_utf8.substr(s0, s1 - s0);
    std::string_view qcore = raw_token;
    if (req.role == CompletionCellRole::AttrName && !qcore.empty() && qcore.front() == '@') {
        qcore.remove_prefix(1);
    } else if (!qcore.empty() && (qcore.front() == '#' || qcore.front() == '&')) {
        qcore.remove_prefix(1);
    }
    bool explicit_py = false;
    if (!qcore.empty() && (qcore.front() == ';' || qcore.front() == ':')) {
        explicit_py = true;
        qcore.remove_prefix(1);
    }
    if (qcore.empty()) return out;
    if (!explicit_py && qcore.front() >= '0' && qcore.front() <= '9') return out;

    const CompletionCandidate& top = res.items[0];
    if (!is_exact_symbol_match(top.match_kind)) return out;

    if (!has_explicit_qualifier) {
        if (top.insert_text.find("::") != std::string::npos) return out;
        auto norm_ins = [](std::string_view sv) noexcept {
            while (!sv.empty() && sv.back() == ' ') sv.remove_suffix(1);
            return sv;
        };
        const std::string_view top_ins = norm_ins(top.insert_text);
        const bool top_literal_exact = (top.match_kind == SymbolMatchKind::Exact);
        for (size_t i = 1; i < res.items.size(); ++i) {
            const auto& item = res.items[i];
            if (!is_exact_symbol_match(item.match_kind)) continue;
            if (item.insert_text.find("::") != std::string::npos) return out;
            if (top_literal_exact && item.match_kind != SymbolMatchKind::Exact) continue;
            if (norm_ins(item.insert_text) != top_ins) return out;
            if (top.is_callable && item.is_callable && top.kind == CompletionKind::Command &&
                item.kind == CompletionKind::Command && item.kind_tag != top.kind_tag) {
                return out;
            }
        }
    }

    if (top.match_kind != SymbolMatchKind::Exact && !explicit_py && qcore.size() < 2u) {
        return out;
    }

    const bool suffix_has_paren = has_call_parenthesis(req.line_utf8.substr(s1));

    const bool is_block_kw = (req.role == CompletionCellRole::Statement) &&
        (top.label == "如果" || top.label == "如果真" ||
         top.label == "判断" || top.label == "判断开始" ||
         top.label == "条件判断" || top.label == "条件判断开始" ||
         top.label == "计次循环首" || top.label == "判断循环首" ||
         top.label == "循环判断首" || top.label == "变量循环首" ||
         top.label == "尝试" || top.label == "出错" || top.label == "并发");

    const bool has_params = !top.detail.empty() && top.detail != "()" &&
                            !top.detail.starts_with("() ") && top.detail != "无参数";

    std::string_view ins_trimmed = top.insert_text;
    while (!ins_trimmed.empty() && ins_trimmed.back() == ' ') ins_trimmed.remove_suffix(1);
    const bool text_changes = (ins_trimmed != raw_token);
    const bool adds_parens = (top.is_callable && !suffix_has_paren);
    if (!text_changes && !adds_parens) return out;

    out.active = true;
    out.replace_start = s0;
    out.replace_end = s1;
    out.label = top.label;
    out.insert_text = top.insert_text;
    out.detail = top.detail;
    out.kind = top.kind;
    out.match_kind = top.match_kind;
    out.is_callable = top.is_callable;
    out.has_params = has_params;
    out.suffix_has_paren = suffix_has_paren;
    out.is_block_keyword = is_block_kw;
    return out;
}

} // namespace easycore_ide::core
