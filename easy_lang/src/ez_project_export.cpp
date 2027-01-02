#include "ez_project_internal.hpp"
#include "easy_lang/decl_line.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>

namespace easy_lang {

namespace ez_proj_detail {

// Built-in E-Language Type Mapping

std::string type_name_from_id(uint32_t type_id, const eobjparse::Project& proj) {
    if (type_id == 0u) return {};
    using SDT = edk::abi::SystemDataType;
    switch (static_cast<SDT>(type_id)) {
        case SDT::Byte:         return "字节型";
        case SDT::Short:        return "短整数型";
        case SDT::Int:          return "整数型";
        case SDT::Int64:        return "长整数型";
        case SDT::Float:        return "小数型";
        case SDT::Double:       return "双精度小数型";
        case SDT::Bool:         return "逻辑型";
        case SDT::DateTime:     return "日期时间型";
        case SDT::SubPtr:       return "子程序指针";
        case SDT::Text:         return "文本型";
        case SDT::Bin:          return "字节集";
        case SDT::All:          return "通用型";
        case SDT::Statement:    return "条件语句型";
        case SDT::UInt16:       return "短正整数型";
        case SDT::UInt32:       return "正整数型";
        case SDT::UInt64:       return "长正整数型";
        case SDT::PlatformInt:  return "平台整数型";
        case SDT::PlatformUInt: return "平台正整数型";
        default: break;
    }
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.id == type_id) return dt.name;
    }
    for (const auto& a : proj.program.assemblies) {
        if (a.id == type_id) return a.name;
    }
    return "整数型";
}

std::string format_constant_literal(const eobjparse::sections::ConstantValue& cv) {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    switch (cv.kind) {
        case Kind::Boolean:
            return cv.booleanRaw != 0 ? "真" : "假";
        case Kind::Number: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.number;
            return oss.str();
        }
        case Kind::UInt64:
            return std::to_string(cv.uint64Value);
        case Kind::Text:
            return "“" + cv.text + "”";
        case Kind::DateTime: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.dateTime;
            return oss.str();
        }
        case Kind::Empty:
        case Kind::Raw:
        case Kind::Binary:
        default:
            return {};
    }
}

void emit_extended_attrs_for(std::ostringstream& out,
                             const eobjparse::sections::ExtendedAttributes& attrs,
                             uint32_t target_id,
                             uint32_t owner_id,
                             std::string_view indent) {
    for (const auto& attr : attrs.entries) {
        if (attr.targetId == target_id && attr.ownerId == owner_id) {
            out << indent << ".属性 @" << attr.name;
            if (!attr.value.empty()) {
                out << ", " << attr.value;
            }
            out << "\n";
        }
    }
}

} // namespace ez_proj_detail

// 6. Deterministic Skeleton Exporter

std::vector<EzExportedFile> format_ez_project_skeleton(
    const eobjparse::Project& proj,
    const EzManifest* manifest_override) {
    using namespace ez_proj_detail;

    std::vector<EzExportedFile> files;

    // 1. <name>.eproj
    EzManifest manifest;
    if (manifest_override) {
        manifest = *manifest_override;
        manifest.standard = std::string(
            normalize_project_standard(manifest.standard).value_or(kCanonicalProjectStandard));
    } else {
        manifest.standard = std::string(kCanonicalProjectStandard);
        manifest.edition = LanguageEdition::Easy26;
        manifest.name = proj.userInfo.programName.empty() ? "EasyProject" : proj.userInfo.programName;
        manifest.target = proj.hasSystemInfo ? proj.systemInfo.target
                                             : eobjparse::sections::CompileTarget::UniversalApp;
        manifest.version = EzVersion{
            proj.userInfo.major, proj.userInfo.minor, proj.userInfo.build, proj.userInfo.revision};
        manifest.metadata.author = proj.userInfo.author;
        manifest.metadata.email = proj.userInfo.email;
        manifest.metadata.homepage = proj.userInfo.homepage;
        manifest.metadata.copyright = proj.userInfo.copyright;
        manifest.metadata.description = proj.userInfo.programDescription;
        manifest.metadata.debug_args = proj.program.debugCommand;
        if (const auto* main_h = proj.program.FindHandler(proj.program.mainMethod)) {
            manifest.entry.subprogram = main_h->name;
        }
        for (const auto& lib : proj.program.libraries) {
            EzLibraryRef lr;
            lr.stem = lib.file.empty() ? lib.name : lib.file;
            lr.guid = lib.guid;
            if (lib.major > 0 || lib.minor > 0) {
                lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
        }
        if (proj.compileConditions.present) {
            if (const std::string* act = proj.compileConditions.ActiveLabel()) {
                manifest.conditions.active = *act;
            }
            for (size_t i = 0; i < proj.compileConditions.labels.size(); ++i) {
                EzConditionProfile cp;
                cp.label = proj.compileConditions.labels[i];
                if (i < proj.compileConditions.macros.size()) {
                    std::string_view ml = proj.compileConditions.macros[i];
                    size_t pos = 0;
                    while (pos < ml.size()) {
                        size_t comma = ml.find(',', pos);
                        if (comma == std::string_view::npos) comma = ml.size();
                        const std::string_view m = trim_sv(ml.substr(pos, comma - pos));
                        if (!m.empty()) cp.macros.emplace_back(m);
                        pos = (comma < ml.size()) ? (comma + 1) : ml.size();
                    }
                }
                manifest.conditions.profiles.push_back(std::move(cp));
            }
        }
    }
    const std::string src_dir = manifest.effective_source_dir();
    const std::string forms_dir = manifest.effective_forms_dir();
    files.push_back(EzExportedFile{
        default_eproj_filename(manifest.name), EzFileKind::Unknown, write_ez_manifest(manifest, true)});

    // 2. Assemblies (Ordinary -> <src_dir>/<name>.ez, Class -> <src_dir>/<name>.cls.ez, Window -> <forms_dir>/<stem>.win.ez)
    std::vector<const eobjparse::sections::Assembly*> sorted_asms;
    sorted_asms.reserve(proj.program.assemblies.size());
    for (const auto& a : proj.program.assemblies) sorted_asms.push_back(&a);
    std::sort(sorted_asms.begin(), sorted_asms.end(),
              [](const auto* a, const auto* b) { return a->name < b->name; });

    for (const auto* a : sorted_asms) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        if (a->IsClass()) {
            ClassHeaderDecl cls_hdr;
            cls_hdr.name = a->name;
            if (a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu) {
                cls_hdr.base_class = type_name_from_id(a->baseClass, proj);
            }
            cls_hdr.is_public = a->IsPublicClass();
            cls_hdr.remark = a->remark;
            out << format_class_header_line(cls_hdr) << "\n";
        } else {
            AssemblyHeaderDecl asm_hdr;
            asm_hdr.name = a->name;
            asm_hdr.remark = a->remark;
            out << format_assembly_header_line(asm_hdr) << "\n";
        }
        emit_extended_attrs_for(out, proj.extendedAttributes, a->id, 0, "    ");

        for (const auto& v : a->variableList) {
            out << ".程序集变量 " << v.name << ", " << type_name_from_id(v.type, proj)
                << ", " << ((v.flags & 0x0100u) ? "公开" : "")
                << ", " << format_decl_array_bounds(v);
            if (!v.remark.empty()) out << ", " << v.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, v.id, a->id, "    ");
        }

        for (const uint32_t hid : a->members) {
            const auto* h = proj.program.FindHandler(hid);
            if (!h) continue;
            out << "\n.子程序 " << h->name << ", " << type_name_from_id(h->resultType, proj)
                << ", " << (h->IsPublic() ? "公开" : "");
            if (!h->remark.empty()) out << ", " << h->remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, h->id, 0, "    ");

            for (const auto& p : h->argumentVariables) {
                std::string mods;
                if (p.flags & 0x02u) mods += "参考";
                if (p.flags & 0x04u) { if (!mods.empty()) mods += " "; mods += "可空"; }
                if (p.flags & 0x08u) { if (!mods.empty()) mods += " "; mods += "数组"; }
                out << ".参数 " << p.name << ", " << type_name_from_id(p.type, proj)
                    << ", " << mods;
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, h->id, "    ");
            }

            for (const auto& l : h->localVariables) {
                out << ".局部变量 " << l.name << ", " << type_name_from_id(l.type, proj)
                    << ", " << ((l.flags & 0x01u) ? "静态" : "")
                    << ", " << format_decl_array_bounds(l);
                if (!l.remark.empty()) out << ", " << l.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, l.id, h->id, "    ");
            }
        }

        std::string rel;
        EzFileKind kind = EzFileKind::Assembly;
        if (a->IsClass()) {
            rel = src_dir + "/" + a->name + ".cls.ez";
            kind = EzFileKind::Class;
        } else if (a->IsWindow()) {
            rel = forms_dir + "/" + strip_window_assembly_prefix(a->name) + ".win.ez";
            kind = EzFileKind::WindowAssembly;
        } else {
            rel = src_dir + "/" + a->name + ".ez";
            kind = EzFileKind::Assembly;
        }
        files.push_back(EzExportedFile{std::move(rel), kind, out.str()});
    }

    // 3. Globals -> <src_dir>/globals.global.ez
    if (!proj.program.globals.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& g : proj.program.globals) {
            out << ".全局变量 " << g.name << ", " << type_name_from_id(g.type, proj)
                << ", " << ((g.flags & 0x0100u) ? "公开" : "")
                << ", " << format_decl_array_bounds(g);
            if (!g.remark.empty()) out << ", " << g.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, g.id, 0, "    ");
        }
        files.push_back(EzExportedFile{src_dir + "/globals.global.ez", EzFileKind::Globals, out.str()});
    }

    // 4. DataTypes -> <src_dir>/types.type.ez
    if (!proj.program.dataTypes.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dataTypes.size(); ++i) {
            const auto& dt = proj.program.dataTypes[i];
            if (i > 0) out << "\n";
            out << ".数据类型 " << dt.name << ", " << ((dt.flags & 0x01u) ? "公开" : "");
            if (!dt.remark.empty()) out << ", " << dt.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, dt.id, 0, "    ");
            for (const auto& m : dt.memberList) {
                out << "    .成员 " << m.name << ", " << type_name_from_id(m.type, proj)
                    << ", " << ((m.flags & 0x01u) ? "传址" : "")
                    << ", " << format_decl_array_bounds(m);
                if (!m.remark.empty()) out << ", " << m.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, m.id, dt.id, "        ");
            }
        }
        files.push_back(EzExportedFile{src_dir + "/types.type.ez", EzFileKind::DataTypes, out.str()});
    }

    // 5. Constants / Resources -> <src_dir>/consts.const.ez
    if (!proj.resource.constants.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& rc : proj.resource.constants) {
            const char* kw = ".常量";
            if (rc.kind == edk::ids::ResourceKind::Picture) kw = ".图片";
            else if (rc.kind == edk::ids::ResourceKind::Sound) kw = ".声音";
            out << kw << " " << rc.name << ", " << format_constant_literal(rc.decodedValue)
                << ", " << (eobjparse::sections::IsConstantPublic(rc.type) ? "公开" : "");
            if (!rc.remark.empty()) out << ", " << rc.remark;
            out << "\n";
        }
        files.push_back(EzExportedFile{src_dir + "/consts.const.ez", EzFileKind::Constants, out.str()});
    }

    // 6. External Native Library Commands -> <src_dir>/extern.extern.ez
    if (!proj.program.dllCommands.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dllCommands.size(); ++i) {
            const auto& cmd = proj.program.dllCommands[i];
            if (i > 0) out << "\n";
            out << ".DLL命令 " << cmd.name << ", " << type_name_from_id(cmd.returnType, proj)
                << ", " << (cmd.IsPublic() ? "公开" : "");
            if (!cmd.remark.empty()) out << ", " << cmd.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, cmd.id, 0, "    ");
            if (!cmd.library.empty()) out << "    .DLL库 " << cmd.library << "\n";
            if (!cmd.api.empty())     out << "    .DLL入口 " << cmd.api << "\n";
            for (const auto& p : cmd.parameterList) {
                out << "    .DLL参数 " << p.name << ", " << type_name_from_id(p.type, proj)
                    << ", " << ((p.flags & 0x02u) ? "传址" : "")
                    << ", " << ((p.flags & 0x08u) ? "数组" : "");
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, cmd.id, "        ");
            }
        }
        files.push_back(EzExportedFile{src_dir + "/extern.extern.ez", EzFileKind::ExternalLibrary, out.str()});
    }

    std::sort(files.begin(), files.end(),
              [](const EzExportedFile& a, const EzExportedFile& b) { return a.rel_path < b.rel_path; });
    return files;
}

bool write_ez_project_skeleton(const std::filesystem::path& root_dir,
                               const eobjparse::Project& project,
                               const EzManifest* manifest_override,
                               std::string* error) {
    const auto files = format_ez_project_skeleton(project, manifest_override);
    for (const auto& f : files) {
        const auto dst = root_dir / utf8_to_fs_path(f.rel_path);
        if (!ez_proj_detail::write_text_file(dst, f.content, error)) {
            return false;
        }
    }
    return true;
}

} // namespace easy_lang
