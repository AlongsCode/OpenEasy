#include "ec_module_core.hpp"
#include "fne_sandbox_client.hpp"
#include "libview_core.hpp"

#include <edk/abi.hpp>
#include <edk/ids.hpp>
#include <edk/lib_package.hpp>
#include <eobjparse/archive/loader.hpp>
#include <eobjparse/project.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <unordered_map>

namespace libview {

namespace {

std::string format_array_dims(const eobjparse::sections::Variable& v) {
    if (v.dimensions == 0 || v.dimensions > 200 || v.arrayBounds.empty()) return {};
    std::string out = "[";
    for (std::size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i > 0) out += ",";
        out += std::to_string(v.arrayBounds[i]);
    }
    out += "]";
    return out;
}

std::string format_double_ec(double v) {
    if (!std::isfinite(v)) return "0";
    const double r = std::round(v);
    if (std::fabs(v - r) < 1e-12 && std::fabs(r) < 9e15) {
        return std::to_string(static_cast<int64_t>(r));
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.12g", v);
    return buf;
}

std::string decode_ec_type(uint32_t dt,
                           const eobjparse::Project& proj,
                           const std::unordered_map<uint32_t, std::string>& user_names,
                           const std::unordered_map<uint32_t, int32_t>& user_type_indices,
                           const std::vector<const easy_libmeta::LibraryMeta*>& resolved_libs,
                           const easy_libmeta::LibraryMeta* win32_fallback,
                           int32_t* out_type_index = nullptr) {
    if (out_type_index) *out_type_index = -1;
    if (dt == 0u) return "无返回值";
    const uint32_t base_dt = dt & ~0x20000000u;
    if (edk::ids::IsPrimitiveDataType(base_dt)) {
        return decode_data_type_name(base_dt, nullptr);
    }
    if (edk::ids::IsUserDataType(base_dt)) {
        if (out_type_index) {
            if (auto ti = user_type_indices.find(base_dt); ti != user_type_indices.end()) {
                *out_type_index = ti->second;
            }
        }
        if (auto it = user_names.find(base_dt); it != user_names.end() && !it->second.empty()) {
            return it->second;
        }
        if (const auto* saved = proj.lostProgram.FindSavedName(base_dt); saved && !saved->name.empty()) {
            return saved->name;
        }
        char hexbuf[24]{};
        std::snprintf(hexbuf, sizeof(hexbuf), "私有类型(0x%08X)", static_cast<unsigned>(base_dt));
        return hexbuf;
    }
    // Support library data type: (lib_index_1based << 16) | type_index_1based
    const uint32_t lib_idx_1 = (base_dt >> 16) & 0x3FFFu;
    const uint32_t type_id = base_dt & 0xFFFFu;
    if (lib_idx_1 >= 1u && lib_idx_1 <= resolved_libs.size() &&
        resolved_libs[lib_idx_1 - 1u] != nullptr) {
        const auto* lm = resolved_libs[lib_idx_1 - 1u];
        if (type_id >= 1u && type_id <= lm->types.size() && !lm->types[type_id - 1u].name.empty()) {
            return lm->types[type_id - 1u].name;
        }
        // Classic krnln maps to ERT whose 1..51 Win32 GUI control types moved into win32.fne
        // (leaving unnamed placeholders at those exact ordinals in ert/lib.meta.json).
        if (win32_fallback != nullptr &&
            edk::pkg::iequals_ascii(lm->file_stem, "ert") &&
            type_id >= 1u && type_id <= win32_fallback->types.size() &&
            !win32_fallback->types[type_id - 1u].name.empty()) {
            return win32_fallback->types[type_id - 1u].name;
        }
    }
    if (lib_idx_1 >= 1u && lib_idx_1 <= proj.program.libraries.size()) {
        const auto& ld = proj.program.libraries[lib_idx_1 - 1u];
        const std::string& lref = ld.name.empty() ? ld.file : ld.name;
        return lref + ".类型#" + std::to_string(type_id);
    }
    return decode_data_type_name(base_dt, nullptr);
}

std::string escape_json_str(std::string_view sv) {
    std::string out;
    out.reserve(sv.size() + 8);
    for (unsigned char c : sv) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string build_ec_summary_json(const LoadedEcModule& m) {
    std::ostringstream ss;
    ss << "{\n";
    ss << "  \"format\": \"easy_ec_module_summary\",\n";
    ss << "  \"name\": \"" << escape_json_str(m.name) << "\",\n";
    ss << "  \"file_stem\": \"" << escape_json_str(m.file_stem) << "\",\n";
    ss << "  \"version\": \"" << escape_json_str(m.version_str) << "\",\n";
    ss << "  \"author\": \"" << escape_json_str(m.author) << "\",\n";
    ss << "  \"description\": \"" << escape_json_str(m.description) << "\",\n";
    ss << "  \"charset\": \"" << escape_json_str(m.charset_name) << "\",\n";
    ss << "  \"file_type\": \"" << escape_json_str(m.file_type_name) << "\",\n";
    ss << "  \"compile_target\": \"" << escape_json_str(m.target_name) << "\",\n";
    ss << "  \"protected_module\": " << (m.protected_module ? "true" : "false") << ",\n";
    ss << "  \"was_encrypted\": " << (m.was_encrypted ? "true" : "false") << ",\n";
    ss << "  \"file_bytes\": " << m.file_bytes << ",\n";
    ss << "  \"sha256\": \"" << escape_json_str(m.sha256_hex) << "\",\n";
    ss << "  \"counts\": {\n";
    ss << "    \"public_subroutines\": " << m.public_sub_count << ",\n";
    ss << "    \"total_subroutines\": " << m.total_sub_count << ",\n";
    ss << "    \"public_classes\": " << m.public_class_count << ",\n";
    ss << "    \"public_data_types\": " << m.public_datatype_count << ",\n";
    ss << "    \"forms\": " << m.form_count << ",\n";
    ss << "    \"public_constants\": " << m.public_const_count << ",\n";
    ss << "    \"public_globals\": " << m.public_global_count << ",\n";
    ss << "    \"public_dll_commands\": " << m.public_dll_count << ",\n";
    ss << "    \"resources\": " << m.resource_count << ",\n";
    ss << "    \"required_libs\": " << m.required_libs.size() << "\n";
    ss << "  },\n";
    ss << "  \"required_libs\": [\n";
    for (std::size_t i = 0; i < m.required_libs.size(); ++i) {
        const auto& rl = m.required_libs[i];
        ss << "    {\"file\": \"" << escape_json_str(rl.file_stem)
           << "\", \"name\": \"" << escape_json_str(rl.display_name)
           << "\", \"guid\": \"" << escape_json_str(rl.guid)
           << "\", \"version\": \"" << escape_json_str(rl.version_str)
           << "\", \"installed\": " << (rl.installed ? "true" : "false") << "}"
           << (i + 1 < m.required_libs.size() ? "," : "") << "\n";
    }
    ss << "  ],\n";
    ss << "  \"public_subroutines\": [\n";
    bool first_sub = true;
    for (const auto& s : m.subroutines) {
        if (!s.is_public) continue;
        if (!first_sub) ss << ",\n";
        first_sub = false;
        ss << "    {\"name\": \"" << escape_json_str(s.name)
           << "\", \"owner\": \"" << escape_json_str(s.assembly_name)
           << "\", \"signature\": \"" << escape_json_str(s.signature)
           << "\", \"remark\": \"" << escape_json_str(s.remark) << "\"}";
    }
    ss << "\n  ]\n}\n";
    return ss.str();
}

} // namespace

bool load_ec_module_file(const std::filesystem::path& path,
                         const std::filesystem::path& libs_root,
                         LoadedEcModule& out,
                         std::string& out_error) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    out = LoadedEcModule{};
    out_error.clear();

    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || ec) {
        out_error = "找不到 .ec 模块文件: " + edk::pkg::path_to_utf8(path);
        return false;
    }

    const fs::path norm = fs::weakly_canonical(path, ec);
    out.opened_path = ec ? path : norm;
    out.file_stem = edk::pkg::path_to_utf8(out.opened_path.stem());
    out.file_bytes = fs::file_size(out.opened_path, ec);
    out.sha256_hex = compute_file_sha256_hex(out.opened_path);

    auto loaded = eobjparse::LoadProjectFile(out.opened_path);
    if (!loaded) {
        out_error = "解析 .ec 模块失败: " + loaded.error().message;
        return false;
    }
    const eobjparse::Project& proj = *loaded;

    // 1. Metadata & Provenance
    out.name = (!proj.userInfo.programName.empty()) ? proj.userInfo.programName : out.file_stem;
    out.author = proj.userInfo.author;
    out.description = proj.userInfo.programDescription;
    out.copyright = proj.userInfo.copyright;
    out.homepage = proj.userInfo.homepage;
    out.email = proj.userInfo.email;
    {
        char vbuf[64]{};
        std::snprintf(vbuf, sizeof(vbuf), "v%u.%u.%u",
                      proj.userInfo.major, proj.userInfo.minor, proj.userInfo.build);
        out.version_str = vbuf;
    }
    out.charset_name = (proj.Charset() == eobjparse::text::Charset::Utf8) ? "UTF-8 (现代编码)" : "GBK (简体中文)";
    out.file_type_name = std::string(eobjparse::sections::FileTypeName(proj.systemInfo.fileType));
    out.target_name = std::string(eobjparse::sections::CompileTargetName(proj.systemInfo.target));
    out.protected_module = proj.protectedModule;
    out.was_encrypted = proj.wasEncrypted;
    out.password_hint = proj.modulePasswordHint;

    // 2. Archive Section Table (exact byte sizes via archive reader if available)
    if (auto arch = eobjparse::archive::LoadArchiveFile(out.opened_path); arch.has_value()) {
        for (const auto& sec : arch->archive.sections) {
            if (sec.data.empty() && sec.name.empty()) continue; // skip closing sentinel
            EcSectionInfo si{};
            si.id = sec.id;
            si.name = sec.name.empty() ? ("扩展段 0x" + std::to_string(sec.id)) : sec.name;
            si.important = sec.important;
            si.bytes = sec.data.size();
            out.sections.push_back(std::move(si));
        }
    } else {
        for (const auto& sl : proj.sectionSlots) {
            if (sl.id == 0u && sl.name.empty()) continue;
            EcSectionInfo si{};
            si.id = sl.id;
            si.name = sl.name.empty() ? ("段 0x" + std::to_string(sl.id)) : sl.name;
            si.important = sl.important;
            si.bytes = sl.unknownPayload.size();
            out.sections.push_back(std::move(si));
        }
    }

    // 3. Installed Library Catalog cross-reference
    easy_libmeta::LibraryMetaCatalog catalog;
    if (!libs_root.empty()) {
        (void)catalog.scan_directory(libs_root, true);
    }

    std::vector<const easy_libmeta::LibraryMeta*> resolved_lib_ptrs;
    resolved_lib_ptrs.reserve(proj.program.libraries.size());
    for (std::size_t i = 0; i < proj.program.libraries.size(); ++i) {
        const auto& ld = proj.program.libraries[i];
        EcRequiredLib rl{};
        rl.file_stem = edk::pkg::strip_lib_extension(ld.file);
        rl.display_name = ld.name.empty() ? rl.file_stem : ld.name;
        rl.guid = ld.guid;
        rl.version_str = "v" + std::to_string(ld.major) + "." + std::to_string(ld.minor);
        if (i < proj.program.libraryRequirements.size()) {
            rl.min_cmds = proj.program.libraryRequirements[i].commands;
            rl.min_types = proj.program.libraryRequirements[i].types;
            rl.min_consts = proj.program.libraryRequirements[i].constants;
        }
        const easy_libmeta::LibraryMeta* found = catalog.find_by_guid(ld.guid, rl.file_stem);
        if (!found && !rl.file_stem.empty()) {
            found = catalog.find_by_stem(rl.file_stem);
        }
        // Classic krnln maps to ERT in EasyMaxCore
        if (!found && edk::pkg::iequals_ascii(rl.file_stem, "krnln")) {
            found = catalog.find_by_stem("ert");
        }
        resolved_lib_ptrs.push_back(found);
        if (found != nullptr) {
            rl.installed = true;
            if (!libs_root.empty()) {
                rl.installed_pkg_dir = edk::pkg::find_package_dir(libs_root, found->file_stem);
            }
            ++out.installed_lib_count;
        }
        out.required_libs.push_back(std::move(rl));
    }

    const easy_libmeta::LibraryMeta* win32_fallback = catalog.find_by_stem("win32");

    // 4. Pre-allocate Classes, Custom DataTypes, and Embedded Forms so every user type
    //    (including private types stripped by e.exe when compiling .ec) has a unified display
    //    name and clickable `target_type_index` before decoding signatures and members.
    std::unordered_map<uint32_t, std::string> user_type_names;
    std::unordered_map<uint32_t, int32_t> user_type_indices;
    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*> asm_by_id;

    int32_t anon_class_seq = 0;
    for (const auto& a : proj.program.assemblies) {
        asm_by_id[a.id] = &a;
        if (!a.IsClass()) continue;
        EcTypeOrClass tc{};
        tc.index = static_cast<int32_t>(out.types_and_classes.size());
        tc.id = a.id;
        tc.kind = EcTypeOrClass::Kind::Class;
        if (!a.name.empty()) {
            tc.name = a.name;
        } else if (const auto* saved = proj.lostProgram.FindSavedName(a.id); saved && !saved->name.empty()) {
            tc.name = saved->name;
        } else {
            tc.name = "私有类#" + std::to_string(++anon_class_seq);
            tc.name_stripped = true;
        }
        tc.is_public = a.IsPublicClass();
        tc.remark = a.remark;
        user_type_names[a.id] = tc.name;
        user_type_indices[a.id] = tc.index;
        if (tc.is_public) ++out.public_class_count;
        out.types_and_classes.push_back(std::move(tc));
    }

    int32_t anon_dt_seq = 0;
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.flags & 0x02u) continue; // hidden
        EcTypeOrClass tc{};
        tc.index = static_cast<int32_t>(out.types_and_classes.size());
        tc.id = dt.id;
        tc.kind = EcTypeOrClass::Kind::DataType;
        if (!dt.name.empty()) {
            tc.name = dt.name;
        } else if (const auto* saved = proj.lostProgram.FindSavedName(dt.id); saved && !saved->name.empty()) {
            tc.name = saved->name;
        } else {
            tc.name = "私有结构#" + std::to_string(++anon_dt_seq);
            tc.name_stripped = true;
        }
        tc.is_public = (dt.flags & 0x01u) != 0u;
        tc.remark = dt.remark;
        user_type_names[dt.id] = tc.name;
        user_type_indices[dt.id] = tc.index;
        if (tc.is_public) ++out.public_datatype_count;
        out.types_and_classes.push_back(std::move(tc));
    }

    for (const auto& f : proj.resource.forms) {
        EcTypeOrClass tc{};
        tc.index = static_cast<int32_t>(out.types_and_classes.size());
        tc.id = f.id;
        tc.kind = EcTypeOrClass::Kind::Form;
        tc.name = std::string(f.DisplayName());
        tc.is_public = true;
        tc.remark = f.remark;
        tc.unit_count = static_cast<int32_t>(f.units.size());
        tc.menu_count = static_cast<int32_t>(f.menus.size());
        user_type_names[f.id] = tc.name;
        user_type_indices[f.id] = tc.index;
        ++out.form_count;
        out.types_and_classes.push_back(std::move(tc));
    }

    // 5. Subroutines (Handlers)
    std::unordered_map<uint32_t, int32_t> handler_id_to_idx;
    out.subroutines.reserve(proj.program.handlers.size());
    for (std::size_t hi = 0; hi < proj.program.handlers.size(); ++hi) {
        const auto& h = proj.program.handlers[hi];
        EcSubroutine sub{};
        sub.index = static_cast<int32_t>(hi);
        sub.id = h.id;
        sub.name = h.name.empty() ? ("私有子程序#" + std::to_string(hi + 1)) : h.name;
        sub.is_public = h.IsPublic();
        sub.is_window_event = (h.flags & 0x04u) != 0u;
        sub.return_type = decode_ec_type(h.resultType, proj, user_type_names, user_type_indices,
                                         resolved_lib_ptrs, win32_fallback, &sub.return_type_index);
        sub.remark = h.remark;
        sub.local_count = static_cast<int32_t>(h.localVariables.size());
        sub.statement_count = static_cast<int32_t>(h.code.offsets.size());

        if (auto it = asm_by_id.find(h.assembly); it != asm_by_id.end() && it->second) {
            if (auto nit = user_type_names.find(h.assembly); nit != user_type_names.end()) {
                sub.assembly_name = nit->second;
            } else {
                sub.assembly_name = it->second->name;
            }
            sub.is_class_method = it->second->IsClass();
            if (it->second->IsPublicClass() && !sub.name.empty() && sub.name[0] != '_') {
                // Public class non-internal methods are callable externally
                if (proj.userInfo.exportPublicClassMethods) sub.is_public = true;
            }
        }

        // Build clean signature
        std::string sig = sub.return_type + " ";
        if (sub.is_class_method && !sub.assembly_name.empty()) {
            sig += sub.assembly_name + ".";
        }
        sig += sub.name + " (";
        sub.args.reserve(h.argumentVariables.size());
        for (std::size_t ai = 0; ai < h.argumentVariables.size(); ++ai) {
            const auto& v = h.argumentVariables[ai];
            EcParam p{};
            p.name = v.name.empty() ? ("参数" + std::to_string(ai + 1)) : v.name;
            p.type_name = decode_ec_type(v.type, proj, user_type_names, user_type_indices,
                                         resolved_lib_ptrs, win32_fallback, &p.target_type_index);
            p.by_ref = (v.flags & 0x02u) != 0u;
            p.optional = (v.flags & 0x04u) != 0u;
            p.is_array = (v.flags & 0x08u) != 0u;
            p.array_dims = format_array_dims(v);
            p.remark = v.remark;

            if (ai > 0) sig += ", ";
            if (p.optional) sig += "[";
            if (p.by_ref) sig += "参考 ";
            sig += p.type_name;
            if (p.is_array) sig += "[]";
            sig += " " + p.name;
            if (p.optional) sig += "]";
            sub.args.push_back(std::move(p));
        }
        sig += ")";
        sub.signature = std::move(sig);

        if (sub.is_public) ++out.public_sub_count;
        ++out.total_sub_count;
        handler_id_to_idx[h.id] = sub.index;
        out.subroutines.push_back(std::move(sub));
    }

    // 6. Populate Class members/methods and Custom DataType fields using prebuilt type table
    for (const auto& a : proj.program.assemblies) {
        if (!a.IsClass()) continue;
        const auto tit = user_type_indices.find(a.id);
        if (tit == user_type_indices.end()) continue;
        auto& tc = out.types_and_classes[static_cast<size_t>(tit->second)];
        if (a.baseClass != 0u && a.baseClass != 0xFFFFFFFFu) {
            if (auto it = user_type_names.find(a.baseClass); it != user_type_names.end()) {
                tc.base_name = it->second;
            }
            if (auto it = user_type_indices.find(a.baseClass); it != user_type_indices.end()) {
                tc.base_type_index = it->second;
            }
        }
        for (std::size_t vi = 0; vi < a.variableList.size(); ++vi) {
            const auto& v = a.variableList[vi];
            EcMemberField mf{};
            mf.name = v.name.empty() ? ("成员" + std::to_string(vi + 1)) : v.name;
            mf.type_name = decode_ec_type(v.type, proj, user_type_names, user_type_indices,
                                          resolved_lib_ptrs, win32_fallback, &mf.target_type_index);
            mf.array_dims = format_array_dims(v);
            mf.remark = v.remark;
            tc.members.push_back(std::move(mf));
        }
        for (uint32_t mid : a.members) {
            if (auto it = handler_id_to_idx.find(mid); it != handler_id_to_idx.end()) {
                tc.method_indices.push_back(it->second);
            }
        }
    }

    for (const auto& dt : proj.program.dataTypes) {
        if (dt.flags & 0x02u) continue;
        const auto tit = user_type_indices.find(dt.id);
        if (tit == user_type_indices.end()) continue;
        auto& tc = out.types_and_classes[static_cast<size_t>(tit->second)];
        for (std::size_t mi = 0; mi < dt.memberList.size(); ++mi) {
            const auto& m = dt.memberList[mi];
            EcMemberField mf{};
            mf.name = m.name.empty() ? ("成员" + std::to_string(mi + 1)) : m.name;
            mf.type_name = decode_ec_type(m.type, proj, user_type_names, user_type_indices,
                                          resolved_lib_ptrs, win32_fallback, &mf.target_type_index);
            mf.by_ref = (m.flags & 0x01u) != 0u;
            mf.array_dims = format_array_dims(m);
            mf.remark = m.remark;
            tc.members.push_back(std::move(mf));
        }
    }

    // 7. Constants, Pictures/Sounds, Globals, DLL Commands
    for (const auto& c : proj.resource.constants) {
        if (c.hidden) continue;
        if (c.name.empty() && c.rawValue.size() <= 1u) continue; // deleted/empty placeholder slot
        EcConstantItem ci{};
        ci.index = static_cast<int32_t>(out.consts_and_dlls.size());
        ci.name = c.name;
        ci.is_public = (c.type & 0x01u) != 0u;
        ci.remark = c.remark;
        if (c.kind == edk::ids::ResourceKind::Picture) {
            ci.kind = EcConstantItem::Kind::Picture;
            ci.type_label = "图片资源";
            ci.byte_size = c.decodedValue.binary.empty() ? c.rawValue.size() : c.decodedValue.binary.size();
            ci.value_or_sig = "二进制图片 (" + format_byte_size(ci.byte_size) + ")";
            ++out.resource_count;
        } else if (c.kind == edk::ids::ResourceKind::Sound) {
            ci.kind = EcConstantItem::Kind::Sound;
            ci.type_label = "声音资源";
            ci.byte_size = c.decodedValue.binary.empty() ? c.rawValue.size() : c.decodedValue.binary.size();
            ci.value_or_sig = "二进制音频 (" + format_byte_size(ci.byte_size) + ")";
            ++out.resource_count;
        } else {
            ci.kind = EcConstantItem::Kind::Constant;
            using CK = eobjparse::sections::ConstantValue::Kind;
            switch (c.decodedValue.kind) {
                case CK::Number:
                    ci.type_label = "数值";
                    ci.value_or_sig = format_double_ec(c.decodedValue.number);
                    break;
                case CK::Boolean:
                    ci.type_label = "逻辑";
                    ci.value_or_sig = c.decodedValue.booleanRaw != 0 ? "真 (true)" : "假 (false)";
                    break;
                case CK::Text:
                    ci.type_label = "文本";
                    ci.value_or_sig = "\"" + c.decodedValue.text + "\"";
                    break;
                case CK::UInt64:
                    ci.type_label = "长正整数";
                    ci.value_or_sig = std::to_string(c.decodedValue.uint64Value);
                    break;
                case CK::DateTime:
                    ci.type_label = "日期时间";
                    ci.value_or_sig = format_double_ec(c.decodedValue.dateTime);
                    break;
                default:
                    ci.type_label = "常量";
                    ci.value_or_sig = "(原始 " + format_byte_size(c.rawValue.size()) + ")";
                    break;
            }
            if (ci.is_public) ++out.public_const_count;
        }
        out.consts_and_dlls.push_back(std::move(ci));
    }

    int32_t anon_global_seq = 0;
    for (const auto& g : proj.program.globals) {
        if (g.flags & 0x0200u) continue;
        EcConstantItem ci{};
        ci.index = static_cast<int32_t>(out.consts_and_dlls.size());
        ci.kind = EcConstantItem::Kind::Global;
        ci.name = g.name.empty() ? ("私有全局#" + std::to_string(++anon_global_seq)) : g.name;
        ci.is_public = (g.flags & 0x0100u) != 0u && !g.name.empty();
        ci.type_label = decode_ec_type(g.type, proj, user_type_names, user_type_indices,
                                       resolved_lib_ptrs, win32_fallback, &ci.type_index);
        const std::string dims = format_array_dims(g);
        ci.value_or_sig = ci.type_label + dims;
        ci.remark = g.remark;
        if (ci.is_public) ++out.public_global_count;
        out.consts_and_dlls.push_back(std::move(ci));
    }

    for (const auto& dc : proj.program.dllCommands) {
        if (dc.flags & 0x04u) continue;
        EcConstantItem ci{};
        ci.index = static_cast<int32_t>(out.consts_and_dlls.size());
        ci.kind = EcConstantItem::Kind::DllCommand;
        ci.name = dc.name;
        ci.is_public = ((dc.flags & 0x08u) != 0u) || ((dc.flags & 0x02u) != 0u);
        ci.dll_library = dc.library;
        ci.dll_api = dc.api;
        ci.type_label = decode_ec_type(dc.returnType, proj, user_type_names, user_type_indices,
                                       resolved_lib_ptrs, win32_fallback, &ci.type_index);
        ci.remark = dc.remark;

        std::string sig = ci.type_label + " " + dc.name + " (";
        for (std::size_t pi = 0; pi < dc.parameterList.size(); ++pi) {
            const auto& p = dc.parameterList[pi];
            EcParam ep{};
            ep.name = p.name.empty() ? ("参数" + std::to_string(pi + 1)) : p.name;
            ep.type_name = decode_ec_type(p.type, proj, user_type_names, user_type_indices,
                                          resolved_lib_ptrs, win32_fallback, &ep.target_type_index);
            ep.by_ref = (p.flags & 0x02u) != 0u;
            ep.is_array = (p.flags & 0x08u) != 0u;
            ep.remark = p.remark;
            if (pi > 0) sig += ", ";
            if (ep.by_ref) sig += "传址 ";
            sig += ep.type_name;
            if (ep.is_array) sig += "[]";
            sig += " " + ep.name;
            ci.dll_args.push_back(std::move(ep));
        }
        sig += ")";
        ci.value_or_sig = std::move(sig);
        if (ci.is_public) ++out.public_dll_count;
        out.consts_and_dlls.push_back(std::move(ci));
    }

    // 8. Nested module records (if present)
    for (const auto& mr : proj.moduleRecords.modules) {
        if (!mr.name.empty()) out.nested_modules.push_back(mr.name);
    }

    const auto t1 = std::chrono::steady_clock::now();
    out.load_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    out.summary_json = build_ec_summary_json(out);
    return true;
}

std::string format_ec_cli_dump(const LoadedEcModule& m) {
    std::ostringstream ss;
    ss << "==========================================================\n";
    ss << "EasyLibView .ec Module Report\n";
    ss << "==========================================================\n";
    ss << "Module     : " << m.name << " (" << m.file_stem << ".ec)\n";
    ss << "Version    : " << m.version_str << " | " << m.file_type_name << " | " << m.target_name << "\n";
    ss << "Encoding   : " << m.charset_name
       << (m.protected_module ? " [WTLE Protected]" : "")
       << (m.was_encrypted ? " [Encrypted]" : "") << "\n";
    ss << "Counts     : public_subs=" << m.public_sub_count << "/" << m.total_sub_count
       << ", public_classes=" << m.public_class_count
       << ", public_types=" << m.public_datatype_count
       << ", forms=" << m.form_count
       << ", public_consts=" << m.public_const_count
       << ", public_globals=" << m.public_global_count
       << ", public_dlls=" << m.public_dll_count
       << ", resources=" << m.resource_count << "\n";
    ss << "Libs       : " << m.installed_lib_count << "/" << m.required_libs.size() << " installed\n";
    ss << "Sections   : " << m.sections.size() << " (" << format_byte_size(m.file_bytes) << ")\n";
    ss << "SHA-256    : " << m.sha256_hex << "\n";
    return ss.str();
}

} // namespace libview
