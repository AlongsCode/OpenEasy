#include "ide_smart_var_internal.hpp"
#include "ide_text_utils.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace {

using namespace smart_var_detail;

void split_prefix_list(std::string_view raw, std::vector<std::string>& out) {
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t next = raw.size();
        size_t sep_len = 1;
        for (size_t i = pos; i < raw.size(); ++i) {
            if (raw[i] == ',' || raw[i] == ';') {
                next = i;
                sep_len = 1;
                break;
            }
            if (i + 3 <= raw.size()) {
                const std::string_view tri = raw.substr(i, 3);
                if (tri == "，" || tri == "；") {
                    next = i;
                    sep_len = 3;
                    break;
                }
            }
        }
        const std::string_view tok = trim_easy_ws_sv(raw.substr(pos, next - pos));
        if (!tok.empty()) out.emplace_back(tok);
        pos = (next < raw.size()) ? (next + sep_len) : raw.size();
    }
}

void apply_prefix_scope_routing(const IdeGeneralSettings* settings, SmartVarCandidate& cand) {
    const bool enabled = (settings == nullptr) ? true : settings->smart_var_prefix_routing;
    if (!enabled) {
        cand.default_scope = SmartVarScope::Local;
        cand.matched_prefix.clear();
        return;
    }
    const std::string_view global_raw = (settings != nullptr)
        ? std::string_view(settings->smart_var_global_prefixes)
        : std::string_view("全_,g_");
    const std::string_view asm_raw = (settings != nullptr)
        ? std::string_view(settings->smart_var_asm_prefixes)
        : std::string_view("集_,程序集_,m_,c_");

    std::vector<std::string> global_pfxs;
    std::vector<std::string> asm_pfxs;
    split_prefix_list(global_raw, global_pfxs);
    split_prefix_list(asm_raw, asm_pfxs);

    SmartVarScope best_scope = SmartVarScope::Local;
    std::string best_pfx;

    auto try_list = [&](const std::vector<std::string>& list, SmartVarScope scope) {
        for (const auto& pfx : list) {
            if (pfx.empty() || cand.name.size() <= pfx.size()) continue;
            if (cand.name.starts_with(pfx) && pfx.size() > best_pfx.size()) {
                best_pfx = pfx;
                best_scope = scope;
            }
        }
    };
    try_list(global_pfxs, SmartVarScope::Global);
    try_list(asm_pfxs, SmartVarScope::Assembly);

    cand.default_scope = best_scope;
    cand.matched_prefix = std::move(best_pfx);
}

class SmartVarAnalyzer {
public:
    SmartVarAnalyzer(const SmartVarContext& ctx, const IdeGeneralSettings* settings)
        : ctx_(ctx), settings_(settings) {}

    std::vector<SmartVarCandidate> run(const Expr* root) {
        if (root) {
            walk(root, {}, false);
        }
        for (auto& c : results_) {
            if (is_non_concrete_type_name(c.inferred_type)) {
                c.inferred_type = "整数型";
                c.has_inference = false;
                c.reason.clear();
            }
            apply_prefix_scope_routing(settings_, c);
        }
        return std::move(results_);
    }

private:
    const SmartVarContext&                  ctx_;
    const IdeGeneralSettings*               settings_ = nullptr;
    std::vector<SmartVarCandidate>          results_;
    std::unordered_map<std::string, size_t> index_by_name_;

    bool is_undefined_ident(std::string_view name) const {
        if (name.empty() || is_epl_keyword(name)) return false;
        return !ctx_.is_defined(name);
    }

    SmartVarCandidate& ensure_candidate(const std::string& name) {
        if (auto it = index_by_name_.find(name); it != index_by_name_.end()) {
            return results_[it->second];
        }
        SmartVarCandidate c;
        c.name = name;
        c.inferred_type = "整数型";
        c.inferred_array = false;
        c.has_inference = false;
        const size_t idx = results_.size();
        results_.push_back(std::move(c));
        index_by_name_[name] = idx;
        return results_[idx];
    }

    void record_undefined(const std::string& name, const InferredType& hint, bool force_array) {
        if (!is_undefined_ident(name)) return;
        auto& c = ensure_candidate(name);
        if (force_array || hint.is_array) {
            c.inferred_array = true;
        }
        if (!c.has_inference && hint.valid()) {
            c.inferred_type = hint.type_name;
            c.has_inference = true;
            c.reason = hint.reason;
        }
    }

    static bool is_compare_op(std::string_view op) noexcept {
        return op == "＝" || op == "=" || op == "==" ||
               op == "≠" || op == "!=" || op == "<>" ||
               op == "＞" || op == ">" || op == "＜" || op == "<" ||
               op == "≥" || op == ">=" || op == "≤" || op == "<=" ||
               op == "≈" || op == "?=";
    }

    static bool is_plus_op(std::string_view op) noexcept {
        return op == "＋" || op == "+";
    }

    static bool is_arith_op(std::string_view op) noexcept {
        return op == "－" || op == "-" || op == "×" || op == "*" ||
               op == "÷" || op == "/" || op == "＼" || op == "\\" ||
               op == "％" || op == "%";
    }

    static bool is_logic_op(std::string_view op) noexcept {
        return op == "且" || op == "或" || op == "&&" || op == "||";
    }

    static bool extract_var_target(const Expr* e, std::string& out_name, bool& out_indexed) {
        if (!e) return false;
        if (e->kind == ExprKind::Ident) {
            out_name = e->text;
            out_indexed = false;
            return true;
        }
        if (e->kind == ExprKind::Index && e->left && e->left->kind == ExprKind::Ident) {
            out_name = e->left->text;
            out_indexed = true;
            return true;
        }
        return false;
    }

    InferredType eval_type(const Expr* e) const {
        InferredType out;
        if (!e) return out;
        switch (e->kind) {
            case ExprKind::StringLit:
                out.type_name = "文本型";
                return out;
            case ExprKind::IntLit:
                out.type_name = "整数型";
                return out;
            case ExprKind::FloatLit:
                out.type_name = "双精度小数型";
                return out;
            case ExprKind::BoolLit:
                out.type_name = "逻辑型";
                return out;
            case ExprKind::DateTimeLit:
                out.type_name = "日期时间型";
                return out;
            case ExprKind::BinLit:
                out.type_name = "字节集";
                return out;
            case ExprKind::SubPtrRef:
                out.type_name = "子程序指针";
                return out;
            case ExprKind::ConstRef:
                out.type_name = ctx_.lookup_const_type(e->text);
                return out;
            case ExprKind::Ident: {
                if (auto vit = ctx_.vars.find(e->text); vit != ctx_.vars.end()) {
                    out.type_name = vit->second.type_name;
                    out.type_id = vit->second.type_id;
                    out.is_array = vit->second.is_array;
                    return out;
                }
                if (auto cit = index_by_name_.find(e->text); cit != index_by_name_.end()) {
                    const auto& prev = results_[cit->second];
                    if (prev.has_inference) {
                        out.type_name = prev.inferred_type;
                        out.type_id = ctx_.resolve_type_id_by_name(prev.inferred_type);
                        out.is_array = prev.inferred_array;
                    }
                }
                return out;
            }
            case ExprKind::Index: {
                InferredType base = eval_type(e->left.get());
                base.is_array = false;
                return base;
            }
            case ExprKind::Member: {
                InferredType base = eval_type(e->left.get());
                return ctx_.lookup_member_type(base, e->text);
            }
            case ExprKind::Call: {
                if (!e->left) return out;
                CallableSig sig;
                if (e->left->kind == ExprKind::Ident) {
                    if (ctx_.lookup_callable(e->left->text, sig)) {
                        out.type_name = sig.return_type;
                        out.type_id = sig.return_type_id;
                        out.is_array = sig.return_array;
                    }
                } else if (e->left->kind == ExprKind::Member) {
                    const InferredType owner = eval_type(e->left->left.get());
                    if (ctx_.lookup_method(owner, e->left->text, sig)) {
                        out.type_name = sig.return_type;
                        out.type_id = sig.return_type_id;
                        out.is_array = sig.return_array;
                    }
                }
                return out;
            }
            case ExprKind::Unary: {
                if (e->text == "非") {
                    out.type_name = "逻辑型";
                    return out;
                }
                return eval_type(e->left.get());
            }
            case ExprKind::Binary: {
                if (is_compare_op(e->text) || is_logic_op(e->text)) {
                    out.type_name = "逻辑型";
                    return out;
                }
                if (is_plus_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    if (lt.valid()) return lt;
                    return eval_type(e->right.get());
                }
                if (is_arith_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    InferredType rt = eval_type(e->right.get());
                    if (e->text == "/" || e->text == "÷" ||
                        lt.type_name == "双精度小数型" || rt.type_name == "双精度小数型" ||
                        lt.type_name == "小数型" || rt.type_name == "小数型") {
                        out.type_name = "双精度小数型";
                    } else if (lt.valid()) {
                        return lt;
                    } else if (rt.valid()) {
                        return rt;
                    } else {
                        out.type_name = "整数型";
                    }
                    return out;
                }
                return out;
            }
            default:
                return out;
        }
    }

    static void flatten_plus(const Expr* e, std::vector<const Expr*>& terms) {
        if (!e) return;
        if (e->kind == ExprKind::Binary && is_plus_op(e->text)) {
            flatten_plus(e->left.get(), terms);
            flatten_plus(e->right.get(), terms);
        } else {
            terms.push_back(e);
        }
    }

    void walk(const Expr* e, const InferredType& expected, bool expected_is_index_base) {
        if (!e) return;
        switch (e->kind) {
            case ExprKind::Empty:
            case ExprKind::StringLit:
            case ExprKind::IntLit:
            case ExprKind::FloatLit:
            case ExprKind::BoolLit:
            case ExprKind::DateTimeLit:
            case ExprKind::ConstRef:
            case ExprKind::SubPtrRef:
                return;

            case ExprKind::BinLit: {
                InferredType byte_hint;
                byte_hint.type_name = "字节型";
                byte_hint.reason = "由字节集字面量推导";
                for (const auto& elem : e->args) {
                    walk(elem.get(), byte_hint, false);
                }
                return;
            }

            case ExprKind::Ident: {
                record_undefined(e->text, expected, expected_is_index_base);
                return;
            }

            case ExprKind::Member: {
                walk(e->left.get(), {}, false);
                return;
            }

            case ExprKind::Index: {
                InferredType elem_hint = expected;
                elem_hint.is_array = true;
                walk(e->left.get(), elem_hint, true);
                InferredType idx_hint;
                idx_hint.type_name = "整数型";
                idx_hint.reason = "由数组下标推导";
                for (const auto& sub : e->args) {
                    walk(sub.get(), idx_hint, false);
                }
                return;
            }

            case ExprKind::Unary: {
                if (e->text == "非") {
                    InferredType lh;
                    lh.type_name = "逻辑型";
                    lh.reason = "由逻辑运算推导";
                    walk(e->left.get(), lh, false);
                } else {
                    walk(e->left.get(), expected, false);
                }
                return;
            }

            case ExprKind::Assign: {
                std::string lhs_var, rhs_var;
                bool lhs_indexed = false, rhs_indexed = false;
                const bool lhs_is_var = extract_var_target(e->left.get(), lhs_var, lhs_indexed) &&
                                        is_undefined_ident(lhs_var);
                const bool rhs_is_var = extract_var_target(e->right.get(), rhs_var, rhs_indexed) &&
                                        is_undefined_ident(rhs_var);

                InferredType rhs_type = eval_type(e->right.get());
                InferredType lhs_type = eval_type(e->left.get());

                if (lhs_is_var) {
                    InferredType hint = rhs_type;
                    if (lhs_indexed) hint.is_array = true;
                    if (hint.valid()) hint.reason = "由赋值右值推导";
                    walk(e->left.get(), hint, lhs_indexed);
                } else {
                    walk(e->left.get(), {}, false);
                }

                if (rhs_is_var) {
                    InferredType hint = lhs_type;
                    if (rhs_indexed) hint.is_array = true;
                    if (hint.valid()) hint.reason = "由赋值左值推导";
                    walk(e->right.get(), hint, rhs_indexed);
                } else {
                    InferredType rhs_expected = lhs_type;
                    if (rhs_expected.valid()) rhs_expected.reason = "由赋值左值推导";
                    walk(e->right.get(), rhs_expected, false);
                }
                return;
            }

            case ExprKind::Binary: {
                if (is_compare_op(e->text)) {
                    InferredType rt = eval_type(e->right.get());
                    InferredType lt = eval_type(e->left.get());
                    if (rt.valid()) rt.reason = "由比较运算推导";
                    if (lt.valid()) lt.reason = "由比较运算推导";
                    walk(e->left.get(), rt, false);
                    walk(e->right.get(), lt, false);
                    return;
                }
                if (is_logic_op(e->text)) {
                    InferredType lh;
                    lh.type_name = "逻辑型";
                    lh.reason = "由逻辑运算推导";
                    walk(e->left.get(), lh, false);
                    walk(e->right.get(), lh, false);
                    return;
                }
                if (is_plus_op(e->text)) {
                    std::vector<const Expr*> terms;
                    flatten_plus(e, terms);
                    std::vector<InferredType> term_types(terms.size());
                    for (size_t i = 0; i < terms.size(); ++i) {
                        term_types[i] = eval_type(terms[i]);
                    }
                    for (size_t i = 0; i < terms.size(); ++i) {
                        InferredType hint;
                        for (size_t j = 0; j < terms.size(); ++j) {
                            if (i != j && term_types[j].valid()) {
                                hint = term_types[j];
                                hint.is_array = false;
                                hint.reason = "由加法运算推导";
                                break;
                            }
                        }
                        if (!hint.valid() && expected.valid()) {
                            hint = expected;
                        }
                        walk(terms[i], hint, false);
                    }
                    return;
                }
                if (is_arith_op(e->text)) {
                    InferredType lt = eval_type(e->left.get());
                    InferredType rt = eval_type(e->right.get());
                    const bool is_float_op = (e->text == "/" || e->text == "÷" ||
                                              lt.type_name == "双精度小数型" || rt.type_name == "双精度小数型" ||
                                              lt.type_name == "小数型" || rt.type_name == "小数型");
                    InferredType ah;
                    ah.type_name = is_float_op ? "双精度小数型" : "整数型";
                    ah.reason = "由算术运算推导";
                    walk(e->left.get(), rt.valid() ? rt : ah, false);
                    walk(e->right.get(), lt.valid() ? lt : ah, false);
                    return;
                }
                walk(e->left.get(), {}, false);
                walk(e->right.get(), {}, false);
                return;
            }

            case ExprKind::Call: {
                if (!e->left) return;

                if (e->left->kind == ExprKind::Member) {
                    walk(e->left->left.get(), {}, false);
                }

                if (e->left->kind == ExprKind::Ident && e->left->text == "返回") {
                    InferredType ret_hint;
                    if (!is_non_concrete_type_name(ctx_.enclosing_sub_return_type)) {
                        ret_hint.type_name = ctx_.enclosing_sub_return_type;
                        ret_hint.reason = "由子程序返回值推导";
                    }
                    for (size_t k = 0; k < e->args.size(); ++k) {
                        walk(e->args[k].get(), k == 0 ? ret_hint : InferredType{}, false);
                    }
                    return;
                }

                if (e->left->kind == ExprKind::Ident) {
                    const std::string_view fn = e->left->text;
                    if (fn == "如果" || fn == "如果真" || fn == "判断" ||
                        fn == "判断循环首" || fn == "循环判断首" || fn == "循环判断尾") {
                        InferredType cond_hint;
                        cond_hint.type_name = "逻辑型";
                        cond_hint.reason = "由条件表达式推导";
                        for (size_t k = 0; k < e->args.size(); ++k) {
                            walk(e->args[k].get(), k == 0 ? cond_hint : InferredType{}, false);
                        }
                        return;
                    }
                    if (fn == "计次循环首" || fn == "变量循环首") {
                        InferredType int_hint;
                        int_hint.type_name = "整数型";
                        int_hint.reason = "由「" + std::string(fn) + "」参数推导";
                        for (const auto& arg : e->args) {
                            walk(arg.get(), int_hint, false);
                        }
                        return;
                    }
                }

                CallableSig sig;
                bool has_sig = false;
                if (e->left->kind == ExprKind::Ident) {
                    has_sig = ctx_.lookup_callable(e->left->text, sig);
                } else if (e->left->kind == ExprKind::Member) {
                    const InferredType owner = eval_type(e->left->left.get());
                    has_sig = ctx_.lookup_method(owner, e->left->text, sig);
                }

                for (size_t k = 0; k < e->args.size(); ++k) {
                    InferredType arg_hint;
                    if (has_sig && !sig.params.empty()) {
                        size_t pidx = k;
                        if (pidx >= sig.params.size()) {
                            pidx = sig.variadic ? (sig.params.size() - 1) : std::string::npos;
                        }
                        if (pidx < sig.params.size()) {
                            const auto& ps = sig.params[pidx];
                            arg_hint.type_name = ps.type_name;
                            arg_hint.type_id = ps.type_id;
                            arg_hint.is_array = ps.is_array;

                            if (!arg_hint.valid() && k == 0 && e->left->kind == ExprKind::Ident &&
                                e->left->text == "信息框") {
                                arg_hint.type_name = "文本型";
                            }

                            if (arg_hint.is_array && !arg_hint.valid() && k == 0 && e->left->kind == ExprKind::Ident) {
                                size_t elem_arg = std::string::npos;
                                if (e->left->text == "加入成员" && e->args.size() >= 2) elem_arg = 1;
                                else if (e->left->text == "插入成员" && e->args.size() >= 3) elem_arg = 2;
                                if (elem_arg < e->args.size()) {
                                    const InferredType et = eval_type(e->args[elem_arg].get());
                                    if (et.valid()) {
                                        arg_hint.type_name = et.type_name;
                                        arg_hint.type_id = et.type_id;
                                    }
                                }
                            }

                            if (arg_hint.valid() || arg_hint.is_array) {
                                arg_hint.reason = "由「" + sig.display_name + "」第 " +
                                                  std::to_string(k + 1) + " 个参数推导";
                            }
                        }
                    }
                    walk(e->args[k].get(), arg_hint, false);
                }
                return;
            }
        }
    }
};

} // namespace

std::vector<SmartVarCandidate> analyze_undefined_variables(const SmartVarRequest& req) {
    const std::string_view stmt = trim_easy_ws_sv(req.statement_utf8);
    if (stmt.empty()) return {};
    if (stmt.front() == '.' || stmt.front() == '\'' || stmt.starts_with("//") ||
        stmt.starts_with("‘") || stmt.starts_with("’")) {
        return {};
    }

    const auto tokens = lex_smart_var_statement(stmt);
    if (tokens.size() <= 1u) return {};

    auto ast = parse_smart_var_statement(tokens);
    if (!ast) return {};

    const auto ctx = build_smart_var_context(req);
    SmartVarAnalyzer analyzer(ctx, req.settings);
    return analyzer.run(ast.get());
}

} // namespace easycore_ide::core
