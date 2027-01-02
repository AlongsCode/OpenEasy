#include "ide_statement_env.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

namespace stmt_env_detail {

std::string classify_live_statement_error_code(std::string_view msg) {
    if (msg.find("最多接受") != std::string_view::npos) return "E1004";
    if (msg.find("不支持当前") != std::string_view::npos) return "E1003";
    if (msg.find("未找到") != std::string_view::npos || msg.find("未定义") != std::string_view::npos ||
        msg.find("有多个定义") != std::string_view::npos) {
        return "E1002";
    }
    return "E1001";
}

bool is_pure_control_or_cond_directive(std::string_view body, bool is_inside_concurrent) noexcept {
    if (body == "如果结束" || body == "如果真结束" || body == "否则" || body == "判断结束" || body == "默认" ||
        body == "计次循环尾" || body == "计次循环尾 ()" || body == "计次循环尾()" ||
        body == "判断循环尾" || body == "判断循环尾 ()" || body == "判断循环尾()" ||
        body == "变量循环尾" || body == "变量循环尾 ()" || body == "变量循环尾()" ||
        (!is_inside_concurrent && body == "尝试") || body == "尝试结束" || body == "并发结束" ||
        body == "条件默认" || body == "条件判断结束") {
        return true;
    }
    return starts_with_directive(body, "条件判断开始") || starts_with_directive(body, "条件判断");
}

} // namespace stmt_env_detail

namespace detail {

std::optional<uint32_t> IdeStatementCompileEnv::declare_catch_local(
    std::string_view var_name_utf8,
    std::string& out_error) {
    for (const auto& lv : cur_handler_.localVariables) {
        if (lv.name == var_name_utf8) {
            if (lv.type != edk::abi::kErrorInfoDataType || lv.dimensions != 0u) {
                out_error = "'.出错' 绑定变量“" + std::string(var_name_utf8) +
                            "”已存在，但类型不是 '错误信息'";
                return std::nullopt;
            }
            return lv.id;
        }
    }
    for (const auto& pv : cur_handler_.argumentVariables) {
        if (pv.name == var_name_utf8) {
            out_error = "'.出错' 绑定变量“" + std::string(var_name_utf8) + "”与子程序参数重名";
            return std::nullopt;
        }
    }
    if (!mutable_handler_ || !alloc_cursor_) return std::nullopt;

    const uint32_t var_id = StagedIdAllocator::next_from(
        *alloc_cursor_, edk::ids::kScopeLocal | edk::ids::kKindVariable);

    eobjparse::sections::Variable synth;
    synth.decoded = true;
    synth.id = var_id;
    synth.name.assign(var_name_utf8);
    synth.type = edk::abi::kErrorInfoDataType;
    synth.remark = "__easy_catch_var";
    synth.hadRemarkField = true;
    mutable_handler_->localVariables.push_back(std::move(synth));
    return var_id;
}

uint32_t IdeStatementCompileEnv::current_handler_return_type() const {
    return cur_handler_.resultType;
}

std::string IdeStatementCompileEnv::describe_type(uint32_t dt, bool is_arr) const {
    const ProjectSymbolIndex& sym = symbols();
    std::string label;
    if (dt == edk::abi::sdt_sub_ptr) {
        label = "“子程序指针”";
    } else if (edk::ids::KindByte(dt) == 0x41u) {
        label = "自定义数据类型";
        bool found_dt = false;
        if (live_extra_) {
            for (const auto& d : live_extra_->datatypes) {
                if (d.id == dt && !d.name.empty()) {
                    label = "自定义数据类型“" + d.name + "”";
                    found_dt = true;
                    break;
                }
            }
        }
        if (!found_dt) {
            if (const auto dtit = sym.datatype_by_id.find(dt);
                dtit != sym.datatype_by_id.end() && !dtit->second->name.empty()) {
                label = "自定义数据类型“" + dtit->second->name + "”";
            }
        }
    } else if (const auto* asm_cls = sym.find_assembly(dt); asm_cls && asm_cls->IsClass()) {
        label = "类模块“" + asm_cls->name + "”";
    } else if (const auto* tm = sdk_.find_type_by_id(dt)) {
        label = "“" + tm->name + "”";
    } else if (const auto fit = sym.all_forms_by_id.find(dt); fit != sym.all_forms_by_id.end()) {
        label = "窗口“" + fit->second->name + "”";
    } else {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "0x%08X", dt);
        label = std::string("非基础类型(") + buf + ")";
    }
    if (is_arr) label += "数组";
    return label;
}

void IdeStatementCompileEnv::take_env_warnings(std::vector<easy_lang::StatementWarning>& out_warnings) {
    for (auto& w : env_warnings_) {
        out_warnings.push_back(std::move(w));
    }
    env_warnings_.clear();
}

// 控制语句必须保留行类型和先于调用头写出的结构标记（如判断分支分隔符）。
void write_pending_row(std::vector<uint8_t>& stream,
                       easy_lang::PendingRowInfo row,
                       std::string_view source,
                       eobjparse::text::Charset charset) {
    stream.resize(row.start);
    const bool control = row.tag != 0x6Au;
    if (control && source.starts_with(".")) source.remove_prefix(1);
    std::string first_case;
    if (row.tag == 0x6Eu && starts_with_directive(source, "判断开始")) {
        first_case = "判断";
        first_case += source.substr(std::string_view("判断开始").size());
        source = first_case;
    }
    push_call_header(stream, row.tag, row.command_id,
                     control ? 0u : eobjparse::program::CallLibrary::kPendingText,
                     source.empty() ? 1u : 0x40u, source, {}, charset);
    stream.push_back(0x36u);
    stream.push_back(0x01u);
}

void sync_handler_tables(eobjparse::sections::Handler& h, eobjparse::text::Charset cs) {
    h.localCount = static_cast<uint32_t>(h.localVariables.size());
    h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, cs, false);
    h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
    h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, cs, false);
    h.code.offsets = eobjparse::program::DecodeStatementOffsets(
        {h.code.statementOffsets.data(), h.code.statementOffsets.size()});
}

} // namespace detail

// validate_live_statement（单行语句实时校验）

LiveStatementDiagnostic validate_live_statement(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly* asm_obj,
    const SdkMetadataIndex& sdk,
    std::string_view live_active_source,
    std::string_view live_active_sub,
    std::string_view stmt_utf8,
    std::span<const std::string_view> live_extra_sources,
    bool is_inside_loop,
    bool is_inside_try,
    bool is_inside_concurrent) {
    LiveStatementDiagnostic diag;
    const std::string_view trimmed = trim_ascii_sv(stmt_utf8);
    if (trimmed.empty()) return diag;
    if (trimmed.starts_with("'") || trimmed.starts_with("//") ||
        trimmed.starts_with("‘") || trimmed.starts_with("’")) {
        return diag;
    }

    auto make_err = [](std::string msg) -> LiveStatementDiagnostic {
        LiveStatementDiagnostic r;
        r.ok = false;
        r.is_warning = false;
        r.code = stmt_env_detail::classify_live_statement_error_code(msg);
        r.message = std::move(msg);
        return r;
    };

    // 剥离可选前导点号（代码编辑器显示流控指令时不带前导 '.'）
    std::string_view body = trimmed;
    const bool had_dot = (!body.empty() && body.front() == '.');
    if (had_dot) body = trim_ascii_sv(body.substr(1));

    if (stmt_env_detail::is_pure_control_or_cond_directive(body, is_inside_concurrent)) {
        return diag;
    }

    // 离线无支持库元数据时，仅检查词法、括号与指令语法错误，不对未知命令误报红
    const bool has_sdk = !sdk.commands().empty();
    if (!has_sdk) {
        if (starts_with_directive(body, "尝试")) {
            if (is_inside_concurrent) {
                return make_err("'.尝试' 块禁止嵌套在 '.并发' 块内（单任务局部容错请封装到子程序内）");
            }
            return diag;
        }
        auto is_empty_paren_tail = [](std::string_view tail) {
            tail = trim_ascii_sv(tail);
            if (tail.empty()) return true;
            if (tail.starts_with("(") && tail.ends_with(")") &&
                trim_ascii_sv(tail.substr(1, tail.size() - 2)).empty()) return true;
            if (tail.starts_with("（") && tail.ends_with("）") && tail.size() >= 6 &&
                trim_ascii_sv(tail.substr(3, tail.size() - 6)).empty()) return true;
            return false;
        };
        static constexpr std::string_view kCtrlHeads[] = {
            "如果真", "如果", "判断开始", "判断", "计次循环首", "判断循环首",
            "循环判断首", "循环判断尾", "变量循环首", "并发", "出错"
        };
        for (const std::string_view kw : kCtrlHeads) {
            if (!starts_with_directive(body, kw)) continue;
            const std::string_view tail = trim_ascii_sv(body.substr(kw.size()));
            if (!had_dot && ((tail.starts_with("=") && !tail.starts_with("==")) || tail.starts_with("＝") ||
                             tail.starts_with("+=") || tail.starts_with("-=") ||
                             tail.starts_with("*=") || tail.starts_with("/=") ||
                             tail.starts_with("\\=") || tail.starts_with("%=") ||
                             tail.starts_with("++") || tail.starts_with("--"))) {
                continue;
            }
            if (is_empty_paren_tail(tail)) return diag;
            const auto lex = easy_lang::lex_statement_tokens(tail);
            if (!lex.ok) return make_err(lex.error_message);
            if (lex.tokens.size() <= 1u) return diag;
            if (kw == "出错") {
                using K = easy_lang::StatementTokenKind;
                size_t ti = 0u;
                const bool has_lp = (lex.tokens[ti].kind == K::LParen);
                if (has_lp) ++ti;
                if (has_lp && lex.tokens[ti].kind == K::RParen) return diag;
                if (lex.tokens[ti].kind != K::Ident) {
                    return make_err("'.出错' 参数必须为错误变量名（示例：.出错 (错误) 或 .出错）");
                }
                ++ti;
                if (has_lp) {
                    if (lex.tokens[ti].kind != K::RParen) return make_err("'.出错' 缺少闭合右括号 ')'");
                    ++ti;
                }
                if (lex.tokens[ti].kind != K::End) {
                    return make_err("'.出错' 后存在多余内容: " + lex.tokens[ti].text);
                }
            }
            return diag;
        }
        if (had_dot) {
            return make_err("无法识别的控制/声明指令: ." + std::string(body));
        }
        const auto lex = easy_lang::lex_statement_tokens(trimmed);
        if (!lex.ok) return make_err(lex.error_message);
        return diag;
    }

    // 1. 构建当前活动程序集与子程序的轻量实时符号上下文（不拷贝整个 Project）
    eobjparse::sections::Assembly temp_asm;
    if (asm_obj) {
        temp_asm.id = asm_obj->id;
        temp_asm.name = asm_obj->name;
        temp_asm.classFlags = asm_obj->classFlags;
        temp_asm.owner = asm_obj->owner;
        temp_asm.baseClass = asm_obj->baseClass;
    }
    std::vector<eobjparse::sections::Handler> temp_handlers;
    std::unordered_map<uint32_t, detail::HandlerFlowTraits> live_traits;
    detail::ProjectSymbolIndex sym_index;
    sym_index.build_project(proj, sdk);
    uint32_t synth_id = 0x7F000001u;
    const auto next_synth_id = [&](uint32_t kind_hi) {
        return (kind_hi & 0xFF000000u) | ((synth_id++) & 0x00FFFFFFu);
    };

    const uint32_t err_info_type = [&]() -> uint32_t {
        if (const auto* tm = sdk.find_type_by_name("错误信息")) return tm->type_id;
        return edk::abi::sdt_int;
    }();

    live_traits.reserve(proj.program.handlers.size() + 8u);
    auto register_proj_handler_traits = [&](const eobjparse::sections::Handler& ph) {
        detail::HandlerFlowTraits tr;
        tr.name = ph.name;
        for (const auto& p : ph.argumentVariables) {
            if ((p.flags & 0x02u) != 0u) { tr.has_byref_param = true; break; }
        }
        if (const auto ait = sym_index.top_attrs_by_target.find(ph.id);
            ait != sym_index.top_attrs_by_target.end()) {
            for (const auto* ea : ait->second) {
                if (edk::attrs::matches_attr_name("异步", "async", ea->name)) {
                    tr.is_async = edk::attrs::parse_bool_attr_value(ea->value, true);
                } else if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name)) {
                    tr.is_fallible = edk::attrs::parse_bool_attr_value(ea->value, true);
                }
            }
        }
        live_traits.insert_or_assign(ph.id, std::move(tr));
    };
    for (const auto& ph : proj.program.handlers) {
        if (asm_obj && ph.assembly == asm_obj->id && !live_active_source.empty()) continue;
        register_proj_handler_traits(ph);
    }

    auto parse_live_var = [&](std::string_view rest, uint32_t id_kind)
        -> std::optional<eobjparse::sections::Variable> {
        const auto f = split_decl_fields(rest, 5, true);
        if (f.empty() || f[0].empty()) return std::nullopt;
        eobjparse::sections::Variable v;
        v.decoded = true;
        v.name = f[0];
        v.id = next_synth_id(id_kind);
        std::string terr;
        v.type = (f.size() > 1 && !f[1].empty())
                     ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index)
                     : edk::abi::sdt_int;
        if (v.type == 0u) v.type = edk::abi::sdt_int;
        if (f.size() > 3) detail::parse_array_bounds(f[3], v);
        return v;
    };

    auto parse_live_sub_header = [&](std::string_view rest, uint32_t asm_id, bool reuse_existing_id)
        -> std::optional<eobjparse::sections::Handler> {
        const auto f = split_decl_fields(rest, 5);
        if (f.empty() || f[0].empty()) return std::nullopt;
        eobjparse::sections::Handler h;
        h.name = f[0];
        h.assembly = asm_id;
        h.id = 0u;
        if (reuse_existing_id) {
            if (const auto hit = sym_index.handlers_by_low_name.find(to_lower_ascii(h.name));
                hit != sym_index.handlers_by_low_name.end()) {
                for (const auto* ph : hit->second) {
                    if (ph->assembly == asm_id && ph->name == h.name) { h.id = ph->id; break; }
                }
            }
        }
        if (h.id == 0u) h.id = next_synth_id(edk::ids::kKindSubprogram);
        std::string terr;
        if (f.size() > 1 && !f[1].empty()) {
            h.resultType = detail::declaration_type(proj, sdk, f[1], &terr, &sym_index);
        }
        if (f.size() > 2 && f[2].find("公开") != std::string::npos) h.flags |= 0x08u;
        live_traits[h.id].name = h.name;
        return h;
    };

    auto apply_live_sub_attr = [&](std::string_view ln, const eobjparse::sections::Handler& h) {
        std::string aname, aval;
        if (!detail::parse_attr_directive_line(ln, sdk, aname, aval)) return;
        auto& tr = live_traits[h.id];
        tr.name = h.name;
        if (edk::attrs::matches_attr_name("异步", "async", aname)) {
            tr.is_async = edk::attrs::parse_bool_attr_value(aval, true);
        } else if (edk::attrs::matches_attr_name("可错误", "fallible", aname)) {
            tr.is_fallible = edk::attrs::parse_bool_attr_value(aval, true);
        }
    };

    auto append_live_sub_param = [&](std::string_view rest, eobjparse::sections::Handler& h, bool assign_id) {
        const auto f = split_decl_fields(rest, 4);
        if (f.empty() || f[0].empty()) return;
        eobjparse::sections::Variable v;
        v.decoded = true;
        v.name = f[0];
        if (assign_id) v.id = next_synth_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
        std::string terr;
        v.type = (f.size() > 1 && !f[1].empty())
                     ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index)
                     : edk::abi::sdt_int;
        if (v.type == 0u) v.type = edk::abi::sdt_int;
        if (f.size() > 2) {
            if (f[2].find("参考") != std::string::npos) {
                v.flags |= 0x02u;
                live_traits[h.id].has_byref_param = true;
            }
            if (f[2].find("可空") != std::string::npos) v.flags |= 0x04u;
            if (f[2].find("数组") != std::string::npos) v.flags |= 0x08u;
        }
        h.argumentVariables.push_back(std::move(v));
    };

    auto append_live_catch_var = [&](std::string_view rest, eobjparse::sections::Handler& h) {
        rest = trim_ascii_sv(rest);
        if (rest.starts_with("(") && rest.ends_with(")") && rest.size() >= 2) {
            rest = trim_ascii_sv(rest.substr(1, rest.size() - 2));
        } else if (rest.starts_with("（") && rest.ends_with("）") && rest.size() >= 6) {
            rest = trim_ascii_sv(rest.substr(3, rest.size() - 6));
        }
        if (rest.empty() || rest.find_first_of(" \t,，()") != std::string_view::npos) return;
        auto& locals = h.localVariables;
        const bool exists = std::any_of(locals.begin(), locals.end(),
                                        [&](const auto& lv) { return lv.name == rest; });
        if (!exists) {
            eobjparse::sections::Variable cv;
            cv.decoded = true;
            cv.name.assign(rest);
            cv.id = next_synth_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
            cv.type = err_info_type;
            locals.push_back(std::move(cv));
        }
    };

    if (!live_active_source.empty()) {
        std::vector<std::string_view> lines;
        detail::split_lines(live_active_source, lines);
        bool in_sub_attr_anchor = false;
        for (const std::string_view raw_ln : lines) {
            const std::string_view ln = trim_ascii_sv(raw_ln);
            if (ln.empty()) continue;
            if (starts_with_directive(ln, ".程序集") && !starts_with_directive(ln, ".程序集变量")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".程序集").size()), 3);
                if (!f.empty() && !f[0].empty() && temp_asm.name.empty()) temp_asm.name = f[0];
                in_sub_attr_anchor = false;
                continue;
            }
            if (starts_with_directive(ln, ".类")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".类").size()), 3);
                if (!f.empty() && !f[0].empty() && temp_asm.name.empty()) temp_asm.name = f[0];
                in_sub_attr_anchor = false;
                continue;
            }
            if (starts_with_directive(ln, ".程序集变量")) {
                in_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".程序集变量").size()),
                                            edk::ids::kKindAssemblyVariable)) {
                    temp_asm.variableList.push_back(std::move(*v));
                }
                continue;
            }
            if (starts_with_directive(ln, ".子程序")) {
                if (auto h = parse_live_sub_header(ln.substr(std::string_view(".子程序").size()),
                                                   temp_asm.id, true)) {
                    temp_handlers.push_back(std::move(*h));
                    in_sub_attr_anchor = true;
                } else {
                    in_sub_attr_anchor = false;
                }
                continue;
            }
            if (in_sub_attr_anchor && starts_with_directive(ln, ".属性") && !temp_handlers.empty()) {
                apply_live_sub_attr(ln, temp_handlers.back());
                continue;
            }
            if (starts_with_directive(ln, ".参数") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                append_live_sub_param(ln.substr(std::string_view(".参数").size()), temp_handlers.back(), true);
                continue;
            }
            if (starts_with_directive(ln, ".局部变量") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".局部变量").size()),
                                            edk::ids::kScopeLocal | edk::ids::kKindVariable)) {
                    temp_handlers.back().localVariables.push_back(std::move(*v));
                }
                continue;
            }
            if (starts_with_directive(ln, ".出错") && !temp_handlers.empty()) {
                in_sub_attr_anchor = false;
                append_live_catch_var(ln.substr(std::string_view(".出错").size()), temp_handlers.back());
            }
        }
    } else if (asm_obj) {
        temp_asm = *asm_obj;
        for (const auto& ph : proj.program.handlers) {
            if (ph.assembly == asm_obj->id) temp_handlers.push_back(ph);
        }
    }

    // 2. 收集其他未保存代码页的实时全局/常量/DLL/自定义类型/公开子程序
    detail::LiveExtraScope extra;
    constexpr std::string_view kResourceDirectives[] = {
        ".常量", ".图片资源", ".声音资源", ".图片", ".声音"
    };
    for (const std::string_view esrc : live_extra_sources) {
        if (esrc.empty()) continue;
        std::vector<std::string_view> lines;
        detail::split_lines(esrc, lines);
        std::string cur_asm_name;
        bool cur_asm_is_class = false;
        bool extra_sub_attr_anchor = false;
        eobjparse::sections::DllCommand* cur_dll = nullptr;
        eobjparse::sections::DataType* cur_dt = nullptr;
        eobjparse::sections::Handler* cur_extra_sub = nullptr;
        for (const std::string_view raw_ln : lines) {
            const std::string_view ln = trim_ascii_sv(raw_ln);
            if (ln.empty()) continue;
            if (starts_with_directive(ln, ".程序集") && !starts_with_directive(ln, ".程序集变量")) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".程序集").size()), 3);
                cur_asm_name = (!f.empty()) ? f[0] : "";
                cur_asm_is_class = false;
                extra_sub_attr_anchor = false;
                cur_dll = nullptr; cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".类")) {
                cur_asm_is_class = true;
                extra_sub_attr_anchor = false;
                cur_dll = nullptr; cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".全局变量")) {
                extra_sub_attr_anchor = false;
                if (auto v = parse_live_var(ln.substr(std::string_view(".全局变量").size()),
                                            edk::ids::kKindVariable)) {
                    extra.globals.push_back(std::move(*v));
                }
                continue;
            }
            std::string_view matched_res_kw;
            for (const std::string_view kw : kResourceDirectives) {
                if (starts_with_directive(ln, kw)) {
                    matched_res_kw = kw;
                    break;
                }
            }
            if (!matched_res_kw.empty()) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(matched_res_kw.size()), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ResourceConstant rc;
                rc.name = f[0];
                rc.id = next_synth_id(edk::ids::kKindResource);
                extra.constants.push_back(std::move(rc));
                continue;
            }
            if (starts_with_directive(ln, ".DLL命令")) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(std::string_view(".DLL命令").size()), 5);
                if (f.empty() || f[0].empty()) { cur_dll = nullptr; continue; }
                eobjparse::sections::DllCommand d;
                d.name = f[0];
                d.id = next_synth_id(edk::ids::kKindDllCommand);
                std::string terr;
                if (f.size() > 1 && !f[1].empty()) d.returnType = detail::declaration_type(proj, sdk, f[1], &terr, &sym_index);
                extra.dll_cmds.push_back(std::move(d));
                cur_dll = &extra.dll_cmds.back();
                cur_dt = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".DLL参数") && cur_dll) {
                const auto f = split_decl_fields(ln.substr(std::string_view(".DLL参数").size()), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::Variable p;
                p.decoded = true;
                p.name = f[0];
                std::string terr;
                p.type = (f.size() > 1 && !f[1].empty()) ? detail::declaration_type(proj, sdk, f[1], &terr, &sym_index) : edk::abi::sdt_int;
                if (p.type == 0u) p.type = edk::abi::sdt_int;
                cur_dll->parameterList.push_back(std::move(p));
                continue;
            }
            if (starts_with_directive(ln, ".数据类型")) {
                extra_sub_attr_anchor = false;
                const auto f = split_decl_fields(ln.substr(std::string_view(".数据类型").size()), 3);
                if (f.empty() || f[0].empty()) { cur_dt = nullptr; continue; }
                eobjparse::sections::DataType dt;
                dt.name = f[0];
                dt.id = 0u;
                if (const auto dtit = sym_index.datatype_by_name.find(dt.name);
                    dtit != sym_index.datatype_by_name.end()) {
                    dt.id = dtit->second->id;
                }
                if (dt.id == 0u) dt.id = next_synth_id(edk::ids::kKindDataType);
                extra.datatypes.push_back(std::move(dt));
                cur_dt = &extra.datatypes.back();
                cur_dll = nullptr; cur_extra_sub = nullptr;
                continue;
            }
            if (starts_with_directive(ln, ".成员") && cur_dt) {
                if (auto m = parse_live_var(ln.substr(std::string_view(".成员").size()),
                                            edk::ids::kScopeLocal | edk::ids::kKindVariable)) {
                    cur_dt->memberList.push_back(std::move(*m));
                }
                continue;
            }
            if (starts_with_directive(ln, ".子程序") && !cur_asm_is_class) {
                if (auto h = parse_live_sub_header(ln.substr(std::string_view(".子程序").size()),
                                                   0u, false)) {
                    detail::LiveExtraScope::ExtraSub es;
                    es.assembly_name = cur_asm_name;
                    es.handler = std::move(*h);
                    extra.subs.push_back(std::move(es));
                    cur_extra_sub = &extra.subs.back().handler;
                    extra_sub_attr_anchor = true;
                    cur_dll = nullptr; cur_dt = nullptr;
                } else {
                    cur_extra_sub = nullptr;
                    extra_sub_attr_anchor = false;
                }
                continue;
            }
            if (extra_sub_attr_anchor && starts_with_directive(ln, ".属性") && cur_extra_sub) {
                apply_live_sub_attr(ln, *cur_extra_sub);
                continue;
            }
            if (starts_with_directive(ln, ".参数") && cur_extra_sub) {
                extra_sub_attr_anchor = false;
                append_live_sub_param(ln.substr(std::string_view(".参数").size()), *cur_extra_sub, false);
                continue;
            }
        }
    }

    eobjparse::sections::Handler fallback_cur;
    const eobjparse::sections::Handler* cur_h = &fallback_cur;
    if (!live_active_sub.empty()) {
        for (const auto& h : temp_handlers) {
            if (h.name == live_active_sub) { cur_h = &h; break; }
        }
    } else if (!temp_handlers.empty()) {
        cur_h = &temp_handlers.back();
    }

    eobjparse::universal::Scope uni_scope;
    std::vector<eobjparse::sections::ExtendedAttribute> empty_attrs;
    detail::LayoutReferences uni_layout{uni_scope.locals, empty_attrs};
    detail::LayoutReferences* layout_ptr = nullptr;
    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
        uni_scope = {universal_controls(proj, &sdk), eobjparse::universal::windows(proj.resource), temp_asm.id};
        layout_ptr = &uni_layout;
    }

    // 3. 委托统一语句编译器执行完整单行校验
    const bool cur_fallible =
        live_traits.count(cur_h->id) && live_traits.at(cur_h->id).is_fallible;

    auto is_non_assign_directive = [&](std::string_view kw) -> bool {
        if (!starts_with_directive(body, kw)) return false;
        if (had_dot) return true;
        const std::string_view tail = trim_ascii_sv(body.substr(kw.size()));
        return !((tail.starts_with("=") && !tail.starts_with("==")) || tail.starts_with("＝"));
    };
    const bool is_switch_branch =
        is_non_assign_directive("判断") &&
        !starts_with_directive(body, "判断开始") &&
        !starts_with_directive(body, "判断结束") &&
        !starts_with_directive(body, "判断循环首") &&
        !starts_with_directive(body, "判断循环尾");
    const bool is_branch_or_tail =
        is_non_assign_directive("出错") ||
        is_switch_branch ||
        is_non_assign_directive("循环判断尾");

    std::vector<easy_lang::ControlFrame> live_stack;
    if (!is_branch_or_tail) {
        if (is_inside_try) {
            easy_lang::ControlFrame tf;
            tf.kind = easy_lang::ControlFrame::Kind::Try;
            live_stack.push_back(std::move(tf));
        }
        if (is_inside_loop) {
            easy_lang::ControlFrame lf;
            lf.kind = easy_lang::ControlFrame::Kind::Loop;
            live_stack.push_back(std::move(lf));
        }
        if (is_inside_concurrent) {
            easy_lang::ControlFrame cf;
            cf.kind = easy_lang::ControlFrame::Kind::Concurrent;
            live_stack.push_back(std::move(cf));
        }
    }

    sym_index.bind_current_assembly(proj, temp_asm, temp_handlers, nullptr);
    detail::IdeStatementCompileEnv env(proj, sdk, temp_asm, *cur_h, temp_handlers,
                                       &live_traits, layout_ptr, &extra, nullptr, nullptr, &sym_index);
    easy_lang::StatementCompileOptions opts;
    opts.target_charset = proj.Charset();
    opts.check_arity_overflow = true;
    opts.check_missing_required_args = true;
    opts.validate_json_value_types = true;
    opts.allow_empty_control_args = true;
    opts.enforce_modern_keywords = true;
    opts.enforce_flow_rules = true;
    opts.handler_is_fallible = cur_fallible || is_inside_try;

    std::vector<uint8_t> tmp_stream;
    const auto res = easy_lang::compile_statement_line(
        env, trimmed, live_stack.empty() ? nullptr : &live_stack, tmp_stream, opts);
    if (!res.ok) {
        return make_err(res.error_message);
    }
    if (!res.warnings.empty()) {
        diag.ok = true;
        diag.is_warning = true;
        diag.code = res.warnings.front().code;
        diag.message = res.warnings.front().message;
    }
    return diag;
}

} // namespace easycore_ide::core
