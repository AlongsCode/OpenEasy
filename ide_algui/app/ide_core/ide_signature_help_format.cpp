#include "ide_signature_help_internal.hpp"

#include "edk/abi.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

using namespace completion_detail;

namespace {

std::vector<SignatureParam> build_sdk_cmd_params(const SdkCommandMeta& cmd,
                                                 const eobjparse::Project* proj,
                                                 const SdkMetadataIndex* sdk) {
    std::vector<SignatureParam> out;
    if (!cmd.args.empty()) {
        out.reserve(cmd.args.size());
        for (size_t i = 0; i < cmd.args.size(); ++i) {
            const auto& am = cmd.args[i];
            SignatureParam sp;
            sp.name = !am.name.empty() ? am.name : ("参数" + std::to_string(i + 1));
            sp.remark = am.explain;
            sp.type_name = describe_type(proj, sdk, am.type);
            std::string fl;
            if (edk::abi::HasFlag(am.state, edk::abi::ArgState::ReceiveVar) ||
                edk::abi::HasFlag(am.state, edk::abi::ArgState::ReceiveVarArray) ||
                edk::abi::HasFlag(am.state, edk::abi::ArgState::ReceiveVarOrArray)) {
                fl += "参考";
            }
            if (edk::abi::HasFlag(am.state, edk::abi::ArgState::ReceiveArrayData) ||
                edk::abi::HasFlag(am.state, edk::abi::ArgState::ReceiveVarArray)) {
                if (!fl.empty()) fl += " ";
                fl += "数组";
            }
            if (edk::abi::HasFlag(am.state, edk::abi::ArgState::DefaultValueEmpty) ||
                edk::abi::HasFlag(am.state, edk::abi::ArgState::HasDefaultValue)) {
                sp.optional = true;
                if (!fl.empty()) fl += " ";
                fl += "可空";
            }
            sp.flags = std::move(fl);
            sp.default_literal = format_sdk_default_arg_literal(
                am, proj ? proj->Charset() : eobjparse::text::Charset::Gbk);
            out.push_back(std::move(sp));
        }
    } else if (cmd.arg_count > 0) {
        out.reserve(static_cast<size_t>(cmd.arg_count));
        for (int32_t i = 0; i < cmd.arg_count; ++i) {
            out.push_back(SignatureParam{"参数" + std::to_string(i + 1), {}, {}, {}, false});
        }
    }
    return out;
}

bool is_non_call_keyword_for_norm(std::string_view kw) noexcept {
    if (!kw.empty() && kw.front() == '.') kw.remove_prefix(1);
    else if (kw.starts_with("．")) kw.remove_prefix(3);
    kw = trim_easy_ws_sv(kw);
    return kw == "如果" || kw == "如果真" || kw == "判断" || kw == "判断开始" ||
           kw == "条件判断" || kw == "条件判断开始" ||
           kw == "计次循环首" || kw == "判断循环首" || kw == "循环判断首" || kw == "变量循环首" ||
           kw == "计次循环尾" || kw == "判断循环尾" || kw == "循环判断尾" || kw == "变量循环尾" ||
           kw == "尝试" || kw == "出错" || kw == "尝试结束" ||
           kw == "并发" || kw == "并发结束" ||
           kw == "如果结束" || kw == "判断结束" || kw == "否则" || kw == "默认" ||
           kw == "条件默认" || kw == "条件判断结束" ||
           kw == "且" || kw == "或" || kw == "并且" || kw == "或者" ||
           kw == "异步" || kw == "等待";
}

// 查找语句尾注释起始偏移（跳过字符串字面量），未找到返回 s.size()
size_t find_statement_comment_start(std::string_view s) noexcept {
    QuoteScannerState qs;
    for (size_t i = 0; i < s.size(); ) {
        if (const size_t n = qs.try_consume(s, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        if (s[i] == '\'' || (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') ||
            s.substr(i).starts_with("‘") || s.substr(i).starts_with("’")) {
            return i;
        }
        ++i;
    }
    return s.size();
}

// 从开括号（'(' 或 '（'）处查找配对闭括号位置；未闭合返回 false
bool find_matching_call_rparen(std::string_view s, size_t open_pos, size_t open_len,
                               size_t& out_close_pos, size_t& out_close_len) noexcept {
    QuoteScannerState qs;
    int paren_depth = 1;
    for (size_t i = open_pos + open_len; i < s.size(); ) {
        if (const size_t n = qs.try_consume(s, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        if (s[i] == '(') { ++paren_depth; ++i; continue; }
        if (s.substr(i).starts_with("（")) { ++paren_depth; i += 3; continue; }
        if (s[i] == ')') {
            --paren_depth;
            if (paren_depth == 0) { out_close_pos = i; out_close_len = 1; return true; }
            ++i;
            continue;
        }
        if (s.substr(i).starts_with("）")) {
            --paren_depth;
            if (paren_depth == 0) { out_close_pos = i; out_close_len = 3; return true; }
            i += 3;
            continue;
        }
        ++i;
    }
    return false;
}

// 按顶层逗号（',' 或 '，'）拆分实参列表；全空白返回空向量
std::vector<std::string_view> split_top_level_call_args(std::string_view inner) {
    std::vector<std::string_view> parts;
    if (trim_easy_ws_sv(inner).empty()) return parts;
    QuoteScannerState qs;
    int paren = 0;
    int bracket = 0;
    int brace = 0;
    size_t seg_start = 0;
    for (size_t i = 0; i < inner.size(); ) {
        if (const size_t n = qs.try_consume(inner, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        if (inner[i] == '(') { ++paren; ++i; continue; }
        if (inner.substr(i).starts_with("（")) { ++paren; i += 3; continue; }
        if (inner[i] == ')') { if (paren > 0) --paren; ++i; continue; }
        if (inner.substr(i).starts_with("）")) { if (paren > 0) --paren; i += 3; continue; }
        if (inner[i] == '[') { ++bracket; ++i; continue; }
        if (inner.substr(i).starts_with("［") || inner.substr(i).starts_with("【")) { ++bracket; i += 3; continue; }
        if (inner[i] == ']') { if (bracket > 0) --bracket; ++i; continue; }
        if (inner.substr(i).starts_with("］") || inner.substr(i).starts_with("】")) { if (bracket > 0) --bracket; i += 3; continue; }
        if (inner[i] == '{') { ++brace; ++i; continue; }
        if (inner[i] == '}') { if (brace > 0) --brace; ++i; continue; }
        if (paren == 0 && bracket == 0 && brace == 0) {
            if (inner[i] == ',') {
                parts.push_back(trim_easy_ws_sv(inner.substr(seg_start, i - seg_start)));
                ++i;
                seg_start = i;
                continue;
            }
            if (inner.substr(i).starts_with("，")) {
                parts.push_back(trim_easy_ws_sv(inner.substr(seg_start, i - seg_start)));
                i += 3;
                seg_start = i;
                continue;
            }
        }
        ++i;
    }
    parts.push_back(trim_easy_ws_sv(inner.substr(seg_start)));
    return parts;
}

std::string normalize_expr_calls_impl(const CompletionRequest& req,
                                      const LiveSymbolIndex& live,
                                      std::string_view expr,
                                      bool pad_missing_trailing_slots,
                                      bool& any_changed) {
    std::string out;
    out.reserve(expr.size() + 16u);
    QuoteScannerState qs;

    for (size_t i = 0; i < expr.size(); ) {
        if (const size_t n = qs.try_consume(expr, i); n > 0) {
            out.append(expr.data() + i, n);
            i += n;
            continue;
        }
        if (qs.in_string()) {
            out.push_back(expr[i]);
            ++i;
            continue;
        }

        size_t open_len = 0;
        if (expr[i] == '(') open_len = 1;
        else if (expr.substr(i).starts_with("（")) open_len = 3;

        if (open_len == 0) {
            out.push_back(expr[i]);
            ++i;
            continue;
        }

        size_t close_pos = 0, close_len = 0;
        if (!find_matching_call_rparen(expr, i, open_len, close_pos, close_len)) {
            // 未闭合括号：保留剩余草稿
            out.append(expr.data() + i, expr.size() - i);
            break;
        }

        const std::string_view inner = expr.substr(i + open_len, close_pos - (i + open_len));
        const std::string_view pre = trim_easy_ws_sv(out);
        std::string_view callee_expr;
        if (!pre.empty()) {
            const size_t chain_start = find_expr_chain_start(pre);
            callee_expr = trim_easy_ws_sv(pre.substr(chain_start));
        }

        SignatureHelpResult sig;
        const bool check_sdk_call = !callee_expr.empty() && !is_non_call_keyword_for_norm(callee_expr) &&
            resolve_callee_signature_impl(req, live, callee_expr, sig) &&
            sig.active && sig.is_sdk && !sig.params.empty() &&
            !(sig.syntax_key >= 1u && sig.syntax_key <= 11u);

        if (check_sdk_call) {
            const auto raw_args = split_top_level_call_args(inner);
            const size_t total_slots = pad_missing_trailing_slots
                ? std::max(raw_args.size(), sig.params.size())
                : raw_args.size();

            bool call_modified = false;
            if (total_slots > raw_args.size()) {
                // 单参数且无默认值时（如 返回 () / 到文本 ()），空括号与 1 空槽等价，不产生逗号变化
                const bool trivial_single_empty =
                    (raw_args.empty() && total_slots == 1u && sig.params[0].default_literal.empty());
                if (!trivial_single_empty) call_modified = true;
            }

            std::vector<std::string> norm_slots;
            norm_slots.reserve(total_slots);
            for (size_t k = 0; k < total_slots; ++k) {
                if (k < raw_args.size() && !raw_args[k].empty()) {
                    bool arg_changed = false;
                    std::string na = normalize_expr_calls_impl(
                        req, live, raw_args[k], pad_missing_trailing_slots, arg_changed);
                    if (arg_changed) call_modified = true;
                    norm_slots.push_back(std::move(na));
                } else if (k < sig.params.size() && !sig.params[k].default_literal.empty()) {
                    call_modified = true;
                    norm_slots.push_back(sig.params[k].default_literal);
                } else {
                    norm_slots.emplace_back();
                }
            }

            if (call_modified) {
                any_changed = true;
                while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
                if (!out.empty()) out.push_back(' ');
                out.push_back('(');
                for (size_t k = 0; k < norm_slots.size(); ++k) {
                    if (k > 0u) out += ", ";
                    out += norm_slots[k];
                }
                out.push_back(')');
            } else {
                out.append(expr.data() + i, open_len);
                out.append(inner.data(), inner.size());
                out.append(expr.data() + close_pos, close_len);
            }
        } else {
            bool inner_changed = false;
            const std::string norm_inner = normalize_expr_calls_impl(
                req, live, inner, pad_missing_trailing_slots, inner_changed);
            if (inner_changed) {
                any_changed = true;
                out.append(expr.data() + i, open_len);
                out += norm_inner;
                out.append(expr.data() + close_pos, close_len);
            } else {
                out.append(expr.data() + i, (close_pos + close_len) - i);
            }
        }
        i = close_pos + close_len;
    }
    return out;
}

} // namespace

namespace signature_help_detail {

void fill_sig_from_live_sub(const LiveSubDecl& s, std::string kind_tag, SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = s.name;
    out.return_type = s.return_type;
    out.kind_tag = std::move(kind_tag);
    out.explain = s.remark;
    out.attrs = s.attrs;
    out.params.clear();
    for (const auto& p : s.params) {
        SignatureParam sp;
        sp.name = p.name;
        sp.type_name = p.type_name;
        sp.flags = p.flags;
        sp.remark = p.remark;
        sp.optional = (p.flags.find("可空") != std::string::npos);
        sp.attrs = p.attrs;
        if (!sp.attrs.empty()) {
            sp.attr_name = sp.attrs[0].first;
            sp.attr_value = sp.attrs[0].second;
        }
        out.params.push_back(std::move(sp));
    }
}

void fill_sig_from_live_dll(const LiveDllDecl& d, SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = d.name;
    out.return_type = d.return_type;
    out.english = d.api;
    out.attrs = d.attrs;
    out.kind_tag = "动态库";
    for (const auto& p : d.params) {
        std::string fl = p.flags;
        if (!p.array_spec.empty() && fl.find(p.array_spec) == std::string::npos) {
            if (!fl.empty()) fl += " ";
            fl += p.array_spec;
        }
        const bool opt = (fl.find("可空") != std::string::npos);
        out.params.push_back(SignatureParam{p.name, p.type_name, std::move(fl), p.remark, opt});
        out.params.back().attrs = p.attrs;
    }
}

void fill_sig_from_handler(const eobjparse::sections::Handler& h,
                           const eobjparse::Project* proj,
                           const SdkMetadataIndex* sdk,
                           std::string kind_tag,
                           SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = h.name;
    out.return_type = describe_type(proj, sdk, h.resultType);
    out.kind_tag = std::move(kind_tag);
    out.params.clear();
    for (const auto& a : h.argumentVariables) {
        SignatureParam sp;
        sp.name = a.name;
        sp.type_name = describe_type(proj, sdk, a.type);
        std::string fl;
        if (a.flags & 0x0002u) fl += "参考";
        if (a.flags & 0x0004u) {
            sp.optional = true;
            if (!fl.empty()) fl += " ";
            fl += "可空";
        }
        if (a.flags & 0x0008u) {
            if (!fl.empty()) fl += " ";
            fl += "数组";
        }
        sp.flags = std::move(fl);
        sp.remark = a.remark;
        if (proj) {
            for (const auto* ea : proj->extendedAttributes.FindForTarget(a.id, h.id)) {
                if (!ea) continue;
                if (!ea->name.empty() || !ea->value.empty()) {
                    sp.attrs.emplace_back(ea->name, ea->value);
                }
            }
        }
        if (!sp.attrs.empty()) {
            sp.attr_name = sp.attrs[0].first;
            sp.attr_value = sp.attrs[0].second;
        }
        out.params.push_back(std::move(sp));
    }
}

void fill_sig_from_saved_dll(const eobjparse::sections::DllCommand& d,
                             const eobjparse::sections::ModuleRecord* mod_rec,
                             const eobjparse::Project* proj,
                             const SdkMetadataIndex* sdk,
                             std::string_view callee_expr,
                             bool is_qualified,
                             SignatureHelpResult& out) {
    const std::string mod_disp = mod_rec
        ? (!mod_rec->name.empty()
               ? mod_rec->name
               : std::string(module_path_stem(mod_rec->path)))
        : std::string{};
    out.active = true;
    out.callee_name = is_qualified ? std::string(callee_expr) : d.name;
    out.return_type = describe_type(proj, sdk, d.returnType);
    out.english = d.api;
    out.kind_tag = !mod_disp.empty() ? "易模块" : "动态库";
    if (!mod_disp.empty()) out.library_name = mod_disp;
    for (const auto& p : d.parameterList) {
        std::string fl;
        if (p.flags & 0x0002u) fl += "传址";
        if (p.flags & 0x0008u) { if (!fl.empty()) fl += " "; fl += "数组"; }
        out.params.push_back(SignatureParam{
            p.name, describe_type(proj, sdk, p.type), std::move(fl), p.remark, false
        });
    }
}

void fill_sig_from_sdk_module_cmd(const ModuleCommand& cmd,
                                  std::string_view callee_expr,
                                  bool is_qualified,
                                  SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = is_qualified
        ? std::string(callee_expr)
        : (cmd.source + "::" + cmd.name);
    out.kind_tag = "易模块";
    out.library_name = cmd.source;
    out.explain = cmd.signature + " " + cmd.remark;
}

void fill_sig_from_sdk_cmd(const SdkCommandMeta& cmd,
                           const eobjparse::Project* proj,
                           const SdkMetadataIndex* sdk,
                           std::string kind_tag,
                           SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = cmd.name;
    out.english = cmd.english;
    out.explain = cmd.explain;
    out.library_name = resolve_sdk_lib_display_name(sdk, cmd.library_slot);
    out.category_name = resolve_sdk_category_name(sdk, cmd.library_slot, cmd.category);
    out.return_type = describe_type(proj, sdk, cmd.return_type);
    out.kind_tag = std::move(kind_tag);
    out.variadic = edk::abi::HasFlag(cmd.state, edk::abi::CommandState::AllowAppendNewArg);
    out.is_sdk = true;
    out.syntax_key = cmd.syntax_key;
    out.params = build_sdk_cmd_params(cmd, proj, sdk);
}

void fill_sig_synthetic_cond_switch(SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = "条件判断";
    out.english = "condswitch";
    out.kind_tag = "条件编译";
    out.params.push_back(SignatureParam{"启用条件", "宏表达式", {}, "例如 Windows 且 x64，只编译首个命中分支", false});
}

void fill_sig_synthetic_switch(SignatureHelpResult& out) {
    out.active = true;
    out.callee_name = "判断开始";
    out.english = "switch";
    out.kind_tag = "流程/关键字";
    out.params.push_back(SignatureParam{"条件", "逻辑型", {}, "多路分支首条件", false});
}

} // namespace signature_help_detail

StatementNormalizeResult normalize_statement_call_args(
    const CompletionRequest& req,
    std::string_view stmt_utf8,
    bool pad_missing_trailing_slots) {
    StatementNormalizeResult res;
    res.text.assign(stmt_utf8);
    if (!req.sdk || stmt_utf8.empty()) return res;
    if (stmt_utf8.find('(') == std::string_view::npos &&
        stmt_utf8.find("（") == std::string_view::npos) {
        return res;
    }

    const size_t cmt_pos = find_statement_comment_start(stmt_utf8);
    std::string_view code_part = stmt_utf8.substr(0, cmt_pos);
    std::string_view cmt_part = stmt_utf8.substr(cmt_pos);
    // 把注释前空白并入 cmt_part，避免归一化改写尾部括号时破坏注释对齐空格
    size_t code_end = code_part.size();
    while (code_end > 0 && (code_part[code_end - 1] == ' ' || code_part[code_end - 1] == '\t')) {
        --code_end;
    }
    cmt_part = stmt_utf8.substr(code_end);
    code_part = stmt_utf8.substr(0, code_end);
    if (trim_easy_ws_sv(code_part).empty()) return res;

    const LiveSymbolIndex live = build_live_index(req);
    bool changed = false;
    std::string norm_code = normalize_expr_calls_impl(
        req, live, code_part, pad_missing_trailing_slots, changed);
    if (!changed) return res;

    res.changed = true;
    res.text = std::move(norm_code);
    res.text.append(cmt_part.data(), cmt_part.size());
    return res;
}

} // namespace easycore_ide::core
