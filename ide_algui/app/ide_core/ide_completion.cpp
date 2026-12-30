#include "ide_completion.hpp"
#include "ide_completion_internal.hpp"
#include "ide_window_types.hpp"
#include "ide_universal_symbols.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

using namespace completion_detail;

// 扫描 [0, caret) 判断光标是否落在字符串字面量（"..." / “...”）或注释（' / ‘ / ’ / //）内部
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

std::string format_var_detail(std::string_view type_name, std::string_view array_spec, std::string_view remark) {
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
                         bool preserve_order_on_tie = false) {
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

// 核心支持库（krnln, slot 0）17 条内置运算符命令 -> 规范符号映射
// 补全上屏时直接插入运算符符号，不追加 " ()"。
const char* lookup_krnln_operator_symbol(uint16_t lib_slot, uint32_t cmd_id, std::string_view name) noexcept {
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

// 分类补全收集器

void collect_type_completions(const CompletionRequest& req,
                              const LiveSymbolIndex& live,
                              std::string_view query,
                              bool explicit_pinyin,
                              CompletionResult& res) {
    res.context_label = (req.role == CompletionCellRole::BaseClassDecl) ? "基类模块" : "数据类型";
    std::unordered_set<std::string> seen;

    auto try_add = [&](std::string name, std::string eng, std::string detail,
                       std::string kind_tag, int32_t bonus) {
        SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
        if (!query.empty()) {
            m = match_symbol_utf8(name, eng, query, explicit_pinyin, false);
            if (!m) return;
        }
        CompletionCandidate c;
        c.label = name;
        c.insert_text = std::move(name);
        c.detail = std::move(detail);
        c.kind_tag = std::move(kind_tag);
        c.kind = CompletionKind::Type;
        c.score = m.score + bonus;
        c.match_kind = m.kind;
        push_unique_candidate(res.items, seen, std::move(c));
    };

    if (req.role == CompletionCellRole::BaseClassDecl) {
        for (const auto& cls : live.classes) {
            if (live.has_active_asm && cls.name == live.active_asm_name) continue;
            try_add(cls.name, {}, cls.remark.empty() ? "类模块" : cls.remark, "类模块", 55);
        }
        if (req.project) {
            for (const auto& a : req.project->program.assemblies) {
                if (!a.IsClass() || a.name.empty()) continue;
                if (req.assembly && a.id == req.assembly->id) continue;
                std::string_view mod_name;
                if (is_imported_module_assembly(*req.project, a, &mod_name)) {
                    if (mod_name.empty()) continue;
                    std::string det = a.remark.empty()
                        ? ("易模块类 · " + std::string(mod_name))
                        : (std::string(mod_name) + " · " + a.remark);
                    try_add(a.name, {}, std::move(det), "模块类", 46);
                } else if (!(a.classFlags & 2u)) {
                    try_add(a.name, {}, a.remark.empty() ? "类模块" : a.remark, "类模块", 50);
                }
            }
        }
        finalize_candidates(res.items, req.max_items, query.empty());
        suppress_noop_exact_match(res.items, query, {}, req.manual_trigger);
        return;
    }

    static constexpr struct { const char* name; const char* eng; const char* desc; int32_t bonus; } kPrimitives[] = {
        {"整数型",         "int",      "32 位有符号整数",           60},
        {"文本型",         "text",     "字符串",                   60},
        {"逻辑型",         "bool",     "真 / 假",                  60},
        {"字节集",         "bin",      "二进制字节数组",           60},
        {"双精度小数型",   "double",   "64 位浮点数",              60},
        {"小数型",         "float",    "32 位浮点数",              60},
        {"长整数型",       "int64",    "64 位有符号整数",          60},
        {"短整数型",       "short",    "16 位有符号整数",          60},
        {"字节型",         "byte",     "8 位无符号字节",           60},
        {"日期时间型",     "datetime", "日期时间值",               60},
        {"子程序指针",     "subptr",   "子程序地址",               60},
        {"通用型",         "any",      "任意类型",                 60},
        {"正整数型",       "uint32",   "32 位无符号整数",          44},
        {"长正整数型",     "uint64",   "64 位无符号整数",          44},
        {"短正整数型",     "uint16",   "16 位无符号整数",          44},
        {"平台整数型",     "intptr",   "平台指针宽度有符号整数",   44},
        {"平台正整数型",   "uintptr",  "平台指针宽度无符号整数",   44},
    };
    for (const auto& p : kPrimitives) {
        try_add(p.name, p.eng, p.desc, "基本类型", p.bonus);
    }

    for (const auto& st : live.structs) {
        try_add(st.name, {}, st.remark.empty() ? "自定义数据类型" : st.remark, "数据类型", 54);
    }
    for (const auto& cls : live.classes) {
        try_add(cls.name, {}, cls.remark.empty() ? "类模块" : cls.remark, "类模块", 48);
    }

    if (req.project) {
        for (const auto& dt : req.project->program.dataTypes) {
            if (dt.name.empty()) continue;
            if (dt.flags & 0x02u) {
                const std::string_view mod_name = find_module_name_for_id(*req.project, dt.id);
                if (mod_name.empty()) continue;
                std::string det = dt.remark.empty()
                    ? ("易模块类型 · " + std::string(mod_name))
                    : (std::string(mod_name) + " · " + dt.remark);
                try_add(dt.name, {}, std::move(det), "模块类型", 46);
                continue;
            }
            try_add(dt.name, {}, dt.remark.empty() ? "自定义数据类型" : dt.remark, "数据类型", 50);
        }
        for (const auto& a : req.project->program.assemblies) {
            if (!a.IsClass() || a.name.empty()) continue;
            std::string_view mod_name;
            if (is_imported_module_assembly(*req.project, a, &mod_name)) {
                if (mod_name.empty()) continue;
                std::string det = a.remark.empty()
                    ? ("易模块类 · " + std::string(mod_name))
                    : (std::string(mod_name) + " · " + a.remark);
                try_add(a.name, {}, std::move(det), "模块类", 44);
                continue;
            }
            if (a.classFlags & 2u) continue;
            try_add(a.name, {}, a.remark.empty() ? "类模块" : a.remark, "类模块", 45);
        }
    }

    if (req.sdk) {
        for (const auto& t : req.sdk->types()) {
            if (t.hidden || t.name.empty()) continue;
            if (!sdk_type_allowed(req, t)) continue;
            const bool is_core_json = (t.type_id == edk::abi::kJsonDataType);
            std::string det = !t.explain.empty()
                ? t.explain
                : (t.is_window_unit ? "支持库窗口组件" : "支持库数据类型");
            if (t.library_slot > 0u) {
                const std::string libn = resolve_sdk_lib_display_name(req.sdk, t.library_slot);
                if (!libn.empty() && det.find(libn) == std::string::npos) {
                    det = libn + " · " + det;
                }
            }
            const std::string eng = (!t.english.empty() ? t.english : (is_core_json ? std::string("json") : std::string()));
            try_add(t.name, eng, std::move(det),
                    is_core_json ? "核心类型" : "支持库类型",
                    is_core_json ? 58 : 20);
        }
    }

    finalize_candidates(res.items, req.max_items, query.empty());
    suppress_noop_exact_match(res.items, query, {}, req.manual_trigger);
}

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

    // Form and class IDs also occupy the user type range.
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

void collect_constant_completions(const CompletionRequest& req,
                                  const LiveSymbolIndex& live,
                                  std::string_view raw_after_hash,
                                  bool explicit_pinyin,
                                  CompletionResult& res) {
    std::unordered_set<std::string> seen;

    // 枚举常量 `#类型.成员` / `#类型．成员`
    size_t dot_pos = 0, dot_len = 0;
    if (find_last_dot_utf8(raw_after_hash, dot_pos, dot_len) && dot_pos > 0 && req.sdk) {
        const std::string_view type_q = raw_after_hash.substr(0, dot_pos);
        const std::string_view elem_q = raw_after_hash.substr(dot_pos + dot_len);
        const SdkTypeMeta* matched_type = find_sdk_type_for_req(req, type_q);
        if (!matched_type) {
            for (const auto& t : req.sdk->types()) {
                if (t.is_enum && sdk_type_allowed(req, t) &&
                    match_symbol_utf8(t.name, t.english, type_q, false, true)) {
                    matched_type = &t;
                    break;
                }
            }
        }
        if (matched_type) {
            res.context_label = "枚举 · #" + matched_type->name;
            res.replace_start += 1u + dot_pos + dot_len; // 保留 `#类型.`，只替换点后的成员名
            res.query_display = std::string(elem_q);
            for (const auto& el : matched_type->properties) {
                SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
                if (!elem_q.empty()) {
                    m = match_symbol_utf8(el.name, el.english, elem_q, explicit_pinyin, false);
                    if (!m) continue;
                }
                CompletionCandidate c;
                c.label = el.name;
                c.insert_text = el.name;
                c.detail = "#" + matched_type->name + "." + el.name;
                c.kind_tag = "枚举成员";
                c.kind = CompletionKind::Constant;
                c.score = m.score + 40;
                c.match_kind = m.kind;
                push_unique_candidate(res.items, seen, std::move(c));
            }
            finalize_candidates(res.items, req.max_items, elem_q.empty());
            suppress_noop_exact_match(res.items, elem_q, {}, req.manual_trigger);
            return;
        }
    }

    // `#前缀::常量` / `#前缀::枚举` 限定补全（支持支持库别名/stem/去空格显示名 与 易模块名/文件名stem）
    const CallName hash_call(raw_after_hash);
    if (!hash_call.source.empty()) {
        res.context_label = "#" + std::string(hash_call.source) + "::";
        res.replace_start += 1u + hash_call.source.size() + 2u;
        std::string_view q_bare = hash_call.name;
        if (!q_bare.empty() && (q_bare.front() == ';' || q_bare.front() == ':')) {
            explicit_pinyin = true;
            q_bare.remove_prefix(1);
        }
        res.query_display = std::string(q_bare);
        auto try_add_bare = [&](std::string name, std::string eng, std::string detail,
                                std::string kind_tag, int32_t bonus) {
            SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
            if (!q_bare.empty()) {
                m = match_symbol_utf8(name, eng, q_bare, explicit_pinyin, false);
                if (!m) return;
            }
            CompletionCandidate c;
            c.label = name;
            c.insert_text = std::move(name);
            c.detail = std::move(detail);
            c.kind_tag = std::move(kind_tag);
            c.kind = CompletionKind::Constant;
            c.score = m.score + bonus;
            c.match_kind = m.kind;
            push_unique_candidate(res.items, seen, std::move(c));
        };
        if (req.project) {
            for (const auto& c : req.project->resource.constants) {
                if (c.name.empty() || !c.hidden) continue;
                const auto* mod = find_module_record_for_id(*req.project, c.id);
                if (!mod || !module_record_matches_qualifier(*mod, hash_call.source)) continue;
                try_add_bare(c.name, {}, ec::core::format_constant_display(c),
                             "模块常量 · " + (!mod->name.empty() ? mod->name : std::string(module_path_stem(mod->path))), 48);
            }
        }
        if (req.sdk) {
            auto lib_slot_matches = [&](uint16_t slot) -> bool {
                if (req.sdk->matches_library(slot, hash_call.source)) return true;
                if (req.project && slot < req.project->program.libraries.size()) {
                    return matches_library_descriptor_qualifier(slot, req.project->program.libraries[slot], hash_call.source);
                }
                return false;
            };
            for (const auto& lc : req.sdk->constants()) {
                if (!lib_slot_matches(lc.library_slot)) continue;
                std::string det = !lc.explain.empty()
                    ? lc.explain
                    : (!lc.english.empty() ? lc.english
                                           : (resolve_sdk_lib_display_name(req.sdk, lc.library_slot) + "常量"));
                try_add_bare(lc.name, lc.english, std::move(det), "库常量", 30);
            }
            for (const auto& t : req.sdk->types()) {
                if (!t.is_enum || !sdk_type_allowed(req, t)) continue;
                if (!lib_slot_matches(t.library_slot)) continue;
                try_add_bare(t.name, t.english, "枚举数据类型", "枚举类型", 25);
            }
        }
        finalize_candidates(res.items, req.max_items, q_bare.empty());
        suppress_noop_exact_match(res.items, q_bare, {}, req.manual_trigger);
        return;
    }

    res.context_label = "工程与支持库常量";
    const std::string_view q = raw_after_hash;
    auto try_add = [&](std::string name, std::string eng, std::string detail,
                       std::string kind_tag, int32_t bonus) {
        SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
        if (!q.empty()) {
            m = match_symbol_utf8(name, eng, q, explicit_pinyin, false);
            if (!m) return;
        }
        CompletionCandidate c;
        c.label = "#" + name;
        c.insert_text = "#" + name;
        c.detail = std::move(detail);
        c.kind_tag = std::move(kind_tag);
        c.kind = CompletionKind::Constant;
        c.score = m.score + bonus;
        c.match_kind = m.kind;
        push_unique_candidate(res.items, seen, std::move(c));
    };

    // 1) 实时未保存常量（位于库常量之前）
    for (const auto& c : live.constants) {
        std::string det = c.value;
        if (!c.remark.empty()) {
            if (!det.empty()) det += "  — ";
            det += c.remark;
        }
        try_add(c.name, {}, std::move(det), "工程常量", 64);
    }

    // 2) 已保存工程常量（含已引用易模块公开常量桩）
    if (req.project) {
        for (const auto& c : req.project->resource.constants) {
            if (c.name.empty()) continue;
            if (c.hidden) {
                const std::string_view mod_name = find_module_name_for_id(*req.project, c.id);
                if (mod_name.empty()) continue;
                try_add(c.name, {}, ec::core::format_constant_display(c),
                        "模块常量 · " + std::string(mod_name), 48);
                continue;
            }
            try_add(c.name, {}, ec::core::format_constant_display(c), "工程常量", 60);
        }
    }

    // 3) 实载支持库常量（先匹配再构造说明，避免全量分配）
    if (req.sdk && !req.sdk->constants().empty()) {
        for (const auto& lc : req.sdk->constants()) {
            SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
            if (!q.empty()) {
                m = match_symbol_utf8(lc.name, lc.english, q, explicit_pinyin, false);
                if (!m) continue;
            }
            CompletionCandidate c;
            c.label = "#" + lc.name;
            c.insert_text = c.label;
            c.detail = !lc.explain.empty()
                ? lc.explain
                : (!lc.english.empty() ? lc.english
                                       : (resolve_sdk_lib_display_name(req.sdk, lc.library_slot) + "常量"));
            c.kind_tag = "库常量";
            c.kind = CompletionKind::Constant;
            c.score = m.score + 30;
            c.match_kind = m.kind;
            push_unique_candidate(res.items, seen, std::move(c));
        }
    }

    if (req.sdk) {
        for (const auto& t : req.sdk->types()) {
            if (!t.is_enum || !sdk_type_allowed(req, t)) continue;
            try_add(t.name, t.english, "枚举数据类型", "枚举类型", 25);
        }
    }

    finalize_candidates(res.items, req.max_items, q.empty());
    suppress_noop_exact_match(res.items, q, "#", req.manual_trigger);
}

} // namespace

// 公开入口 1：collect_ide_completions

CompletionResult collect_ide_completions(const CompletionRequest& req) {
    using namespace completion_detail;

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
        size_t start = 0;
        while (start < before.size() && (before[start] == ' ' || before[start] == '\t')) ++start;
        std::string_view q = before.substr(start);
        if (req.role == CompletionCellRole::AttrName) {
            if (!q.empty() && q.front() == '@') {
                q.remove_prefix(1);
            } else if (q.starts_with("\xEF\xBC\xA0")) {
                q.remove_prefix(3);
            }
        }
        bool explicit_py = false;
        if (!q.empty() && (q.front() == ';' || q.front() == ':')) {
            explicit_py = true;
            q.remove_prefix(1);
        }
        res.replace_start = start;
        res.replace_end = req.line_utf8.size();
        res.query_display = std::string(q);
        std::unordered_set<std::string> seen;

        if (req.role == CompletionCellRole::AttrName) {
            res.context_label = "扩展属性";
            const uint32_t want_mask = edk::attrs::Raw(req.attr_target);
            const auto add_schema = [&](const SdkAttrSchemaMeta& a) {
                if (want_mask != 0u && a.target_mask != 0u && (a.target_mask & want_mask) == 0u) return;
                SymbolMatchResult m{SymbolMatchKind::Prefix, 650};
                if (!q.empty()) {
                    m = match_symbol_utf8(a.name, a.alias, q, explicit_py, false);
                    if (!m && a.name == "边界编码") {
                        m = match_symbol_utf8("编码", "encoding", q, explicit_py, false);
                    }
                    if (!m) return;
                }
                const std::string hint = format_attr_value_kind_hint(a, false);
                std::string type_tag = hint.empty() ? std::string{} : ("[" + hint + "] ");
                if (a.hook_cmd_slot >= 0) {
                    type_tag += "[自动注册·槽位#" + std::to_string(a.hook_cmd_slot) + "] ";
                }
                CompletionCandidate c;
                c.label = a.name;
                c.insert_text = a.name;
                c.detail = type_tag + (a.doc.empty() ? a.group : a.doc);
                c.return_type = a.group.empty() ? a.namespace_name : a.group;
                c.kind_tag = a.origin == static_cast<uint8_t>(edk::attrs::Origin::SystemBuiltin)
                    ? "内置属性" : (a.namespace_name.empty() ? "扩展属性" : a.namespace_name);
                c.kind = CompletionKind::Constant;
                c.score = m.score + (a.origin == static_cast<uint8_t>(edk::attrs::Origin::SystemBuiltin) ? 40 : 20);
                c.match_kind = m.kind;
                push_unique_candidate(res.items, seen, std::move(c));
            };
            if (req.sdk) {
                for (const auto& a : req.sdk->attr_schemas()) add_schema(a);
            } else {
                for (const auto& b : edk::attrs::builtin_attr_schemas()) {
                    add_schema(make_sdk_attr_schema(b));
                }
            }
        } else {
            res.context_label = "属性值";
            SdkAttrSchemaMeta fallback_schema;
            const SdkAttrSchemaMeta* schema = req.sdk ? req.sdk->find_attr_schema(req.attr_name) : nullptr;
            if (!schema) {
                if (const auto* b = edk::attrs::find_builtin_attr_schema(req.attr_name)) {
                    fallback_schema = make_sdk_attr_schema(*b);
                    schema = &fallback_schema;
                }
            }
            std::vector<std::pair<std::string, std::string>> opts;
            std::string value_kind_tag = macro_flow ? "条件宏" : "属性值";
            if (macro_flow || eobjparse::sections::IsEnableCondition(req.attr_name)) {
                res.context_label = macro_flow ? "条件判断" : "启用条件";
                // 只替换光标所在的条件，保留左边的表达式和右边的括号。
                for (std::string_view sep : {"且", "或", "(", "（"}) {
                    const auto pos = q.rfind(sep);
                    if (pos != q.npos) {
                        start += pos + sep.size();
                        q.remove_prefix(pos + sep.size());
                    }
                }
                while (!q.empty() && (q.front() == ' ' || q.front() == '\t')) {
                    q.remove_prefix(1);
                    ++start;
                }
                res.replace_start = start;
                const auto tail = req.line_utf8.substr(caret);
                for (std::string_view sep : {"且", "或", "(", "（", ")", "）", " ", "\t"}) {
                    const auto pos = tail.find(sep);
                    if (pos != tail.npos) res.replace_end = std::min(res.replace_end, caret + pos);
                }
                res.query_display = std::string(q);
                const auto add_macro = [&](std::string_view name, std::string_view desc) {
                    if (name.empty()) return;
                    if (macro_flow) opts.emplace_back(name, desc);
                    opts.emplace_back(std::string(name) + "=真", std::string(desc));
                    opts.emplace_back(std::string(name) + "=假", std::string(desc));
                };
                const auto add_scheme = [&](std::string_view list, std::string_view desc) {
                    while (!list.empty()) {
                        const auto comma = list.find(',');
                        add_macro(trim_easy_ws_sv(list.substr(0, comma)), desc);
                        if (comma == list.npos) break;
                        list.remove_prefix(comma + 1);
                    }
                };
                const auto* cc = req.project ? &req.project->compileConditions : nullptr;
                if (cc && cc->ActiveMacros()) add_scheme(*cc->ActiveMacros(), "当前方案的宏");
                for (const auto& macro : eobjparse::sections::BuiltinCompileMacros())
                    if (!cc || !cc->ShadowsBuiltin(macro)) add_macro(macro.name, macro.description);
                if (cc) for (const auto& list : cc->macros)
                    if (&list != cc->ActiveMacros()) add_scheme(list, "其他方案的宏");
            } else if (schema) {
                const auto vk = static_cast<edk::attrs::ValueKind>(schema->value_kind);
                if (vk == edk::attrs::ValueKind::Bool || vk == edk::attrs::ValueKind::None) {
                    res.context_label = schema->name + " (布尔选项)";
                    value_kind_tag = "布尔选项";
                    opts.emplace_back("真", "启用该属性");
                    opts.emplace_back("假", "禁用该属性");
                } else if (vk == edk::attrs::ValueKind::Enum || !schema->enum_options.empty()) {
                    res.context_label = schema->name + " (枚举选项)";
                    value_kind_tag = "枚举选项";
                    std::string_view rem = schema->enum_options;
                    while (!rem.empty()) {
                        const size_t bar = rem.find('|');
                        std::string_view tok = trim_easy_ws_sv((bar == std::string_view::npos) ? rem : rem.substr(0, bar));
                        if (!tok.empty()) {
                            std::string opt_desc = schema->doc;
                            if (schema->name == "边界编码") {
                                const bool is_handler = (req.attr_target == edk::attrs::TargetMask::Handler);
                                if (tok == "UTF-8") opt_desc = "默认跨平台 UTF-8 编码（无转换开销）";
                                else if (tok == "GBK") opt_desc = is_handler
                                    ? "简体中文 GBK 编码（Windows 代码页 936，仅限纯置入代码叶子子程序）"
                                    : "简体中文 GBK 编码（Windows 代码页 936）";
                                else if (tok == "UTF-16") opt_desc = is_handler
                                    ? "Windows 宽字符编码（wchar_t*，仅限纯置入代码叶子子程序）"
                                    : "Windows 宽字符编码（wchar_t* / W 版 API）";
                                else if (tok == "ANSI") opt_desc = is_handler
                                    ? "操作系统默认系统 ANSI 代码页（仅限纯置入代码叶子子程序）"
                                    : "操作系统默认系统 ANSI 代码页";
                            }
                            opts.emplace_back(std::string(tok), std::move(opt_desc));
                        }
                        if (bar == std::string_view::npos) break;
                        rem.remove_prefix(bar + 1);
                    }
                } else if (vk == edk::attrs::ValueKind::Int) {
                    const bool pos = edk::attrs::HasSchemaFlag(schema->flags, edk::attrs::SchemaFlags::Positive);
                    res.context_label = schema->name + (pos ? " (正整数 > 0)" : " (整数)");
                    value_kind_tag = pos ? "正整数" : "整数";
                    if (!schema->default_value.empty()) {
                        opts.emplace_back(schema->default_value,
                                          pos ? "推荐默认值（须填写大于 0 的整数）" : "推荐默认值（须填写十进制整数）");
                    }
                } else if (vk == edk::attrs::ValueKind::RoutePath) {
                    res.context_label = schema->name + " (路由路径)";
                    value_kind_tag = "路由";
                    opts.emplace_back(schema->default_value.empty() ? std::string("/api/example") : schema->default_value,
                                      "以 / 开头且不含空白字符的路径模板");
                } else if (vk == edk::attrs::ValueKind::Range) {
                    res.context_label = schema->name + " (数值范围)";
                    value_kind_tag = "范围";
                    opts.emplace_back(schema->default_value.empty() ? std::string("1..100") : schema->default_value,
                                      "格式：最小值..最大值 或 最小值,最大值（最小值 <= 最大值）");
                } else if (!schema->default_value.empty()) {
                    opts.emplace_back(schema->default_value, "推荐默认值");
                }
            }
            for (const auto& [opt, desc] : opts) {
                SymbolMatchResult m{SymbolMatchKind::Prefix, 650};
                if (!q.empty()) {
                    m = match_symbol_utf8(opt, {}, q, explicit_py, false);
                    if (!m) continue;
                }
                CompletionCandidate c;
                c.label = opt;
                c.insert_text = opt;
                c.detail = desc;
                c.kind_tag = value_kind_tag;
                c.kind = CompletionKind::Keyword;
                c.score = m.score + 50;
                c.match_kind = m.kind;
                push_unique_candidate(res.items, seen, std::move(c));
            }
        }
        std::stable_sort(res.items.begin(), res.items.end(), [](const CompletionCandidate& a, const CompletionCandidate& b) {
            return a.score > b.score;
        });
        if (res.items.size() > req.max_items) res.items.resize(req.max_items);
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

    // 1b. 语句模式下位于字符串字面量或注释内部 -> 抑制自动补全
    if (is_caret_in_string_or_comment(before)) return res;

    // 1c. 光标落在已有标识符中间（右侧紧邻字母/数字/下划线/汉字）且非手动 Ctrl+Space 时不自动弹出
    if (!req.manual_trigger && caret < req.line_utf8.size() &&
        starts_with_ident_char(req.line_utf8.substr(caret))) {
        return res;
    }

    // 2. 语句上下文：定位表达式链起点
    const size_t chain_start = find_expr_chain_start(before);
    const std::string_view chain = before.substr(chain_start);
    if (chain.empty()) {
        if (!req.manual_trigger) return res;
    }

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

    // 2b. `&` 子程序地址补全（支持 `&程序集名::子程序` / `&窗口程序集::子程序` / `&模块名::子程序`）
    if (!chain.empty() && chain.front() == '&') {
        res.replace_start = chain_start;
        res.context_label = "子程序地址";
        std::string_view q = chain.substr(1);
        const CallName sub_call(q);
        const bool qualified = !sub_call.source.empty();
        if (qualified) {
            res.replace_start = chain_start + 1u + sub_call.source.size() + 2u;
            res.context_label = "&" + std::string(sub_call.source) + "::";
            q = sub_call.name;
        }
        bool explicit_py = false;
        if (!q.empty() && (q.front() == ';' || q.front() == ':')) {
            explicit_py = true;
            q.remove_prefix(1);
        }
        res.query_display = qualified ? std::string(q) : ("&" + std::string(q));
        std::unordered_set<std::string> seen;

        auto add_sub_ptr = [&](const std::string& name, std::string detail, std::string ret_type, int32_t bonus) {
            SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
            if (!q.empty()) {
                m = match_symbol_utf8(name, {}, q, explicit_py, false);
                if (!m) return;
            }
            CompletionCandidate c;
            c.label = qualified ? name : ("&" + name);
            c.insert_text = c.label;
            c.detail = std::move(detail);
            c.return_type = std::move(ret_type);
            c.kind_tag = "子程序指针";
            c.kind = CompletionKind::Keyword;
            c.score = m.score + bonus;
            c.match_kind = m.kind;
            push_unique_candidate(res.items, seen, std::move(c));
        };

        const bool windows_on = !req.project || project_windows_enabled(*req.project);
        for (const auto& s : live.subs) {
            if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
            if (s.owner_is_window && !windows_on) continue;
            if (qualified && !ascii_iequal(s.owner_assembly, sub_call.source)) continue;
            add_sub_ptr(s.name, format_live_sub_sig(s), s.return_type, 44);
        }
        if (req.project) {
            for (const auto& h : req.project->program.handlers) {
                const auto* owner = req.project->program.FindAssembly(h.assembly);
                const bool is_class = (owner && owner->IsClass()) ||
                    (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
                if (is_class) continue;
                if (owner && owner->IsWindow() && !windows_on) continue;
                if (qualified) {
                    const eobjparse::sections::ModuleRecord* mod = nullptr;
                    std::string_view mod_name;
                    if (is_imported_module_handler(*req.project, h, owner, &mod_name, &mod)) {
                        const bool match_mod = mod
                            ? module_record_matches_qualifier(*mod, sub_call.source)
                            : (!mod_name.empty() && ascii_iequal(mod_name, sub_call.source));
                        if (!match_mod) continue;
                    } else if (!owner || !ascii_iequal(owner->name, sub_call.source)) {
                        continue;
                    }
                }
                add_sub_ptr(h.name, format_handler_sig(h, req.project, req.sdk),
                            describe_type(req.project, req.sdk, h.resultType), 40);
            }
        }
        finalize_candidates(res.items, req.max_items, q.empty());
        suppress_noop_exact_match(res.items, q, qualified ? std::string_view{} : std::string_view("&"), req.manual_trigger);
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

    // 2d. 常规符号与命令补全（支持前导 '.' 流程指令与 ';' / ':' 显式拼音前缀）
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
    // 数字字面量开头（如 0 / 42 / 0x10）不自动弹出符号补全
    if (!req.manual_trigger && !raw_q.empty() &&
        raw_q.front() >= '0' && raw_q.front() <= '9') {
        return res;
    }

    res.replace_start = tok_start;
    res.query_display = std::string(raw_q);
    res.context_label = explicit_py ? "拼音符号与命令" : "符号与命令";

    std::unordered_set<std::string> seen;
    auto try_add = [&](std::string name, std::string eng, std::string detail, std::string ret_type,
                       std::string kind_tag, CompletionKind kind, bool callable, int32_t bonus,
                       std::string insert_override = {}, std::string label_override = {}) {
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
    };

    auto is_current_assembly_name = [&](std::string_view asm_name) -> bool {
        if (asm_name.empty()) return false;
        if (live.has_active_asm && !live.active_asm_name.empty())
            return ascii_iequal(asm_name, live.active_asm_name);
        if (req.assembly && !req.assembly->name.empty())
            return ascii_iequal(asm_name, req.assembly->name);
        return false;
    };

    auto is_algui_internal_cmd = [&](const SdkCommandMeta& cmd) -> bool {
        return req.project && (cmd.english == "SetText" || cmd.english == "GetText" ||
               cmd.english == "RegisterDesign" || cmd.english == "DestroyDesign") &&
               is_algui_slot(*req.project, cmd.library_slot);
    };

    auto is_global_sdk_cmd_eligible = [&](const SdkCommandMeta& cmd) -> bool {
        if (cmd.hidden || cmd.category == -1) return false;
        if (is_algui_internal_cmd(cmd)) return false;
        if (!sdk_cmd_allowed(req, cmd)) return false;
        if (cmd.library_slot == 0u &&
            (cmd.command_id == 746u || cmd.command_id == 748u ||
             cmd.name == "等待" || cmd.name == "等待全部")) {
            return false;
        }
        return true;
    };

    if (!call.source.empty()) {
        res.context_label = std::string(call.source) + "::";
        const bool windows_on_qual = !req.project || project_windows_enabled(*req.project);
        for (const auto& sub : live.subs) {
            if (!sub.owner_class.empty() || sub.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
            if (sub.owner_is_window && !windows_on_qual) continue;
            if (ascii_iequal(sub.owner_assembly, call.source)) {
                try_add(sub.name, {}, format_live_sub_sig(sub), sub.return_type, "子程序",
                        CompletionKind::Command, true, 40);
            }
        }
        if (req.project) for (const auto& a : req.project->program.assemblies) {
            if (is_imported_module_assembly(*req.project, a)) continue;
            if (a.IsClass() || (a.IsWindow() && !windows_on_qual) || !ascii_iequal(a.name, call.source) ||
                !declaration_enabled(*req.project, a)) continue;
            for (const auto& h : req.project->program.handlers) {
                if (h.assembly != a.id || !declaration_enabled(*req.project, h)) continue;
                try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType), "子程序", CompletionKind::Command, true, 40);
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
                    ? module_record_matches_qualifier(*mod_rec, call.source)
                    : (!mod_name.empty() && ascii_iequal(mod_name, call.source));
                if (!matched_mod) continue;
                if (owner && !declaration_enabled(*req.project, *owner)) continue;
                if (!declaration_enabled(*req.project, h)) continue;
                if (!seen_prefix_mod_cmds.insert(fold_ident_key(h.name)).second) continue;
                try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType), "易模块", CompletionKind::Command, true, 32);
            }
            for (const auto& d : req.project->program.dllCommands) {
                if (!d.IsHidden() || d.name.empty() || !declaration_enabled(*req.project, d)) continue;
                const auto* mod_rec = find_module_record_for_id(*req.project, d.id);
                if (!mod_rec || !module_record_matches_qualifier(*mod_rec, call.source)) continue;
                if (!seen_prefix_mod_cmds.insert(fold_ident_key(d.name)).second) continue;
                std::string det = d.library.empty() ? d.api : (d.library + "!" + d.api);
                try_add(d.name, d.api, std::move(det),
                        describe_type(req.project, req.sdk, d.returnType), "易模块", CompletionKind::Command, true, 32);
            }
        }
        if (req.sdk) {
            auto mod_source_matches = [&](std::string_view src) -> bool {
                if (ascii_iequal(src, call.source)) return true;
                if (req.project) {
                    for (const auto& mod : req.project->moduleRecords.modules) {
                        if (module_record_matches_qualifier(mod, src) &&
                            module_record_matches_qualifier(mod, call.source)) {
                            return true;
                        }
                    }
                }
                return false;
            };
            for (const auto& sub : req.sdk->module_commands()) {
                if (mod_source_matches(sub.source)) {
                    if (!seen_prefix_mod_cmds.insert(fold_ident_key(sub.name)).second) continue;
                    try_add(sub.name, {}, sub.signature, {}, "易模块", CompletionKind::Command, true, 32);
                }
            }
            auto lib_slot_matches = [&](uint16_t slot) -> bool {
                if (req.sdk->matches_library(slot, call.source)) return true;
                if (req.project && slot < req.project->program.libraries.size()) {
                    return matches_library_descriptor_qualifier(slot, req.project->program.libraries[slot], call.source);
                }
                return false;
            };
            for (const auto& cmd : req.sdk->commands()) {
                if (cmd.hidden || cmd.category == -1 || is_algui_internal_cmd(cmd) ||
                    !lib_slot_matches(cmd.library_slot) ||
                    !sdk_cmd_allowed(req, cmd)) continue;
                try_add(cmd.name, cmd.english, format_sdk_cmd_detail(cmd),
                        describe_type(req.project, req.sdk, cmd.return_type), "支持库命令", CompletionKind::Command, true, 30);
            }
        }
        finalize_candidates(res.items, req.max_items, raw_q.empty());
        suppress_noop_exact_match(res.items, raw_q, {}, req.manual_trigger);
        return res;
    }

    // 统一统计全量可调用符号重名表（大小写不敏感，按来源身份去重，不把 live 与 saved 重复计数为 2 个来源）
    struct CallableSourceBucket {
        std::string first_source;
        bool        ambiguous = false;
    };
    std::unordered_map<std::string, CallableSourceBucket> callable_sources;
    auto record_callable_source = [&](std::string_view bare_name, std::string_view source_id) {
        if (bare_name.empty()) return;
        auto& bucket = callable_sources[fold_ident_key(bare_name)];
        if (bucket.ambiguous) return;
        if (bucket.first_source.empty()) {
            bucket.first_source = std::string(source_id);
        } else if (bucket.first_source != source_id) {
            bucket.ambiguous = true;
        }
    };
    auto is_callable_ambiguous = [&](std::string_view bare_name) -> bool {
        if (bare_name.empty()) return false;
        const auto it = callable_sources.find(fold_ident_key(bare_name));
        return it != callable_sources.end() && it->second.ambiguous;
    };

    const bool windows_on = !req.project || project_windows_enabled(*req.project);
    auto live_sub_visible = [&](const LiveSubDecl& s) -> bool {
        if (s.owner_is_window && !windows_on) return false;
        const bool is_cur = s.in_active_assembly || is_current_assembly_name(s.owner_assembly);
        if (s.owner_is_window && !s.is_public && !is_cur) return false;
        return true;
    };
    auto live_sub_owner_name = [&](const LiveSubDecl& s) -> std::string_view {
        if (s.in_active_assembly && live.has_active_asm && !live.active_asm_name.empty())
            return live.active_asm_name;
        return s.owner_assembly;
    };
    auto saved_handler_owner_name = [&](const eobjparse::sections::Handler& h,
                                        const eobjparse::sections::Assembly* owner) -> std::string {
        if (live.has_active_asm && req.assembly && h.assembly == req.assembly->id && !live.active_asm_name.empty())
            return live.active_asm_name;
        if (owner && !owner->name.empty()) return owner->name;
        return {};
    };

    // 统计全部来源：1) 实时子程序/当前类方法/实时动态库；2) 已保存可见子程序/动态库；3) 易模块；4) 可用支持库全局命令
    for (const auto& s : live.subs) {
        if (!live_sub_visible(s)) continue;
        record_callable_source(s.name, "sub:" + fold_ident_key(live_sub_owner_name(s)));
    }
    if (live.active_is_class) {
        const std::string cls_src = "sub:" + fold_ident_key(live.active_asm_name);
        for (const auto& cls : live.classes) {
            if (!ascii_iequal(cls.name, live.active_asm_name)) continue;
            for (const auto& m : cls.methods) {
                if (m.name == "_初始化" || m.name == "_销毁") continue;
                record_callable_source(m.name, cls_src);
            }
        }
    }
    for (const auto& d : live.dll_cmds) {
        record_callable_source(d.name, "dll");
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
            if (is_imported_module_handler(*req.project, h, owner, &mod_name)) {
                if (!mod_name.empty()) {
                    record_callable_source(h.name, "mod:" + fold_ident_key(mod_name));
                }
                continue;
            }
            const std::string owner_nm = saved_handler_owner_name(h, owner);
            const std::string src_id = !owner_nm.empty()
                ? ("sub:" + fold_ident_key(owner_nm))
                : ("sub:#" + std::to_string(h.assembly));
            record_callable_source(h.name, src_id);
        }
        for (const auto& d : req.project->program.dllCommands) {
            if (!declaration_enabled(*req.project, d)) continue;
            if (d.flags & 0x04u) {
                const std::string_view mod_name = find_module_name_for_id(*req.project, d.id);
                if (!mod_name.empty()) {
                    record_callable_source(d.name, "mod:" + fold_ident_key(mod_name));
                }
                continue;
            }
            record_callable_source(d.name, "dll");
        }
    }
    if (req.sdk) {
        for (const auto& sub : req.sdk->module_commands()) {
            record_callable_source(sub.name, "mod:" + fold_ident_key(sub.source));
        }
        for (const auto& cmd : req.sdk->commands()) {
            if (!is_global_sdk_cmd_eligible(cmd)) continue;
            if (cmd.library_slot == 0u && (cmd.command_id == 745u || cmd.name == "异步")) continue;
            if (lookup_krnln_operator_symbol(cmd.library_slot, cmd.command_id, cmd.name)) continue;
            record_callable_source(cmd.name, "sdk:" + std::to_string(cmd.library_slot));
        }
    }

    // 1) 当前子程序的局部变量与参数（实时未保存缓冲优先，未提供时回退已保存 Handler）
    if (live.has_active_sub) {
        for (const auto& v : live.active_locals) {
            try_add(v.name, {}, format_var_detail(v.type_name, v.array_spec, v.remark), {},
                    "局部变量", CompletionKind::LocalVar, false, 68);
        }
        for (const auto& v : live.active_params) {
            try_add(v.name, {}, format_var_detail(v.type_name, v.flags, v.remark), {},
                    "参数", CompletionKind::Param, false, 65);
        }
    } else if (req.handler) {
        for (const auto& v : req.handler->localVariables) {
            try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                    "局部变量", CompletionKind::LocalVar, false, 64);
        }
        for (const auto& v : req.handler->argumentVariables) {
            try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                    "参数", CompletionKind::Param, false, 62);
        }
    }

    // 2) 当前程序集变量与当前窗口组件
    if (live.has_active_asm) {
        for (const auto& v : live.active_asm_vars) {
            try_add(v.name, {}, format_var_detail(v.type_name, v.array_spec, v.remark), {},
                    "程序集变量", CompletionKind::AssemblyVar, false, 56);
        }
    } else if (req.assembly) {
        for (const auto& v : req.assembly->variableList) {
            try_add(v.name, {}, describe_type(req.project, req.sdk, v.type), {},
                    "程序集变量", CompletionKind::AssemblyVar, false, 52);
        }
    }
    if (req.assembly && req.project && req.assembly->owner != 0u) {
        for (const auto& f : visible_forms(*req.project)) {
            if (f.id == req.assembly->owner) {
                for (const auto& u : f.units) {
                    try_add(u.name, {}, describe_type(req.project, req.sdk, u.dataType), {},
                            "窗口组件", CompletionKind::Member, false, 50);
                }
            }
        }
    }

    // 3) 实时全局变量 / 子程序 / 类方法 / DLL 命令
    for (const auto& g : live.globals) {
        try_add(g.name, {}, format_var_detail(g.type_name, g.array_spec, g.remark), {},
                "全局变量", CompletionKind::GlobalVar, false, 48);
    }
    for (const auto& s : live.subs) {
        if (!live_sub_visible(s)) continue;
        const std::string owner_nm(live_sub_owner_name(s));
        const bool is_cur = s.in_active_assembly || is_current_assembly_name(owner_nm);
        std::string det = format_live_sub_sig(s);
        std::string kind_tag = "子程序";
        std::string qualified;
        if (is_callable_ambiguous(s.name)) {
            if (!owner_nm.empty()) kind_tag = "子程序 · " + owner_nm;
            if (s.owner_class.empty() && !owner_nm.empty()) {
                qualified = owner_nm + "::" + s.name;
            }
        }
        try_add(s.name, {}, std::move(det), s.return_type,
                std::move(kind_tag), CompletionKind::Command, true, is_cur ? 42 : 36,
                qualified, qualified);
    }
    if (live.active_is_class) {
        for (const auto& cls : live.classes) {
            if (ascii_iequal(cls.name, live.active_asm_name)) {
                for (const auto& m : cls.methods) {
                    if (m.name == "_初始化" || m.name == "_销毁") continue;
                    try_add(m.name, {}, format_live_sub_sig(m), m.return_type,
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
        try_add(d.name, d.api, std::move(det), d.return_type,
                "动态库", CompletionKind::Command, true, 34);
    }

    // 4) 已保存工程的全局变量、窗体、用户子程序、DLL 命令
    if (req.project) {
        for (const auto& g : req.project->program.globals) {
            if (g.name.empty()) continue;
            if (g.flags & 0x0200u) {
                const std::string_view mod_name = find_module_name_for_id(*req.project, g.id);
                if (mod_name.empty()) continue;
                try_add(g.name, {}, describe_type(req.project, req.sdk, g.type), {},
                        "模块全局变量 · " + std::string(mod_name), CompletionKind::GlobalVar, false, 36);
                continue;
            }
            try_add(g.name, {}, describe_type(req.project, req.sdk, g.type), {},
                    "全局变量", CompletionKind::GlobalVar, false, 44);
        }
        for (const auto& f : visible_forms(*req.project)) {
            const bool page = eobjparse::universal::is_page(f);
            try_add(f.name, {}, page ? "页面对象" : "窗口对象", {}, page ? "页面" : "窗口", CompletionKind::Member, false, 42);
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
            // 导入易模块声明桩（__HIDDEN_TEMP_MOD__ / moduleRecords）统一交由第 6 节按真实模块名归并发射
            if (is_imported_module_handler(*req.project, h, owner)) continue;

            const std::string owner_nm = saved_handler_owner_name(h, owner);
            const bool is_cur = (req.assembly && h.assembly == req.assembly->id) || is_current_assembly_name(owner_nm);
            const int32_t bonus = is_cur ? 40 : 32;
            if (is_class) {
                try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType),
                        "类方法", CompletionKind::Command, true, bonus);
                continue;
            }
            std::string det = format_handler_sig(h, req.project, req.sdk);
            std::string kind_tag = "子程序";
            std::string qualified;
            if (is_callable_ambiguous(h.name)) {
                if (!owner_nm.empty()) kind_tag = "子程序 · " + owner_nm;
                if (!owner_nm.empty()) {
                    qualified = owner_nm + "::" + h.name;
                }
            }
            try_add(h.name, {}, std::move(det),
                    describe_type(req.project, req.sdk, h.resultType),
                    std::move(kind_tag), CompletionKind::Command, true, bonus,
                    qualified, qualified);
        }
        for (const auto& d : req.project->program.dllCommands) {
            if ((d.flags & 0x04u) || !declaration_enabled(*req.project, d)) continue;
            try_add(d.name, d.api, d.library + "!" + d.api,
                    describe_type(req.project, req.sdk, d.returnType),
                    "动态库", CompletionKind::Command, true, 28);
        }
    }

    // 5) 易语言核心流程关键词与逻辑常量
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
    std::unordered_set<std::string_view> emitted_keywords;
    emitted_keywords.reserve(std::size(kKeywords));
    for (const auto& kw : kKeywords) {
        const size_t before_n = res.items.size();
        try_add(kw.name, kw.eng, kw.desc, {}, "流程/关键字", CompletionKind::Keyword, kw.call, 24);
        if (res.items.size() > before_n) {
            emitted_keywords.insert(kw.name);
        }
    }

    // 6) 易模块公开命令（优先带完整参数类型的工程模块声明桩，并补齐 sdk.module_commands() 未覆盖项）与实载支持库命令
    {
        std::unordered_set<std::string> seen_mod_cmds;
        if (req.project) {
            for (const auto& h : req.project->program.handlers) {
                const auto* owner = req.project->program.FindAssembly(h.assembly);
                const bool is_class = (owner && owner->IsClass()) ||
                    (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
                if (is_class) continue;
                std::string_view mod_name;
                if (!is_imported_module_handler(*req.project, h, owner, &mod_name) || mod_name.empty()) continue;
                if (owner && !declaration_enabled(*req.project, *owner)) continue;
                if (!declaration_enabled(*req.project, h)) continue;
                const std::string mod_key = fold_ident_key(mod_name) + '\x1F' + fold_ident_key(h.name);
                if (!seen_mod_cmds.insert(mod_key).second) continue;
                const bool qualify = is_callable_ambiguous(h.name);
                const std::string qualified = qualify ? (std::string(mod_name) + "::" + h.name) : std::string{};
                try_add(h.name, {}, format_handler_sig(h, req.project, req.sdk),
                        describe_type(req.project, req.sdk, h.resultType),
                        "易模块 · " + std::string(mod_name),
                        CompletionKind::Command, true, 28, qualified, qualified);
            }
            for (const auto& d : req.project->program.dllCommands) {
                if (!d.IsHidden() || d.name.empty() || !declaration_enabled(*req.project, d)) continue;
                const std::string_view mod_name = find_module_name_for_id(*req.project, d.id);
                if (mod_name.empty()) continue;
                const std::string mod_key = fold_ident_key(mod_name) + '\x1F' + fold_ident_key(d.name);
                if (!seen_mod_cmds.insert(mod_key).second) continue;
                const bool qualify = is_callable_ambiguous(d.name);
                const std::string qualified = qualify ? (std::string(mod_name) + "::" + d.name) : std::string{};
                std::string det = d.library.empty() ? d.api : (d.library + "!" + d.api);
                try_add(d.name, d.api, std::move(det),
                        describe_type(req.project, req.sdk, d.returnType),
                        "易模块 · " + std::string(mod_name),
                        CompletionKind::Command, true, 28, qualified, qualified);
            }
        }
        if (req.sdk) {
            for (const auto& sub : req.sdk->module_commands()) {
                if (!sub.source.empty()) {
                    const std::string mod_key = fold_ident_key(sub.source) + '\x1F' + fold_ident_key(sub.name);
                    if (!seen_mod_cmds.insert(mod_key).second) continue;
                }
                const bool qualify = is_callable_ambiguous(sub.name) && !sub.source.empty();
                const std::string qualified = qualify ? (sub.source + "::" + sub.name) : std::string{};
                try_add(sub.name, {}, sub.signature, {}, "易模块 · " + sub.source,
                        CompletionKind::Command, true, 28, qualified, qualified);
            }
        }
    }
    if (req.sdk) {
        const auto target_os = request_target_os(req);
        for (const auto& cmd : req.sdk->commands()) {
            if (!is_global_sdk_cmd_eligible(cmd)) continue;
            // 核心库中的流程控制命令若已由上方内置「流程/关键字」条目呈现，不再重复输出。
            if (cmd.library_slot == 0u && emitted_keywords.contains(cmd.name)) {
                continue;
            }
            SymbolMatchResult m{SymbolMatchKind::Prefix, 600};
            if (!raw_q.empty()) {
                m = match_symbol_utf8(cmd.name, cmd.english, raw_q, explicit_py, false);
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
                push_unique_candidate(res.items, seen, std::move(c));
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
                push_unique_candidate(res.items, seen, std::move(c));
                continue;
            }
            CompletionCandidate c;
            c.label = cmd.name;
            c.insert_text = cmd.name;
            c.detail = format_sdk_cmd_detail(cmd);
            c.return_type = describe_type(req.project, req.sdk, cmd.return_type);
            c.kind_tag = cmd.library_slot == 0u ? "核心命令" : "支持库命令";
            if (is_callable_ambiguous(cmd.name) || !req.sdk->find_global_command(cmd.name, target_os)) {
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
            push_unique_candidate(res.items, seen, std::move(c));
        }

        // 7) 经典窗口程序集内补全当前根窗口的方法（如 销毁 / 移动 / 弹出菜单 / 取用户区宽度 等），
        //    便于裸调发现；提交与编译时仍按既定规则产生 W2001/D1011 隐式根窗口调用警告。
        if (req.project && req.assembly && req.assembly->IsWindow() && req.assembly->owner != 0u &&
            req.project->systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp && windows_on) {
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
                        if (emitted_keywords.contains(cmd->name)) continue;
                        if (callable_sources.contains(fold_ident_key(cmd->name))) continue;
                        try_add(cmd->name, cmd->english, format_sdk_cmd_detail(*cmd),
                                describe_type(req.project, req.sdk, cmd->return_type),
                                tag, CompletionKind::Command, true, -2);
                    }
                }
            }
        }
    }

    finalize_candidates(res.items, req.max_items, raw_q.empty());
    suppress_noop_exact_match(res.items, raw_q, {}, req.manual_trigger);
    return res;
}

// 公开入口 1b：resolve_exact_auto_expand（精准匹配自动展开）

ExactAutoExpandResult resolve_exact_auto_expand(const CompletionRequest& req) {
    using namespace completion_detail;

    ExactAutoExpandResult out;
    if (req.line_utf8.empty()) return out;

    const size_t caret = std::min(req.caret_byte, req.line_utf8.size());
    const std::string_view before = req.line_utf8.substr(0, caret);
    const std::string_view suffix = req.line_utf8.substr(caret);

    // 光标右侧紧邻标识符字符（如 `并|发 ()` / `信|息框 ()` / `xx|k`）：不触发自动展开，保留词中回车折行语义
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

    // 显式开启 manual_trigger=true，绕过 suppress_noop_exact_match（如输入完整中文 "信息框" 时仍能命中精准展开）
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

    // 裸名（未显式带 `::`）存在歧义候选时不静默替换成第 1 个，交由下拉列表选择：
    //   - 首项或任一精确候选已带 `::`（表明存在命名空间冲突）时禁止盲目展开；
    //   - 忽略与 top.insert_text 相同的等价候选（如 `and`/`or` 同时命中关键字 `且` 与运算符 `并且`）；
    //   - 当 top 为字面精确匹配（SymbolMatchKind::Exact，如 ASCII 子程序 `log`/`ab`）时，
    //     仅把同样为 Exact（或带 `::`）的候选视为冲突，不被无关中文的拼音命中误伤。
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

    // 单字母 ASCII（如循环/临时变量 i / j / x / z / q）在未显式带 `;` / `:` 拼音前缀时不按拼音/英文自动替换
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
