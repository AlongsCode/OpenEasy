#include "ez_compiler_internal.hpp"

#include "easy_lang/decl_line.hpp"
#include "easy_lang/lexer.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdlib>

namespace easy_lang::ez_detail {

// ----------------------------------------------------------------------------
// Source Line Helpers
// ----------------------------------------------------------------------------

std::vector<LineInfo> split_source_lines(std::string_view content) {
    content = strip_bom(content);
    std::vector<LineInfo> lines;
    size_t pos = 0;
    uint32_t line_no = 1;
    while (pos <= content.size()) {
        size_t nl = content.find('\n', pos);
        const bool last = (nl == std::string_view::npos);
        if (last) nl = content.size();
        std::string_view raw = content.substr(pos, nl - pos);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);

        size_t lead = 0;
        while (lead < raw.size()) {
            if (raw[lead] == ' ' || raw[lead] == '\t') ++lead;
            else if (raw.substr(lead).starts_with("\xE3\x80\x80")) lead += 3;
            else break;
        }
        const std::string_view trimmed = trim_sv(raw.substr(lead));
        lines.push_back(LineInfo{line_no, static_cast<uint32_t>(lead) + 1u, trimmed});
        if (last) break;
        pos = nl + 1;
        ++line_no;
    }
    return lines;
}

bool is_comment_line(std::string_view trimmed) noexcept {
    return trimmed.empty() || trimmed.front() == '\'' || trimmed.starts_with("//") ||
           trimmed.starts_with("\xE2\x80\x98") || // ‘
           trimmed.starts_with("\xE2\x80\x99");   // ’
}

// ----------------------------------------------------------------------------
// Type Name Resolution
// ----------------------------------------------------------------------------

uint32_t EzLoadContext::resolve_type(std::string_view type_name,
                                     const SourceLocation& loc,
                                     bool allow_empty) {
    type_name = trim_sv(type_name);
    if (type_name.empty()) {
        return allow_empty ? 0u : edk::abi::Raw(edk::abi::SystemDataType::Int);
    }
    if (const uint32_t builtin = builtin_type_id_from_name(type_name); builtin != 0u) {
        return builtin;
    }
    if (const auto it = user_type_ids.find(std::string(type_name)); it != user_type_ids.end()) {
        return it->second;
    }
    if (const uint32_t ext = resolve_ext_type(type_name); ext != 0u) {
        return ext;
    }
    if (type_name.starts_with("类型_")) {
        char* endp = nullptr;
        const std::string hex(type_name.substr(std::string_view("类型_").size()));
        const unsigned long parsed = std::strtoul(hex.c_str(), &endp, 16);
        if (endp && *endp == '\0' && parsed != 0ul) {
            return static_cast<uint32_t>(parsed);
        }
    }
    if (opts.lenient_unknown_types) {
        out.diagnostics.push_back(EzDiagnostic{
            loc, "W2005",
            "未知数据类型: \"" + std::string(type_name) + "\"（可能来自缺失的支持库或模块）",
            false});
        return allow_empty ? 0u : edk::abi::Raw(edk::abi::SystemDataType::Int);
    }
    out.ok = false;
    out.diagnostics.push_back(EzDiagnostic{
        loc, "E2001", "未知数据类型: \"" + std::string(type_name) + "\"", true});
    return 0u;
}

// ----------------------------------------------------------------------------
// PASS 1: Discover top-level declarations & allocate deterministic IDs
// ----------------------------------------------------------------------------

void run_decl_discovery_pass1(EzLoadContext& ctx) {
    auto& proj = ctx.out.project;
    auto& smap = ctx.out.source_map;

    for (const size_t sidx : ctx.ordered_src) {
        const auto& src = ctx.sources[sidx];
        const std::string& rel = ctx.src_norm_paths[sidx];
        const EzFileKind fkind = (src.kind != EzFileKind::Unknown) ? src.kind : classify_ez_file(rel);
        const auto& lines = ctx.cached_lines[sidx];

        size_t cur_asm_idx = std::string::npos;

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (const auto asm_hdr = parse_assembly_header_line(t)) {
                const std::string name = !asm_hdr->name.empty() ? asm_hdr->name : ez_file_stem(rel);

                uint32_t kind_prefix = edk::ids::kKindAssembly;
                if (asm_hdr->explicit_class || fkind == EzFileKind::Class) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u;
                } else if (fkind == EzFileKind::WindowAssembly || name.starts_with("窗口程序集_")) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u;
                }

                eobjparse::sections::Assembly a;
                a.id = ctx.alloc_id(kind_prefix);
                a.name = name;
                if (a.IsClass()) {
                    if (const auto cls_hdr = parse_class_header_line(t, true)) {
                        if (cls_hdr->is_public) a.classFlags |= 1u;
                        a.remark = cls_hdr->remark;
                    }
                } else {
                    a.remark = asm_hdr->remark;
                }

                ctx.pair_window_assembly_with_form(a, rel);

                cur_asm_idx = proj.program.assemblies.size();
                ctx.line_to_asm[sidx][ln.line_no] = cur_asm_idx;
                ctx.file_assemblies[sidx].push_back({cur_asm_idx, ln.line_no});
                ctx.out.assembly_rel_paths[a.id] = rel;
                if (a.IsClass()) {
                    if (const auto dup_it = ctx.user_type_ids.find(a.name); dup_it != ctx.user_type_ids.end()) {
                        std::string msg = "重复定义类或与已有数据类型重名: \"" + a.name + "\"";
                        if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                            msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                        }
                        ctx.out.ok = false;
                        ctx.out.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    } else {
                        ctx.user_type_ids[a.name] = a.id;
                        ctx.class_ids[a.name] = a.id;
                    }
                }
                smap.add_symbol(a.id, loc);
                smap.add_declaration("assembly:" + a.name, loc);
                proj.program.assemblies.push_back(std::move(a));
                continue;
            }

            if (const auto sub_hdr = parse_sub_header_line(t)) {
                if (sub_hdr->name.empty()) continue;

                if (cur_asm_idx == std::string::npos) {
                    eobjparse::sections::Assembly a;
                    const uint32_t prefix =
                        (fkind == EzFileKind::Class)
                            ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u)
                            : (fkind == EzFileKind::WindowAssembly
                                   ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u)
                                   : edk::ids::kKindAssembly);
                    a.id = ctx.alloc_id(prefix);
                    a.name = ez_file_stem(rel);
                    ctx.pair_window_assembly_with_form(a, rel);
                    cur_asm_idx = proj.program.assemblies.size();
                    ctx.file_implicit_asm[sidx] = cur_asm_idx;
                    ctx.file_assemblies[sidx].push_back({cur_asm_idx, 1u});
                    ctx.out.assembly_rel_paths[a.id] = rel;
                    if (a.IsClass()) {
                        ctx.user_type_ids[a.name] = a.id;
                        ctx.class_ids[a.name] = a.id;
                    }
                    smap.add_symbol(a.id, SourceLocation{rel, 1, 1});
                    smap.add_declaration("assembly:" + a.name, SourceLocation{rel, 1, 1});
                    proj.program.assemblies.push_back(std::move(a));
                }

                eobjparse::sections::Handler h;
                h.id = ctx.alloc_id(edk::ids::kKindSubprogram);
                h.assembly = proj.program.assemblies[cur_asm_idx].id;
                h.name = sub_hdr->name;
                if (sub_hdr->is_public) h.flags |= 0x08u;
                if (proj.program.assemblies[cur_asm_idx].IsWindow() && h.name.starts_with("_")) {
                    h.flags |= 0x04u;
                }
                // .子程序 固定为 4 列（名称, 返回值, 公开, 备注），易包完全由 .属性 易包 控制
                std::string pkg_name;
                h.remark = sub_hdr->remark;

                const size_t hidx = proj.program.handlers.size();
                ctx.line_to_handler[sidx][ln.line_no] = hidx;
                proj.program.assemblies[cur_asm_idx].members.push_back(h.id);
                smap.set_handler(h.id, h.name, loc);
                smap.add_symbol(h.id, loc);
                smap.add_declaration("handler:" + proj.program.assemblies[cur_asm_idx].name + "." + h.name, loc);
                ctx.out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::Subroutine, h.id, h.assembly, 0u, loc});
                proj.program.handlers.push_back(std::move(h));
                ctx.handler_pkg_names.push_back(std::move(pkg_name));
                continue;
            }

            if (const auto dt_hdr = parse_datatype_header_line(t)) {
                if (dt_hdr->name.empty()) continue;
                if (const auto dup_it = ctx.user_type_ids.find(dt_hdr->name); dup_it != ctx.user_type_ids.end()) {
                    std::string msg = "重复定义自定义数据类型或与已有类重名: \"" + dt_hdr->name + "\"";
                    if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                        msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                    }
                    ctx.out.ok = false;
                    ctx.out.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    continue;
                }
                eobjparse::sections::DataType dt;
                dt.id = ctx.alloc_id(edk::ids::kKindDataType);
                dt.name = dt_hdr->name;
                if (dt_hdr->is_public) dt.flags |= 0x01u;
                dt.remark = dt_hdr->remark;
                const size_t dtidx = proj.program.dataTypes.size();
                ctx.line_to_dt[sidx][ln.line_no] = dtidx;
                ctx.user_type_ids[dt.name] = dt.id;
                smap.add_symbol(dt.id, loc);
                smap.add_declaration("datatype:" + dt.name, loc);
                ctx.out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::DataType, 0u, dt.id, 0u, loc});
                proj.program.dataTypes.push_back(std::move(dt));
                continue;
            }

            if (const auto g_decl = parse_global_var_line(t)) {
                if (g_decl->name.empty()) continue;
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = ctx.alloc_id(edk::ids::kKindVariable);
                v.name = g_decl->name;
                if (g_decl->is_public) v.flags |= 0x0100u;
                if (!g_decl->array_bounds_spec.empty()) {
                    apply_decl_array_bounds(g_decl->array_bounds_spec, v);
                }
                if (!g_decl->remark.empty()) {
                    v.remark = g_decl->remark;
                    v.hadRemarkField = true;
                }
                const size_t gidx = proj.program.globals.size();
                ctx.line_to_global[sidx][ln.line_no] = gidx;
                smap.add_symbol(v.id, loc);
                smap.add_declaration("global:" + v.name, loc);
                ctx.out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::GlobalVariable, 0u, 0u, static_cast<uint32_t>(gidx), loc});
                proj.program.globals.push_back(std::move(v));
                continue;
            }

            if (const auto dll_decl = parse_dll_command_line(t)) {
                if (dll_decl->name.empty()) continue;
                eobjparse::sections::DllCommand cmd;
                cmd.id = ctx.alloc_id(edk::ids::kKindDllCommand);
                cmd.name = dll_decl->name;
                if (dll_decl->is_inline_6col) {
                    cmd.library = dll_decl->library;
                    cmd.api = dll_decl->api;
                }
                if (dll_decl->is_public) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                cmd.remark = dll_decl->remark;
                const size_t didx = proj.program.dllCommands.size();
                ctx.line_to_dll[sidx][ln.line_no] = didx;
                smap.add_symbol(cmd.id, loc);
                smap.add_declaration("dll:" + cmd.name, loc);
                proj.program.dllCommands.push_back(std::move(cmd));
                continue;
            }

            if (const auto res_decl = parse_resource_constant_line(t)) {
                if (res_decl->name.empty()) continue;
                const edk::ids::ResourceKind rkind = res_decl->kind;
                uint32_t prefix = edk::ids::kScopeVariable | edk::ids::kKindResource;
                if (rkind == edk::ids::ResourceKind::Picture) {
                    prefix = (2u << 28u) | edk::ids::kKindResource;
                } else if (rkind == edk::ids::ResourceKind::Sound) {
                    prefix = (3u << 28u) | edk::ids::kKindResource;
                }
                eobjparse::sections::ResourceConstant rc;
                rc.id = ctx.alloc_id(prefix);
                rc.kind = rkind;
                rc.name = res_decl->name;
                rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Empty;
                rc.complete = true;
                const bool is_binary_res =
                    (rkind == edk::ids::ResourceKind::Picture || rkind == edk::ids::ResourceKind::Sound);
                if (res_decl->has_value) {
                    rc.decodedValue = parse_decl_constant_literal(res_decl->raw_value, rkind);
                    if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
                        rc.decodedValue.text.starts_with("@file:")) {
                        const std::string asset_rel = normalize_posix_path(rc.decodedValue.text.substr(6));
                        if (!is_safe_project_rel_path(asset_rel)) {
                            if (ctx.opts.strict_assets) ctx.out.ok = false;
                            ctx.out.diagnostics.push_back(EzDiagnostic{
                                loc,
                                ctx.opts.strict_assets ? "E2204" : "W2002",
                                "不安全的资源文件路径: " + asset_rel,
                                ctx.opts.strict_assets,
                            });
                        } else {
                            std::string aerr;
                            if (is_binary_res) {
                                if (read_binary_file(ctx.root_dir / utf8_to_fs_path(asset_rel),
                                                     rc.decodedValue.binary, &aerr)) {
                                    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                                    rc.rawValue = eobjparse::sections::EncodeConstantValue(
                                        rc.decodedValue, eobjparse::text::Charset::Utf8);
                                } else {
                                    if (ctx.opts.strict_assets) ctx.out.ok = false;
                                    ctx.out.diagnostics.push_back(EzDiagnostic{
                                        loc, ctx.opts.strict_assets ? "E2204" : "W2002", aerr, ctx.opts.strict_assets});
                                }
                            } else {
                                std::string loaded_txt;
                                if (read_text_file(ctx.root_dir / utf8_to_fs_path(asset_rel), loaded_txt, &aerr)) {
                                    std::string_view sv = strip_bom(loaded_txt);
                                    if (!is_valid_utf8_text(sv)) {
                                        // 兼容旧版导入写出的 GBK 文本常量资产：按 GBK 转回 UTF-8 再使用
                                        rc.decodedValue.text = eobjparse::text::GbkToUtf8(sv);
                                    } else {
                                        rc.decodedValue.text = std::string(sv);
                                    }
                                    rc.type |= eobjparse::sections::kConstantLongTextFlag;
                                } else {
                                    if (ctx.opts.strict_assets) ctx.out.ok = false;
                                    ctx.out.diagnostics.push_back(EzDiagnostic{
                                        loc, ctx.opts.strict_assets ? "E2204" : "W2002", aerr, ctx.opts.strict_assets});
                                }
                            }
                        }
                    } else if (is_binary_res && ctx.opts.strict_assets) {
                        ctx.out.ok = false;
                        ctx.out.diagnostics.push_back(EzDiagnostic{
                            loc, "E2204", "资源 \"" + rc.name + "\" 必须使用 @file: 引用", true});
                    }
                } else if (is_binary_res && ctx.opts.strict_assets) {
                    ctx.out.ok = false;
                    ctx.out.diagnostics.push_back(EzDiagnostic{
                        loc, "E2204", "资源 \"" + rc.name + "\" 必须使用 @file: 引用", true});
                }
                if (is_binary_res) {
                    if (rc.decodedValue.kind != eobjparse::sections::ConstantValue::Kind::Binary) {
                        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                        rc.decodedValue.binary.clear();
                    }
                    if (rc.rawValue.empty()) {
                        rc.rawValue = eobjparse::sections::EncodeConstantValue(
                            rc.decodedValue, eobjparse::text::Charset::Utf8);
                    }
                } else {
                    rc.rawValue = eobjparse::sections::EncodeConstantValue(
                        rc.decodedValue, eobjparse::text::Charset::Utf8);
                }
                if (res_decl->is_public) rc.type |= eobjparse::sections::kConstantPublicFlag;
                rc.remark = res_decl->remark;
                proj.resource.present = true;
                smap.add_symbol(rc.id, loc);
                smap.add_declaration("const:" + rc.name, loc);
                proj.resource.constants.push_back(std::move(rc));
                continue;
            }
        }
    }
}

} // namespace easy_lang::ez_detail
