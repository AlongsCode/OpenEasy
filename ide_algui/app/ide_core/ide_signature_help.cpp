#include "ide_completion.hpp"
#include "ide_completion_internal.hpp"
#include "ide_window_types.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>
#include <cstdio>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

using namespace completion_detail;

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

namespace completion_detail {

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

    std::string norm_callee_buf;
    if (callee_expr.find("：") != std::string_view::npos) {
        norm_callee_buf.reserve(callee_expr.size());
        for (size_t i = 0; i < callee_expr.size(); ) {
            if (callee_expr.substr(i).starts_with("：：")) {
                norm_callee_buf += "::";
                i += 6u;
            } else if (callee_expr.substr(i).starts_with("：:")) {
                norm_callee_buf += "::";
                i += 4u;
            } else if (callee_expr.substr(i).starts_with(":：")) {
                norm_callee_buf += "::";
                i += 4u;
            } else {
                norm_callee_buf.push_back(callee_expr[i++]);
            }
        }
        callee_expr = norm_callee_buf;
    }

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

    // 3b) 直接调用：实时子程序 -> 实时 DLL -> 已保存子程序 -> 已保存 DLL -> 流程关键字 -> SDK 命令
    const CallName key(callee_expr);
    const bool windows_on = !req.project || project_windows_enabled(*req.project);
    for (const auto& s : live.subs) {
        if (!s.owner_class.empty() || s.owner_assembly == "__HIDDEN_TEMP_MOD__") continue;
        if (s.owner_is_window && !windows_on) continue;
        const bool is_cur_live = s.in_active_assembly ||
            (!s.owner_assembly.empty() && req.assembly && ascii_iequal(s.owner_assembly, req.assembly->name)) ||
            (!s.owner_assembly.empty() && !live.active_asm_name.empty() && ascii_iequal(s.owner_assembly, live.active_asm_name));
        if (key.source.empty() && s.owner_is_window && !s.is_public && !is_cur_live) continue;
        if (ascii_iequal(s.name, key.name) && (key.source.empty() || ascii_iequal(s.owner_assembly, key.source))) {
            fill_sig_from_live_sub(s, "子程序", out);
            if (!key.source.empty()) out.callee_name = std::string(callee_expr);
            return true;
        }
    }
    if (key.source.empty() && live.active_is_class) {
        for (const auto& cls : live.classes) {
            if (cls.name == live.active_asm_name) {
                for (const auto& m : cls.methods) {
                    if (m.name == callee_expr) {
                        fill_sig_from_live_sub(m, "类方法", out);
                        return true;
                    }
                }
            }
        }
    }
    if (key.source.empty()) {
        for (const auto& d : live.dll_cmds) {
            if (d.name == callee_expr || (!d.api.empty() && ascii_iequal(d.api, callee_expr))) {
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
                return true;
            }
        }
    }

    if (req.project) {
        // 先匹配当前程序集子程序，再匹配其他程序集（导入模块桩统一归属真实模块名与文件名 stem，跳过 __HIDDEN_TEMP_MOD__::）
        const eobjparse::sections::Handler* fallback_h = nullptr;
        std::string fallback_mod_key;
        std::string fallback_mod_display;
        for (const auto& h : req.project->program.handlers) {
            if (!ascii_iequal(h.name, key.name) || !declaration_enabled(*req.project, h)) continue;
            const auto* owner = req.project->program.FindAssembly(h.assembly);
            if (owner && !declaration_enabled(*req.project, *owner)) continue;
            std::string_view mod_name;
            const eobjparse::sections::ModuleRecord* mod_rec = nullptr;
            if (is_imported_module_handler(*req.project, h, owner, &mod_name, &mod_rec)) {
                if (owner && owner->IsClass()) continue;
                if (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class) continue;
                if (!key.source.empty()) {
                    const bool matched_mod = mod_rec
                        ? module_record_matches_qualifier(*mod_rec, key.source)
                        : (!mod_name.empty() && ascii_iequal(mod_name, key.source));
                    if (!matched_mod) continue;
                }
                const std::string cur_mod_key = mod_rec
                    ? ("#" + std::to_string(static_cast<size_t>(mod_rec - req.project->moduleRecords.modules.data())))
                    : fold_ident_key(mod_name);
                const std::string cur_mod_disp = !mod_name.empty()
                    ? std::string(mod_name)
                    : (mod_rec ? std::string(module_path_stem(mod_rec->path)) : std::string{});
                if (fallback_h) {
                    if (fallback_mod_key.empty() || cur_mod_key.empty() || fallback_mod_key != cur_mod_key) {
                        return false;
                    }
                } else {
                    fallback_h = &h;
                    fallback_mod_key = cur_mod_key;
                    fallback_mod_display = cur_mod_disp;
                }
                continue;
            }
            const bool is_class = (owner && owner->IsClass()) ||
                (h.assembly != 0u && edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class);
            if (!key.source.empty()) {
                if (!owner || is_class || (owner->IsWindow() && !windows_on) ||
                    !ascii_iequal(owner->name, key.source)) {
                    continue;
                }
            }
            if (req.assembly && h.assembly == req.assembly->id) {
                fill_sig_from_handler(h, req.project, req.sdk,
                                      req.assembly->IsClass() ? "类方法" : "子程序", out);
                if (!key.source.empty()) out.callee_name = std::string(callee_expr);
                return true;
            }
            if (!is_class) {
                if (key.source.empty() && owner && owner->IsWindow() && !h.IsPublic()) continue;
                if (fallback_h) return false;
                fallback_h = &h;
            }
        }
        if (fallback_h) {
            fill_sig_from_handler(*fallback_h, req.project, req.sdk,
                                  fallback_mod_display.empty() ? "子程序" : "易模块", out);
            if (!fallback_mod_display.empty()) {
                out.library_name = fallback_mod_display;
                if (!key.source.empty()) out.callee_name = std::string(callee_expr);
            } else if (!key.source.empty()) {
                out.callee_name = std::string(callee_expr);
            }
            return true;
        }
        for (const auto& d : req.project->program.dllCommands) {
            if (!declaration_enabled(*req.project, d)) continue;
            const eobjparse::sections::ModuleRecord* mod_rec = d.IsHidden()
                ? find_module_record_for_id(*req.project, d.id) : nullptr;
            const std::string_view mod_name = mod_rec ? std::string_view(mod_rec->name) : std::string_view{};
            if (!key.source.empty()) {
                if (!mod_rec || !module_record_matches_qualifier(*mod_rec, key.source)) continue;
            }
            if (ascii_iequal(d.name, key.name) || (key.source.empty() && !d.api.empty() && ascii_iequal(d.api, callee_expr))) {
                const std::string mod_disp = !mod_name.empty()
                    ? std::string(mod_name)
                    : (mod_rec ? std::string(module_path_stem(mod_rec->path)) : std::string{});
                out.active = true;
                out.callee_name = !key.source.empty() ? std::string(callee_expr) : d.name;
                out.return_type = describe_type(req.project, req.sdk, d.returnType);
                out.english = d.api;
                out.kind_tag = !mod_disp.empty() ? "易模块" : "动态库";
                if (!mod_disp.empty()) out.library_name = mod_disp;
                for (const auto& p : d.parameterList) {
                    std::string fl;
                    if (p.flags & 0x0002u) fl += "传址";
                    if (p.flags & 0x0008u) { if (!fl.empty()) fl += " "; fl += "数组"; }
                    out.params.push_back(SignatureParam{
                        p.name, describe_type(req.project, req.sdk, p.type), std::move(fl), p.remark, false
                    });
                }
                return true;
            }
        }
    }

    if (callee_expr == "条件判断" || callee_expr == "条件判断开始") {
        out.active = true;
        out.callee_name = "条件判断";
        out.english = "condswitch";
        out.kind_tag = "条件编译";
        out.params.push_back(SignatureParam{"启用条件", "宏表达式", {}, "例如 Windows 且 x64，只编译首个命中分支", false});
        return true;
    }
    if (callee_expr == "判断开始") {
        out.active = true;
        out.callee_name = "判断开始";
        out.english = "switch";
        out.kind_tag = "流程/关键字";
        out.params.push_back(SignatureParam{"条件", "逻辑型", {}, "多路分支首条件", false});
        return true;
    }

    if (req.sdk) {
        const auto ext_os = edk::platform::from_legacy_os(request_target_os(req));
        const SdkCommandMeta* cmd = find_sdk_command_for_req(req, callee_expr);
        if (!cmd && !key.source.empty() && req.project) {
            bool any_amb = false;
            for (size_t li = 0; li < req.project->program.libraries.size(); ++li) {
                const uint16_t slot = static_cast<uint16_t>(li);
                if (!matches_library_descriptor_qualifier(slot, req.project->program.libraries[li], key.source)) {
                    continue;
                }
                if (const auto* sc = req.sdk->find_global_command_in_slot(slot, key.name, ext_os)) {
                    if (cmd && cmd != sc) {
                        cmd = nullptr;
                        any_amb = true;
                        break;
                    }
                    cmd = sc;
                }
            }
            if (any_amb) return false;
        }
        auto mod_source_matches = [&](std::string_view src) -> bool {
            if (key.source.empty()) return true;
            if (ascii_iequal(src, key.source)) return true;
            if (req.project) {
                for (const auto& mod : req.project->moduleRecords.modules) {
                    if (module_record_matches_qualifier(mod, src) &&
                        module_record_matches_qualifier(mod, key.source)) {
                        return true;
                    }
                }
            }
            return false;
        };
        const ModuleCommand* module = nullptr;
        for (const auto& entry : req.sdk->module_commands()) {
            if (!ascii_iequal(entry.name, key.name) || !mod_source_matches(entry.source)) continue;
            if (module || cmd) return false;
            module = &entry;
        }
        if (module) {
            out.active = true;
            out.callee_name = !key.source.empty() ? std::string(callee_expr) : (module->source + "::" + module->name);
            out.kind_tag = "易模块";
            out.library_name = module->source;
            out.explain = module->signature + " " + module->remark;
            return true;
        }
        if (cmd) {
            fill_sig_from_sdk_cmd(*cmd, req.project, req.sdk,
                                  cmd->library_slot == 0u ? "核心命令" : "支持库命令", out);
            if (!key.source.empty()) out.callee_name = std::string(callee_expr);
            return true;
        }
    }

    // 经典窗口程序集内允许省略窗口名调用当前根窗口方法（如 销毁 / 移动 / 弹出菜单），
    // 与 IdeStatementCompileEnv::find_call 保持一致（提交时仍触发 W2001 警告）。
    if (req.sdk && req.project && req.assembly && key.source.empty() && windows_on &&
        req.assembly->IsWindow() && req.assembly->owner != 0u &&
        req.project->systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp) {
        if (const uint32_t root_type = window_root_type(req.sdk); root_type != 0u) {
            const SdkTypeMeta* root_tm = req.sdk->find_type_by_id(root_type);
            const SdkCommandMeta* method = (root_tm && sdk_type_allowed(req, *root_tm))
                ? req.sdk->find_method(root_type, key.name) : nullptr;
            if (method && sdk_cmd_allowed(req, *method)) {
                fill_sig_from_sdk_cmd(*method, req.project, req.sdk, "窗口方法", out);
                return true;
            }
        }
    }

    // 回退：跨窗口非公开子程序在唯一命中时允许裸调（与 IdeStatementCompileEnv::find_call 保持一致）
    if (req.project && key.source.empty() && windows_on) {
        const eobjparse::sections::Handler* win_fallback = nullptr;
        for (const auto& h : req.project->program.handlers) {
            if (!ascii_iequal(h.name, key.name) || h.IsPublic() || !declaration_enabled(*req.project, h)) continue;
            if (req.assembly && h.assembly == req.assembly->id) continue;
            const auto* owner = req.project->program.FindAssembly(h.assembly);
            if (!owner || !owner->IsWindow() || !declaration_enabled(*req.project, *owner)) continue;
            if (is_imported_module_handler(*req.project, h, owner)) continue;
            if (win_fallback) return false;
            win_fallback = &h;
        }
        if (win_fallback) {
            fill_sig_from_handler(*win_fallback, req.project, req.sdk, "子程序", out);
            return true;
        }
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
