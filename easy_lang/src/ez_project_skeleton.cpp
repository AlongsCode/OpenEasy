#include "ez_project_internal.hpp"

#include "easy_lang/decl_line.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>
#include <unordered_map>

namespace easy_lang {

namespace {

struct LineInfo {
    uint32_t line_no = 1;
    uint32_t first_col = 1;
    std::string_view trimmed;
};

std::vector<LineInfo> split_source_lines(std::string_view content) {
    using namespace ez_proj_detail;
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
           trimmed.starts_with("\xE2\x80\x98") || trimmed.starts_with("\xE2\x80\x99");
}

void populate_project_metadata(const EzManifest& manifest, eobjparse::Project& proj) {
    using namespace ez_proj_detail;

    proj.hasSystemInfo = true;
    proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
    proj.systemInfo.target = manifest.target;
    proj.systemInfo.fileType =
        (manifest.target == eobjparse::sections::CompileTarget::WindowsModule ||
         manifest.target == eobjparse::sections::CompileTarget::LinuxModule)
            ? eobjparse::sections::FileType::Module
            : eobjparse::sections::FileType::Source;

    proj.hasUserInfo = true;
    proj.userInfo.programName = manifest.name;
    proj.userInfo.programDescription = manifest.metadata.description;
    proj.userInfo.author = manifest.metadata.author;
    proj.userInfo.email = manifest.metadata.email;
    proj.userInfo.homepage = manifest.metadata.homepage;
    proj.userInfo.copyright = manifest.metadata.copyright;
    proj.userInfo.major = manifest.version.major;
    proj.userInfo.minor = manifest.version.minor;
    proj.userInfo.build = manifest.version.build;
    proj.userInfo.revision = manifest.version.revision;

    proj.hasProgram = true;
    proj.program.debugCommand = manifest.metadata.debug_args;

    // Libraries (real project dependencies ONLY; ensure core slot 0 "ert" is present).
    bool has_ert = false;
    for (const auto& lib : manifest.libraries) {
        if (to_lower_ascii(lib.stem) == "ert" || to_lower_ascii(lib.stem) == "krnln") {
            has_ert = true;
            break;
        }
    }
    auto push_lib = [&](const EzLibraryRef& ref) {
        eobjparse::sections::LibraryDescriptor desc;
        desc.file = ref.stem;
        desc.guid = ref.guid;
        desc.name = ref.stem;
        desc.wellFormed = true;
        if (!ref.min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(ref.min_version, lv)) {
                desc.major = lv.major;
                desc.minor = lv.minor;
            }
        }
        desc.raw = eobjparse::sections::FormatLibraryDescriptor(desc);
        proj.program.libraries.push_back(std::move(desc));
    };
    if (!has_ert) {
        push_lib(EzLibraryRef{"ert", "", "", false});
    }
    for (const auto& lib : manifest.libraries) {
        push_lib(lib);
    }

    if (!manifest.conditions.empty()) {
        proj.compileConditions.present = true;
        proj.compileConditions.activeIndex = -1;
        for (size_t i = 0; i < manifest.conditions.profiles.size(); ++i) {
            const auto& p = manifest.conditions.profiles[i];
            proj.compileConditions.labels.push_back(p.label);
            std::string joined;
            for (size_t j = 0; j < p.macros.size(); ++j) {
                if (j > 0) joined.push_back(',');
                joined += p.macros[j];
            }
            proj.compileConditions.macros.push_back(std::move(joined));
            if (p.label == manifest.conditions.active) {
                proj.compileConditions.activeIndex = static_cast<int32_t>(i);
            }
        }
    }
}

} // namespace

// 5. Two-Pass Declaration Skeleton Loader

EzSkeletonResult parse_ez_declarations(
    const EzManifest& manifest,
    const std::vector<EzSourceInput>& sources,
    const std::vector<EzUiInput>& ui_files) {
    using namespace ez_proj_detail;

    EzSkeletonResult res;
    auto& proj = res.project;
    auto& smap = res.source_map;

    populate_project_metadata(manifest, proj);

    // Deterministic sequential ID allocator
    uint32_t next_seq = 1u;
    auto alloc_id = [&](uint32_t high_prefix) -> uint32_t {
        return (high_prefix & edk::ids::kHighByteMask) | (next_seq++ & edk::ids::kLow24Mask);
    };

    // Sort source indices deterministically by normalized rel_path
    std::vector<size_t> ordered_src(sources.size());
    for (size_t i = 0; i < sources.size(); ++i) ordered_src[i] = i;
    std::sort(ordered_src.begin(), ordered_src.end(), [&](size_t a, size_t b) {
        return normalize_posix_path(sources[a].rel_path) < normalize_posix_path(sources[b].rel_path);
    });

    // Symbol lookup tables populated in Pass 1 for Pass 2 resolution
    std::unordered_map<std::string, uint32_t> user_type_ids; // DataType & Class names -> ID
    std::unordered_map<std::string, uint32_t> class_ids;
    std::unordered_map<std::string, size_t> form_index_by_name;
    std::unordered_map<size_t, std::vector<LineInfo>> cached_lines;

    // Register UI forms first so WindowAssembly can link against them
    std::vector<size_t> ordered_ui(ui_files.size());
    for (size_t i = 0; i < ui_files.size(); ++i) ordered_ui[i] = i;
    std::sort(ordered_ui.begin(), ordered_ui.end(), [&](size_t a, size_t b) {
        return normalize_posix_path(ui_files[a].rel_path) < normalize_posix_path(ui_files[b].rel_path);
    });
    for (const size_t idx : ordered_ui) {
        const auto& ui = ui_files[idx];
        const std::string rel = normalize_posix_path(ui.rel_path);
        const std::string fname = ui.stem.empty() ? ez_file_stem(rel) : ui.stem;
        if (form_index_by_name.contains(fname)) continue;
        eobjparse::sections::Form form;
        form.id = alloc_id(edk::ids::kKindForm);
        form.name = fname;
        proj.resource.present = true;
        form_index_by_name[fname] = proj.resource.forms.size();
        proj.resource.forms.push_back(std::move(form));
        const SourceLocation loc{rel, 1, 1};
        smap.add_symbol(proj.resource.forms.back().id, loc);
        smap.add_declaration("form:" + fname, loc);
    }

    // Per-file line-level Pass 1 discovery tracking
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_asm;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_handler;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dt;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_global;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dll;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_const;

    // PASS 1: Discover all top-level declarations and allocate deterministic IDs
    for (const size_t sidx : ordered_src) {
        const auto& src = sources[sidx];
        const std::string rel = normalize_posix_path(src.rel_path);
        const EzFileKind fkind = (src.kind != EzFileKind::Unknown) ? src.kind : classify_ez_file(rel);
        auto lines = split_source_lines(src.content);

        size_t cur_asm_idx = std::string::npos;

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (const auto asm_hdr = parse_assembly_header_line(t)) {
                const std::string name = !asm_hdr->name.empty() ? asm_hdr->name : ez_file_stem(rel);

                uint32_t kind_prefix = edk::ids::kKindAssembly; // 0x09 Ordinary
                if (asm_hdr->explicit_class || fkind == EzFileKind::Class) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u; // 0x49
                } else if (fkind == EzFileKind::WindowAssembly || name.starts_with("窗口程序集_")) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u; // 0x19
                }

                eobjparse::sections::Assembly a;
                a.id = alloc_id(kind_prefix);
                a.name = name;
                if (a.IsClass()) {
                    if (const auto cls_hdr = parse_class_header_line(t, true)) {
                        if (cls_hdr->is_public) a.classFlags |= 1u;
                        a.remark = cls_hdr->remark;
                    }
                } else {
                    a.remark = asm_hdr->remark;
                }

                if (a.IsWindow()) {
                    const std::string form_stem = strip_window_assembly_prefix(a.name);
                    if (auto fit = form_index_by_name.find(form_stem); fit != form_index_by_name.end()) {
                        proj.resource.forms[fit->second].record.assemblyId = a.id;
                        a.owner = proj.resource.forms[fit->second].id;
                    }
                }

                cur_asm_idx = proj.program.assemblies.size();
                line_to_asm[sidx][ln.line_no] = cur_asm_idx;
                if (a.IsClass()) {
                    if (const auto dup_it = user_type_ids.find(a.name); dup_it != user_type_ids.end()) {
                        std::string msg = "重复定义类或与已有数据类型重名: \"" + a.name + "\"";
                        if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                            msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                        }
                        res.ok = false;
                        res.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    } else {
                        user_type_ids[a.name] = a.id;
                        class_ids[a.name] = a.id;
                    }
                }
                smap.add_symbol(a.id, loc);
                smap.add_declaration("assembly:" + a.name, loc);
                proj.program.assemblies.push_back(std::move(a));
                continue;
            }

            if (const auto sub_hdr = parse_sub_header_line(t)) {
                if (sub_hdr->name.empty()) continue;

                // Ensure an implicit assembly exists if file omitted .程序集 header.
                if (cur_asm_idx == std::string::npos) {
                    eobjparse::sections::Assembly a;
                    const uint32_t prefix =
                        (fkind == EzFileKind::Class)
                            ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u)
                            : (fkind == EzFileKind::WindowAssembly
                                   ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u)
                                   : edk::ids::kKindAssembly);
                    a.id = alloc_id(prefix);
                    a.name = ez_file_stem(rel);
                    cur_asm_idx = proj.program.assemblies.size();
                    smap.add_symbol(a.id, SourceLocation{rel, 1, 1});
                    smap.add_declaration("assembly:" + a.name, SourceLocation{rel, 1, 1});
                    proj.program.assemblies.push_back(std::move(a));
                }

                eobjparse::sections::Handler h;
                h.id = alloc_id(edk::ids::kKindSubprogram);
                h.assembly = proj.program.assemblies[cur_asm_idx].id;
                h.name = sub_hdr->name;
                if (sub_hdr->is_public) h.flags |= 0x08u;
                if (proj.program.assemblies[cur_asm_idx].IsWindow() && h.name.starts_with("_")) {
                    h.flags |= 0x04u;
                }
                h.remark = sub_hdr->remark;

                const size_t hidx = proj.program.handlers.size();
                line_to_handler[sidx][ln.line_no] = hidx;
                proj.program.assemblies[cur_asm_idx].members.push_back(h.id);
                smap.set_handler(h.id, h.name, loc);
                smap.add_symbol(h.id, loc);
                smap.add_declaration("handler:" + proj.program.assemblies[cur_asm_idx].name + "." + h.name, loc);
                proj.program.handlers.push_back(std::move(h));
                continue;
            }

            if (const auto dt_hdr = parse_datatype_header_line(t)) {
                if (dt_hdr->name.empty()) continue;
                if (const auto dup_it = user_type_ids.find(dt_hdr->name); dup_it != user_type_ids.end()) {
                    std::string msg = "重复定义自定义数据类型或与已有类重名: \"" + dt_hdr->name + "\"";
                    if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                        msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                    }
                    res.ok = false;
                    res.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    continue;
                }
                eobjparse::sections::DataType dt;
                dt.id = alloc_id(edk::ids::kKindDataType);
                dt.name = dt_hdr->name;
                if (dt_hdr->is_public) dt.flags |= 0x01u;
                dt.remark = dt_hdr->remark;
                const size_t dtidx = proj.program.dataTypes.size();
                line_to_dt[sidx][ln.line_no] = dtidx;
                user_type_ids[dt.name] = dt.id;
                smap.add_symbol(dt.id, loc);
                smap.add_declaration("datatype:" + dt.name, loc);
                proj.program.dataTypes.push_back(std::move(dt));
                continue;
            }

            if (const auto g_decl = parse_global_var_line(t)) {
                if (g_decl->name.empty()) continue;
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = alloc_id(edk::ids::kKindVariable);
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
                line_to_global[sidx][ln.line_no] = gidx;
                smap.add_symbol(v.id, loc);
                smap.add_declaration("global:" + v.name, loc);
                proj.program.globals.push_back(std::move(v));
                continue;
            }

            if (const auto dll_decl = parse_dll_command_line(t)) {
                if (dll_decl->name.empty()) continue;
                eobjparse::sections::DllCommand cmd;
                cmd.id = alloc_id(edk::ids::kKindDllCommand);
                cmd.name = dll_decl->name;
                if (dll_decl->is_inline_6col) {
                    cmd.library = dll_decl->library;
                    cmd.api = dll_decl->api;
                }
                if (dll_decl->is_public) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                cmd.remark = dll_decl->remark;
                const size_t didx = proj.program.dllCommands.size();
                line_to_dll[sidx][ln.line_no] = didx;
                smap.add_symbol(cmd.id, loc);
                smap.add_declaration("dll:" + cmd.name, loc);
                proj.program.dllCommands.push_back(std::move(cmd));
                continue;
            }

            if (const auto res_decl = parse_resource_constant_line(t)) {
                if (res_decl->name.empty()) continue;
                const edk::ids::ResourceKind rkind = res_decl->kind;
                uint32_t prefix = edk::ids::kKindResource; // 0x08
                if (rkind == edk::ids::ResourceKind::Picture) {
                    prefix = 0x28000000u;
                } else if (rkind == edk::ids::ResourceKind::Sound) {
                    prefix = 0x38000000u;
                }
                eobjparse::sections::ResourceConstant rc;
                rc.id = alloc_id(prefix);
                rc.kind = rkind;
                rc.name = res_decl->name;
                rc.complete = true;
                if (res_decl->has_value) {
                    rc.decodedValue = parse_decl_constant_literal(res_decl->raw_value, rkind);
                }
                if (res_decl->is_public) rc.type |= eobjparse::sections::kConstantPublicFlag;
                rc.remark = res_decl->remark;
                proj.resource.present = true;
                const size_t cidx = proj.resource.constants.size();
                line_to_const[sidx][ln.line_no] = cidx;
                smap.add_symbol(rc.id, loc);
                smap.add_declaration("const:" + rc.name, loc);
                proj.resource.constants.push_back(std::move(rc));
                continue;
            }
        }

        cached_lines[sidx] = std::move(lines);
    }

    auto resolve_type = [&](std::string_view type_name, const SourceLocation& loc, bool allow_empty) -> uint32_t {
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
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            loc,
            "E2001",
            "未知数据类型: \"" + std::string(type_name) + "\"",
            true,
        });
        return 0u;
    };

    // PASS 2: Resolve all types, members, params, locals, DLL details, attributes, statements
    for (const size_t sidx : ordered_src) {
        const auto& src = sources[sidx];
        const std::string rel = normalize_posix_path(src.rel_path);
        const auto& lines = cached_lines[sidx];

        size_t cur_asm_idx = std::string::npos;
        size_t cur_handler_idx = std::string::npos;
        size_t cur_dt_idx = std::string::npos;
        size_t cur_dll_idx = std::string::npos;
        uint32_t stmt_seq = 0;

        uint32_t last_attr_target = 0;
        uint32_t last_attr_owner = 0;
        eobjparse::sections::AttrTargetKind last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (starts_with_decl_directive(t, ".版本") || starts_with_decl_directive(t, ".支持库")) continue;

            if (const auto attr_decl = parse_attr_directive_line(t)) {
                if (last_attr_target == 0 || attr_decl->name.empty()) continue;
                eobjparse::sections::ExtendedAttribute attr;
                attr.targetId = last_attr_target;
                attr.ownerId = last_attr_owner;
                attr.targetKind = last_attr_kind;
                attr.name = attr_decl->name;
                attr.value = attr_decl->value;
                proj.extendedAttributes.present = true;
                proj.extendedAttributes.Add(std::move(attr));
                continue;
            }

            if (parse_assembly_header_line(t).has_value()) {
                cur_handler_idx = std::string::npos;
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = line_to_asm[sidx].find(ln.line_no);
                if (it != line_to_asm[sidx].end()) {
                    cur_asm_idx = it->second;
                    auto& a = proj.program.assemblies[cur_asm_idx];
                    if (a.IsClass()) {
                        if (const auto cls_hdr = parse_class_header_line(t, true);
                            cls_hdr && !cls_hdr->base_class.empty()) {
                            if (auto cit = class_ids.find(cls_hdr->base_class); cit != class_ids.end()) {
                                a.baseClass = cit->second;
                            } else {
                                res.ok = false;
                                res.diagnostics.push_back(EzDiagnostic{
                                    loc, "E2002", "未知基类: \"" + cls_hdr->base_class + "\"", true});
                            }
                        }
                    }
                    last_attr_target = a.id;
                    last_attr_owner = 0;
                    last_attr_kind = a.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                                 : eobjparse::sections::AttrTargetKind::Assembly;
                }
                continue;
            }

            if (cur_asm_idx != std::string::npos) {
                if (const auto var_decl = parse_assembly_var_line(t)) {
                    if (var_decl->name.empty()) continue;
                    auto& a = proj.program.assemblies[cur_asm_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = alloc_id(edk::ids::kKindAssemblyVariable);
                    v.name = var_decl->name;
                    v.type = resolve_type(var_decl->type_name, loc, false);
                    if (var_decl->is_public) v.flags |= 0x0100u;
                    if (!var_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(var_decl->array_bounds_spec, v);
                    }
                    if (!var_decl->remark.empty()) {
                        v.remark = var_decl->remark;
                        v.hadRemarkField = true;
                    }
                    last_attr_target = v.id;
                    last_attr_owner = a.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
                    smap.add_symbol(v.id, loc);
                    a.variableList.push_back(std::move(v));
                    continue;
                }
            }

            if (const auto sub_hdr = parse_sub_header_line(t)) {
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                stmt_seq = 0;
                auto it = line_to_handler[sidx].find(ln.line_no);
                if (it != line_to_handler[sidx].end()) {
                    cur_handler_idx = it->second;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    if (!sub_hdr->return_type.empty()) {
                        h.resultType = resolve_type(sub_hdr->return_type, loc, true);
                    }
                    last_attr_target = h.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Handler;
                }
                continue;
            }

            if (cur_handler_idx != std::string::npos) {
                if (const auto param_decl = parse_param_line(t)) {
                    if (param_decl->name.empty()) continue;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                    v.name = param_decl->name;
                    v.type = resolve_type(param_decl->type_name, loc, false);
                    if (param_decl->by_ref) v.flags |= 0x02u;
                    if (param_decl->optional) v.flags |= 0x04u;
                    if (param_decl->is_array) v.flags |= 0x08u;
                    if (!param_decl->remark.empty()) {
                        v.remark = param_decl->remark;
                        v.hadRemarkField = true;
                    }
                    last_attr_target = v.id;
                    last_attr_owner = h.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
                    h.argumentVariables.push_back(std::move(v));
                    continue;
                }

                if (const auto local_decl = parse_local_var_line(t)) {
                    if (local_decl->name.empty()) continue;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                    v.name = local_decl->name;
                    v.type = resolve_type(local_decl->type_name, loc, false);
                    if (local_decl->is_static) v.flags |= 0x01u;
                    if (!local_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(local_decl->array_bounds_spec, v);
                    }
                    if (!local_decl->remark.empty()) {
                        v.remark = local_decl->remark;
                        v.hadRemarkField = true;
                    }
                    last_attr_target = v.id;
                    last_attr_owner = h.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
                    h.localVariables.push_back(std::move(v));
                    continue;
                }
            }

            if (parse_datatype_header_line(t).has_value()) {
                cur_handler_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = line_to_dt[sidx].find(ln.line_no);
                if (it != line_to_dt[sidx].end()) {
                    cur_dt_idx = it->second;
                    last_attr_target = proj.program.dataTypes[cur_dt_idx].id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DataType;
                } else {
                    cur_dt_idx = std::string::npos;
                    last_attr_target = 0;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                }
                continue;
            }

            if (cur_dt_idx != std::string::npos) {
                if (const auto mem_decl = parse_datatype_member_line(t)) {
                    if (mem_decl->name.empty()) continue;
                    auto& dt = proj.program.dataTypes[cur_dt_idx];
                    const bool dup_member = std::any_of(
                        dt.memberList.begin(), dt.memberList.end(),
                        [&](const auto& existing_m) { return existing_m.name == mem_decl->name; });
                    if (dup_member) {
                        res.ok = false;
                        res.diagnostics.push_back(EzDiagnostic{
                            loc,
                            "E2004",
                            "自定义数据类型\"" + dt.name + "\"内存在重复成员名: \"" + mem_decl->name + "\"",
                            true,
                        });
                        last_attr_target = 0;
                        last_attr_owner = 0;
                        last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                        continue;
                    }
                    eobjparse::sections::Variable m;
                    m.decoded = true;
                    m.id = alloc_id(edk::ids::kScopeMember | edk::ids::kKindVariable);
                    m.name = mem_decl->name;
                    m.type = resolve_type(mem_decl->type_name, loc, false);
                    if (mem_decl->by_ref) m.flags |= 0x01u;
                    if (!mem_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(mem_decl->array_bounds_spec, m);
                    }
                    if (!mem_decl->remark.empty()) {
                        m.remark = mem_decl->remark;
                        m.hadRemarkField = true;
                    }
                    last_attr_target = m.id;
                    last_attr_owner = dt.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Member;
                    dt.memberList.push_back(std::move(m));
                    continue;
                }
            }

            if (const auto g_decl = parse_global_var_line(t)) {
                auto it = line_to_global[sidx].find(ln.line_no);
                if (it != line_to_global[sidx].end()) {
                    auto& g = proj.program.globals[it->second];
                    g.type = resolve_type(g_decl->type_name, loc, false);
                    last_attr_target = g.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Global;
                }
                continue;
            }

            if (const auto dll_decl = parse_dll_command_line(t)) {
                cur_handler_idx = std::string::npos;
                cur_dt_idx = std::string::npos;
                auto it = line_to_dll[sidx].find(ln.line_no);
                if (it != line_to_dll[sidx].end()) {
                    cur_dll_idx = it->second;
                    auto& cmd = proj.program.dllCommands[cur_dll_idx];
                    if (!dll_decl->return_type.empty()) {
                        cmd.returnType = resolve_type(dll_decl->return_type, loc, true);
                    }
                    last_attr_target = cmd.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DllCommand;
                }
                continue;
            }

            if (cur_dll_idx != std::string::npos) {
                if (const auto lib_val = parse_dll_library_line(t)) {
                    if (!lib_val->empty()) proj.program.dllCommands[cur_dll_idx].library = *lib_val;
                    continue;
                }
                if (const auto api_val = parse_dll_entry_line(t)) {
                    if (!api_val->empty()) proj.program.dllCommands[cur_dll_idx].api = *api_val;
                    continue;
                }
                if (const auto dp_decl = parse_dll_param_line(t, cur_handler_idx == std::string::npos)) {
                    if (dp_decl->name.empty()) continue;
                    auto& cmd = proj.program.dllCommands[cur_dll_idx];
                    eobjparse::sections::Variable p;
                    p.decoded = true;
                    p.id = alloc_id(edk::ids::kScopeDllParam | edk::ids::kKindVariable);
                    p.name = dp_decl->name;
                    p.type = resolve_type(dp_decl->type_name, loc, false);
                    if (dp_decl->by_ref) p.flags |= 0x02u;
                    if (dp_decl->is_array) p.flags |= 0x08u;
                    if (!dp_decl->remark.empty()) {
                        p.remark = dp_decl->remark;
                        p.hadRemarkField = true;
                    }
                    last_attr_target = p.id;
                    last_attr_owner = cmd.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DllParam;
                    cmd.parameterList.push_back(std::move(p));
                    continue;
                }
            }

            if (parse_resource_constant_line(t).has_value()) {
                last_attr_target = 0;
                continue;
            }

            // Executable statement line inside a .子程序: record statement position in SourceMap.
            if (cur_handler_idx != std::string::npos) {
                const auto& h = proj.program.handlers[cur_handler_idx];
                smap.add_statement(h.id, stmt_seq++, loc, static_cast<uint32_t>(t.size()));
            }
        }
    }

    // Finalize counts & mainMethod
    proj.program.allocatedId = next_seq;
    proj.program.storedGlobalVariableCount = static_cast<uint32_t>(proj.program.globals.size());
    for (auto& a : proj.program.assemblies) {
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
    }
    for (auto& h : proj.program.handlers) {
        h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
        h.localCount = static_cast<uint32_t>(h.localVariables.size());
    }
    for (auto& dt : proj.program.dataTypes) {
        dt.memberCount = static_cast<uint32_t>(dt.memberList.size());
    }
    for (auto& cmd : proj.program.dllCommands) {
        cmd.parameterCount = static_cast<uint32_t>(cmd.parameterList.size());
    }

    const std::string entry_sub = manifest.entry.subprogram.empty() ? "_启动子程序" : manifest.entry.subprogram;
    for (const auto& h : proj.program.handlers) {
        if (h.name == entry_sub) {
            proj.program.mainMethod = h.id;
            break;
        }
    }

    return res;
}

} // namespace easy_lang
