#include "ide_code_compiler_commit_internal.hpp"
#include "ide_universal_symbols.hpp"

#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/conditional_flow.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

size_t count_pending_statements(const eobjparse::sections::Handler& handler) {
    using namespace eobjparse::program;
    const auto& bytes = handler.code.statements;
    const std::span<const uint8_t> stream(bytes.data(), bytes.size());
    size_t count = 0;
    for (const size_t at : handler.code.offsets) {
        if (at >= stream.size() || stream.size() - at < kCallFirstTextDataOffset ||
            !IsStatementTag(stream[at])) continue;
        if ((stream[at + kCallFlagsOffset] & 0x60u) == 0x40u &&
            eobjparse::ReadU32At(stream, at + kCallFirstTextLenOffset) > 1u) ++count;
    }
    return count;
}

std::optional<bool> preview_compile_branch(std::string_view line,
    const eobjparse::sections::CompileConditions& conditions) {
    using K = easy_lang::StatementTokenKind;
    const auto lex = easy_lang::lex_statement_tokens(line);
    const auto& tokens = lex.tokens;
    if (!lex.ok || tokens.size() < 5u ||
        (tokens[0].text != "如果" && tokens[0].text != "如果真") ||
        tokens[1].kind != K::LParen || tokens[tokens.size() - 2u].kind != K::RParen)
        return std::nullopt;
    std::string expr;
    bool compile_time = false;
    const auto end = tokens.size() - 2u;
    for (size_t i = 2u; i < end; ++i) {
        const auto& token = tokens[i];
        switch (token.kind) {
        case K::LParen: expr += '('; break;
        case K::RParen: expr += ')'; break;
        case K::BoolTrue: expr += "真"; break;
        case K::BoolFalse: expr += "假"; break;
        case K::And: expr += " 且 "; break;
        case K::Or: expr += " 或 "; break;
        case K::AssignOrEq:
        case K::EqualEqual: expr += '='; break;
        case K::Neq: expr += "≠"; break;
        case K::Ident: {
            if (i + 2u >= end || tokens[i + 1u].kind != K::LParen) return std::nullopt;
            if (token.text == "条件宏是否存在" && i + 3u < end &&
                tokens[i + 2u].kind == K::Text && tokens[i + 3u].kind == K::RParen) {
                expr += conditions.IsDefined(trim_ascii_sv(tokens[i + 2u].text)) ? "真" : "假";
                i += 3u;
            } else if (token.text == "是否为调试版" && tokens[i + 2u].kind == K::RParen) {
                expr += conditions.IsDefined("_DEBUG") ? "真" : "假";
                i += 2u;
            } else return std::nullopt;
            compile_time = true;
            break;
        }
        default: return std::nullopt;
        }
    }
    if (compile_time) {
        if (auto result = conditions.Evaluate(expr)) return *result;
    }
    return std::nullopt;
}

bool commit_assembly_source(eobjparse::Project& proj,
                            size_t asm_index,
                            std::string_view source_utf8,
                            const SdkMetadataIndex& sdk,
                            CodeCommitResult& out_result,
                            StatementPolicy policy) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    if (asm_index >= proj.program.assemblies.size()) {
        out_result.ok = false;
        out_result.diagnostics.push_back({1, "IDE001", "程序集索引越界", {}});
        return false;
    }

    const eobjparse::text::Charset charset = proj.Charset();
    const eobjparse::sections::Assembly orig_asm = proj.program.assemblies[asm_index];
    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    detail::ProjectSymbolIndex sym_index;
    sym_index.build_project(proj, sdk);

    compiler_commit_detail::AssemblyPass1State st;
    compiler_commit_detail::parse_assembly_declarations_pass1(
        proj, orig_asm, source_utf8, sdk, policy, sym_index, id_alloc, st, out_result);

    auto& next_asm = st.next_asm;
    auto& pending_subs = st.pending_subs;
    auto& pending_attrs = st.pending_attrs;
    auto& pending_attr_lines = st.pending_attr_lines;

    std::vector<eobjparse::sections::Handler> compiled_handlers;
    compiled_handlers.reserve(pending_subs.size());
    for (const auto& sub : pending_subs) {
        if (st.sub_occurrences[sub.handler.name] > 1 && !detail::has_condition(pending_attrs, sub.handler.id)) {
            out_result.diagnostics.push_back({sub.declaration_line, "E1012",
                "子程序“" + sub.handler.name + "”重复声明，同名实现应分别指定启用条件", sub.handler.name});
        }
        compiled_handlers.push_back(sub.handler);
    }

    std::unordered_map<uint32_t, std::vector<size_t>> pending_top_attr_indices;
    std::unordered_map<uint32_t, size_t> pending_boundary_attr_index;
    pending_top_attr_indices.reserve(pending_attrs.size() + 4u);
    for (size_t ai = 0; ai < pending_attrs.size(); ++ai) {
        const auto& ea = pending_attrs[ai];
        if (ea.ownerId == 0u) {
            pending_top_attr_indices[ea.targetId].push_back(ai);
            if (edk::attrs::matches_attr_name("边界编码", "boundary_encoding", ea.name)) {
                pending_boundary_attr_index.try_emplace(ea.targetId, ai);
            }
        }
    }

    std::unordered_map<uint32_t, detail::HandlerFlowTraits> handler_traits;
    handler_traits.reserve(proj.program.handlers.size() + compiled_handlers.size() + 4u);
    auto collect_byref = [](const eobjparse::sections::Handler& hh) noexcept -> bool {
        for (const auto& p : hh.argumentVariables) {
            if (p.flags & 0x02u) return true;
        }
        return false;
    };
    for (const auto& oh : proj.program.handlers) {
        if (oh.assembly == orig_asm.id) continue;
        detail::HandlerFlowTraits tr;
        tr.name = oh.name;
        tr.has_byref_param = collect_byref(oh);
        if (const auto ait = sym_index.top_attrs_by_target.find(oh.id);
            ait != sym_index.top_attrs_by_target.end()) {
            for (const auto* ea : ait->second) {
                if (edk::attrs::matches_attr_name("异步", "async", ea->name))
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea->value, true);
                else if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name))
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea->value, true);
            }
        }
        handler_traits.emplace(oh.id, std::move(tr));
    }
    for (const auto& ch : compiled_handlers) {
        detail::HandlerFlowTraits tr;
        tr.name = ch.name;
        tr.has_byref_param = collect_byref(ch);
        if (const auto ait = pending_top_attr_indices.find(ch.id);
            ait != pending_top_attr_indices.end()) {
            for (const size_t ai : ait->second) {
                const auto& ea = pending_attrs[ai];
                if (edk::attrs::matches_attr_name("异步", "async", ea.name))
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea.value, true);
                else if (edk::attrs::matches_attr_name("可错误", "fallible", ea.name))
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea.value, true);
            }
        }
        handler_traits.emplace(ch.id, std::move(tr));
    }

    // 收集窗口事件绑定子程序 ID（窗口事件禁止标注 @异步 或 @可错误）
    std::unordered_set<uint32_t> window_event_handlers;
    if (next_asm.owner != 0u) {
        if (const auto fit = sym_index.all_forms_by_id.find(next_asm.owner);
            fit != sym_index.all_forms_by_id.end()) {
            for (const auto& u : fit->second->units) {
                for (const auto& ev : u.events) {
                    if (ev.handlerId != 0u) window_event_handlers.insert(ev.handlerId);
                }
            }
        }
    }

    // 子程序声明级 @异步 / @可错误 静态约束检查
    for (const auto& ch : compiled_handlers) {
        const auto it = handler_traits.find(ch.id);
        if (it == handler_traits.end()) continue;
        const auto& tr = it->second;
        if (next_asm.IsClass() && (ch.name == "_初始化" || ch.name == "_销毁") &&
            (tr.is_async || tr.is_fallible)) {
            out_result.diagnostics.push_back({
                1, "E2011",
                "类生命周期钩子“" + ch.name + "”禁止标注 '@异步' 或 '@可错误'", ch.name});
        }
        if (window_event_handlers.count(ch.id) && (tr.is_async || tr.is_fallible)) {
            out_result.diagnostics.push_back({
                1, "E2010",
                "窗口事件子程序“" + ch.name + "”禁止标注 '@异步' 或 '@可错误'（请在内部使用 '.尝试/.出错' 处理）",
                ch.name});
        }
        if (tr.is_async && tr.has_byref_param) {
            out_result.diagnostics.push_back({
                1, "E2012",
                "'@异步, 真' 子程序“" + ch.name + "”禁止包含 '参考' 参数（协程挂起后调用方栈帧可能失效）",
                ch.name});
        }
    }

    sym_index.bind_current_assembly(proj, next_asm, compiled_handlers, &pending_attrs);
    eobjparse::universal::Scope scope;
    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp)
        scope = {universal_controls(proj, &sdk), eobjparse::universal::windows(proj.resource), next_asm.id};
    detail::LayoutReferences layout{scope.locals, pending_attrs};
    const auto disabled = [&](uint32_t id) noexcept {
        return sym_index.has_compile_target && sym_index.pending_cond_disabled_targets.contains(id);
    };
    const bool preserve_assembly =
        policy == StatementPolicy::PreservePending || st.inactive_window || disabled(next_asm.id);

    // Pass 2：逐子程序编译语句流并重建 5 张索引与引用表
    for (size_t s = 0; s < pending_subs.size(); ++s) {
        auto& sub = pending_subs[s];
        auto& h = compiled_handlers[s];
        const bool preserve = preserve_assembly || disabled(h.id);
        const bool cur_fallible =
            handler_traits.count(h.id) && handler_traits.at(h.id).is_fallible;

        while (!sub.body_lines.empty() && trim_ascii_sv(sub.body_lines.back().second).empty()) {
            sub.body_lines.pop_back();
        }

        std::vector<uint8_t> stream;
        stream.reserve(256);
        std::vector<easy_lang::ControlFrame> stack;
        bool had_stmt_err = false;
        bool used_universal_layout = false;

        if (sub.body_lines.empty()) {
            detail::push_call_header(stream, 0x6Au, 0u, eobjparse::program::CallLibrary::kPendingText,
                                     1u, {}, {}, charset);
            stream.push_back(0x36u);
            stream.push_back(0x01u);
            ++out_result.statements_compiled;
        } else {
            const auto compiled_before = out_result.statements_compiled;
            const auto locals_before = h.localVariables.size();
            const auto cursor_before = id_alloc.cursor;
            eobjparse::sections::ConditionalFlow conditions;
            std::vector<CodeCompileDiagnostic> handler_warnings;
            const bool emit_handler_warnings = !st.inactive_window && !disabled(next_asm.id) && !disabled(h.id);
            for (const auto& [ln_no, ln_text] : sub.body_lines) {
                easy_lang::PendingRowInfo pending{stream.size(), 0x6Au, 0u};
                const auto line = trim_ascii_sv(ln_text);
                const auto marker = conditions.consume(line, proj.compileConditions, stack.size());
                if (!marker || *marker) {
                    if (!marker && !preserve) {
                        out_result.diagnostics.push_back({ln_no, "E1018", marker.error(), h.name});
                        had_stmt_err = true;
                    }
                    detail::write_pending_row(stream, pending, line, charset);
                    continue;
                }
                if (!conditions.active() && !line.empty() && line.front() != '.') {
                    const auto start = ln_text.find_first_not_of(" \t");
                    detail::write_pending_row(stream, pending,
                                              start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                              charset);
                    continue;
                }
                const auto expanded = scope.expand(ln_text);
                layout.used = !expanded.empty();
                detail::IdeStatementCompileEnv env(proj, sdk, next_asm, h, compiled_handlers,
                                                   &handler_traits, &layout, nullptr, &h, &id_alloc.cursor, &sym_index);
                easy_lang::StatementCompileOptions compile_opts;
                compile_opts.target_charset = charset;
                compile_opts.check_arity_overflow = false;
                compile_opts.check_missing_required_args = false;
                compile_opts.validate_json_value_types = true;
                compile_opts.enforce_modern_keywords = true;
                compile_opts.enforce_flow_rules = true;
                compile_opts.handler_is_fallible = cur_fallible;
                compile_opts.allow_empty_control_args = false;
                compile_opts.line_no = ln_no;

                const auto st_res = easy_lang::compile_statement_line(
                    env, expanded.empty() ? ln_text : expanded, &stack, stream, compile_opts);
                if (!st_res.ok) {
                    if (preserve || !conditions.active()) {
                        const auto start = ln_text.find_first_not_of(" \t");
                        detail::write_pending_row(stream, st_res.pending_row,
                                                  start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                                  charset);
                    } else {
                        out_result.diagnostics.push_back({ln_no, "E2001", st_res.error_message, h.name});
                        had_stmt_err = true;
                    }
                } else {
                    if (layout.used) {
                        used_universal_layout = true;
                        const auto start = ln_text.find_first_not_of(" \t");
                        detail::write_pending_row(stream, st_res.pending_row,
                                                  start == std::string_view::npos ? std::string_view{} : ln_text.substr(start),
                                                  charset);
                    } else if (emit_handler_warnings && conditions.active()) {
                        for (const auto& w : st_res.warnings) {
                            const bool dup = std::any_of(handler_warnings.begin(), handler_warnings.end(),
                                [&](const CodeCompileDiagnostic& d) {
                                    return d.line == ln_no && d.code == w.code && d.message == w.message;
                                });
                            if (!dup) {
                                handler_warnings.push_back({ln_no, w.code, w.message, h.name, 1});
                            }
                        }
                    }
                    ++out_result.statements_compiled;
                }
            }
            if (!conditions.empty() && !preserve) {
                out_result.diagnostics.push_back({sub.body_lines.back().first, "E1018", "缺少 .条件判断结束", h.name});
                had_stmt_err = true;
            }
            if (!stack.empty() && preserve) {
                stream.clear();
                h.localVariables.resize(locals_before);
                id_alloc.cursor = cursor_before;
                out_result.statements_compiled = compiled_before;
                handler_warnings.clear();
                for (const auto& line : sub.body_lines)
                    detail::write_pending_row(stream, {stream.size(), 0x6Au, 0u}, line.second, charset);
                stack.clear();
            }
            for (auto& w : handler_warnings) {
                out_result.diagnostics.push_back(std::move(w));
            }
            for (const auto& unclosed : stack) {
                out_result.diagnostics.push_back({
                    unclosed.open_line, "E2002", "流程控制块未闭合（缺少对应的结束语句）", h.name});
                had_stmt_err = true;
            }
        }

        h.code.statements.assign(stream.data(), stream.size());
        if (!preserve) {
            if (const auto bit = pending_boundary_attr_index.find(h.id);
                bit != pending_boundary_attr_index.end()) {
                const size_t ai = bit->second;
                const auto& ea = pending_attrs[ai];
                const auto trait_it = handler_traits.find(h.id);
                const detail::HandlerFlowTraits* h_traits =
                    (trait_it != handler_traits.end()) ? &trait_it->second : nullptr;
                const int32_t attr_ln = (ai < pending_attr_lines.size() && pending_attr_lines[ai] > 0)
                    ? pending_attr_lines[ai]
                    : (sub.declaration_line > 0 ? sub.declaration_line : 1);
                detail::validate_handler_boundary_encoding_gate(
                    proj, sdk, next_asm, compiled_handlers, h, h_traits,
                    ea.value, attr_ln, charset, had_stmt_err, used_universal_layout, out_result);
            }
        }
        if (!detail::has_error_diagnostics(out_result)) {
            if (!eobjparse::program::ReindexHandlerBlocks(h.code)) {
                out_result.diagnostics.push_back({1, "E2003", "子程序二进制流 5 表重建失败", h.name});
            }
        }
        detail::sync_handler_tables(h, charset);
        next_asm.members.push_back(h.id);
    }

    if (detail::has_error_diagnostics(out_result)) {
        out_result.ok = false;
        return false;
    }

    // 原子提交回 eobjparse::Project
    id_alloc.commit_to(proj);
    next_asm.variableCount = static_cast<uint32_t>(next_asm.variableList.size());
    next_asm.variablesRaw = eobjparse::sections::EncodeVariables(next_asm.variableList, charset, false);
    proj.program.assemblies[asm_index] = std::move(next_asm);

    // 同步维护易包信息段（0x0D PackageInfo1）
    std::vector<eobjparse::sections::Handler> next_handlers;
    std::vector<std::string> next_packages;
    next_handlers.reserve(proj.program.handlers.size() + compiled_handlers.size());
    next_packages.reserve(proj.program.handlers.size() + compiled_handlers.size());
    const bool had_pkg_table = proj.packageInfo.present;
    for (size_t i = 0; i < proj.program.handlers.size(); ++i) {
        if (proj.program.handlers[i].assembly == orig_asm.id) continue;
        next_handlers.push_back(std::move(proj.program.handlers[i]));
        if (had_pkg_table && i < proj.packageInfo.packageNames.size()) {
            next_packages.push_back(std::move(proj.packageInfo.packageNames[i]));
        } else {
            next_packages.emplace_back();
        }
    }
    for (size_t s = 0; s < compiled_handlers.size(); ++s) {
        next_handlers.push_back(std::move(compiled_handlers[s]));
        next_packages.push_back(s < pending_subs.size() ? std::move(pending_subs[s].package_name) : std::string{});
    }
    proj.program.handlers = std::move(next_handlers);
    bool any_pkg = false;
    for (const auto& pn : next_packages) {
        if (!pn.empty()) { any_pkg = true; break; }
    }
    if (any_pkg || (had_pkg_table && !proj.packageInfo.extraTrailing.empty())) {
        proj.packageInfo.present = true;
        proj.packageInfo.packageNames = std::move(next_packages);
    } else {
        proj.packageInfo.present = false;
        proj.packageInfo.packageNames.clear();
    }

    // 同步维护 0x12 扩展属性段
    std::erase_if(proj.extendedAttributes.entries, [&](const eobjparse::sections::ExtendedAttribute& e) {
        if (e.ownerId == orig_asm.id || (e.ownerId == 0u && e.targetId == orig_asm.id)) return true;
        if (e.ownerId != 0u && st.existing_handlers.contains(e.ownerId)) return true;
        if (e.ownerId == 0u && st.existing_handlers.contains(e.targetId)) return true;
        return false;
    });
    if (proj.extendedAttributes.entries.empty()) {
        proj.extendedAttributes.present = false;
    }
    for (auto& ea : pending_attrs) {
        proj.extendedAttributes.Add(std::move(ea));
    }

    if (proj.program.mainMethod != 0u && !proj.program.FindHandler(proj.program.mainMethod)) {
        proj.program.mainMethod = 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == "_启动子程序") {
                const auto* owner = proj.program.FindAssembly(h.assembly);
                if (is_imported_module_handler(proj, h, owner)) continue;
                proj.program.mainMethod = h.id;
                break;
            }
        }
    }

    out_result.ok = true;
    out_result.handlers_compiled = pending_subs.size();
    return true;
}

uint32_t insert_new_subprogram(eobjparse::Project& proj,
                               size_t asm_index,
                               const std::string& base_name_utf8) {
    if (asm_index >= proj.program.assemblies.size()) return 0u;
    auto& a = proj.program.assemblies[asm_index];
    const std::string prefix = base_name_utf8.empty() ? "子程序" : base_name_utf8;

    std::unordered_set<std::string> used;
    for (const auto& h : proj.program.handlers) used.insert(h.name);
    int seq = 1;
    std::string name;
    do {
        name = prefix + std::to_string(seq++);
    } while (used.count(name) != 0);

    eobjparse::sections::Handler h;
    h.id = allocate_project_id(proj, edk::ids::kKindSubprogram);
    h.assembly = a.id;
    h.name = name;
    static constexpr uint8_t kEmpty[] = {
        0x6A, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x01
    };
    h.code.statements.assign(kEmpty, sizeof(kEmpty));
    (void)eobjparse::program::ReindexHandlerBlocks(h.code);
    detail::sync_handler_tables(h, proj.Charset());

    a.members.push_back(h.id);
    a.memberIdsRaw.clear();
    const uint32_t hid = h.id;
    proj.program.handlers.push_back(std::move(h));
    return hid;
}

size_t insert_new_assembly(eobjparse::Project& proj,
                           bool is_class,
                           const std::string& base_name_utf8) {
    const std::string prefix = !base_name_utf8.empty() ? base_name_utf8
                                                       : (is_class ? "类模块" : "程序集");
    std::unordered_set<std::string> used;
    for (const auto& a : proj.program.assemblies) used.insert(a.name);
    int seq = 1;
    std::string name;
    do {
        name = prefix + std::to_string(seq++);
    } while (used.count(name) != 0);

    eobjparse::sections::Assembly a;
    a.id = allocate_project_id(proj, is_class ? 0x49000000u : edk::ids::kKindAssembly);
    a.name = name;
    const size_t new_idx = proj.program.assemblies.size();
    proj.program.assemblies.push_back(std::move(a));

    if (is_class) {
        (void)insert_new_subprogram(proj, new_idx, "_初始化");
        auto& h_init = proj.program.handlers.back();
        h_init.name = "_初始化";
        (void)insert_new_subprogram(proj, new_idx, "_销毁");
        auto& h_free = proj.program.handlers.back();
        h_free.name = "_销毁";
    } else {
        (void)insert_new_subprogram(proj, new_idx, "子程序");
    }
    return new_idx;
}

} // namespace easycore_ide::core
