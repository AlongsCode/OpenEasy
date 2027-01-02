#include "ide_completion_collect_internal.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core::completion_collect {

using namespace completion_detail;

namespace {

void collect_attr_name_completions(const CompletionRequest& req,
                                   std::string_view q,
                                   bool explicit_py,
                                   std::unordered_set<std::string>& seen,
                                   CompletionResult& res) {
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
}

void collect_compile_condition_macro_options(const CompletionRequest& req,
                                             bool macro_flow,
                                             std::vector<std::pair<std::string, std::string>>& opts) {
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
}

void collect_attr_schema_value_options(const CompletionRequest& req,
                                       const SdkAttrSchemaMeta& schema,
                                       std::string& context_label,
                                       std::string& value_kind_tag,
                                       std::vector<std::pair<std::string, std::string>>& opts) {
    const auto vk = static_cast<edk::attrs::ValueKind>(schema.value_kind);
    if (vk == edk::attrs::ValueKind::Bool || vk == edk::attrs::ValueKind::None) {
        context_label = schema.name + " (布尔选项)";
        value_kind_tag = "布尔选项";
        opts.emplace_back("真", "启用该属性");
        opts.emplace_back("假", "禁用该属性");
    } else if (vk == edk::attrs::ValueKind::Enum || !schema.enum_options.empty()) {
        context_label = schema.name + " (枚举选项)";
        value_kind_tag = "枚举选项";
        std::string_view rem = schema.enum_options;
        while (!rem.empty()) {
            const size_t bar = rem.find('|');
            std::string_view tok = trim_easy_ws_sv((bar == std::string_view::npos) ? rem : rem.substr(0, bar));
            if (!tok.empty()) {
                std::string opt_desc = schema.doc;
                if (schema.name == "边界编码") {
                    const bool is_handler = (req.attr_target == edk::attrs::TargetMask::Handler);
                    if (tok == "UTF-8") opt_desc = "默认跨平台 UTF-8 编码（无额外转换）";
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
        const bool pos = edk::attrs::HasSchemaFlag(schema.flags, edk::attrs::SchemaFlags::Positive);
        context_label = schema.name + (pos ? " (正整数 > 0)" : " (整数)");
        value_kind_tag = pos ? "正整数" : "整数";
        if (!schema.default_value.empty()) {
            opts.emplace_back(schema.default_value,
                              pos ? "推荐默认值（须填写大于 0 的整数）" : "推荐默认值（须填写十进制整数）");
        }
    } else if (vk == edk::attrs::ValueKind::RoutePath) {
        context_label = schema.name + " (路由路径)";
        value_kind_tag = "路由";
        opts.emplace_back(schema.default_value.empty() ? std::string("/api/example") : schema.default_value,
                          "以 / 开头且不含空白字符的路径模板");
    } else if (vk == edk::attrs::ValueKind::Range) {
        context_label = schema.name + " (数值范围)";
        value_kind_tag = "范围";
        opts.emplace_back(schema.default_value.empty() ? std::string("1..100") : schema.default_value,
                          "格式：最小值..最大值 或 最小值,最大值（最小值 <= 最大值）");
    } else if (!schema.default_value.empty()) {
        opts.emplace_back(schema.default_value, "推荐默认值");
    }
}

} // namespace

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
            res.replace_start += 1u + dot_pos + dot_len;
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

    // `#前缀::常量` / `#前缀::枚举` 限定补全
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

    for (const auto& c : live.constants) {
        std::string det = c.value;
        if (!c.remark.empty()) {
            if (!det.empty()) det += "  — ";
            det += c.remark;
        }
        try_add(c.name, {}, std::move(det), "工程常量", 64);
    }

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

void collect_attr_completions(const CompletionRequest& req,
                              std::string_view before,
                              size_t caret,
                              bool macro_flow,
                              CompletionResult& res) {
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
        collect_attr_name_completions(req, q, explicit_py, seen, res);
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
            collect_compile_condition_macro_options(req, macro_flow, opts);
        } else if (schema) {
            collect_attr_schema_value_options(req, *schema, res.context_label, value_kind_tag, opts);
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
}

void collect_sub_address_completions(const CompletionRequest& req,
                                     const LiveSymbolIndex& live,
                                     size_t chain_start,
                                     std::string_view chain,
                                     CompletionResult& res) {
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
}

} // namespace easycore_ide::core::completion_collect
