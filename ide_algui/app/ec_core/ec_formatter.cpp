#include "ec_formatter.h"

#include <easy_lang/decl_line.hpp>

#include <algorithm>
#include <cstdio>
#include <span>

namespace ec::core {

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string strip_nul(std::string_view sv) {
    const size_t p = sv.find('\0');
    return std::string(p == std::string_view::npos ? sv : sv.substr(0, p));
}

std::string clean_field(std::string_view sv) {
    const std::string trimmed = strip_nul(sv);
    std::string out;
    out.reserve(trimmed.size());
    for (char c : trimmed) {
        if (c == '\r' || c == '\n') out += ' ';
        else if (c == ',') out += "，";
        else out += c;
    }
    return out;
}

std::string clean_stmt_text(std::string_view sv) {
    const std::string trimmed = strip_nul(sv);
    std::string out;
    out.reserve(trimmed.size());
    for (char c : trimmed) {
        if (c == '\r' || c == '\n') out += ' ';
        else out += c;
    }
    return out;
}

std::string format_double_val(double v) {
    return easy_lang::format_double_literal(v, false);
}

std::string format_ole_date_val(double serial) {
    return easy_lang::format_ole_datetime_literal(serial);
}

size_t binary_payload_size(const eobjparse::sections::ResourceConstant& c) noexcept {
    if (c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Binary) {
        const size_t n = c.decodedValue.binary.size();
        if (n == 4u && c.decodedValue.binary[0] == 0u && c.decodedValue.binary[1] == 0u &&
            c.decodedValue.binary[2] == 0u && c.decodedValue.binary[3] == 0u) {
            return 0u;
        }
        return n;
    }
    const uint8_t* p = c.rawValue.data();
    const size_t n = c.rawValue.size();
    if (p && n >= 4u) {
        const uint32_t declared =
            static_cast<uint32_t>(p[0]) |
            (static_cast<uint32_t>(p[1]) << 8u) |
            (static_cast<uint32_t>(p[2]) << 16u) |
            (static_cast<uint32_t>(p[3]) << 24u);
        if (declared == n - 4u) return n - 4u;
        if (n == 4u && p[0] == 0u && p[1] == 0u && p[2] == 0u && p[3] == 0u) return 0u;
    }
    return n;
}

std::string format_constant_display(const eobjparse::sections::ResourceConstant& c) {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    if (c.kind == edk::ids::ResourceKind::Picture) {
        return "<图片 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
    if (c.kind == edk::ids::ResourceKind::Sound) {
        return "<声音 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
    switch (c.decodedValue.kind) {
        case Kind::Empty:    return "";
        case Kind::Number:   return format_double_val(c.decodedValue.number);
        case Kind::Boolean:  return c.decodedValue.booleanRaw ? "真" : "假";
        case Kind::DateTime: return format_ole_date_val(c.decodedValue.dateTime);
        case Kind::UInt64:   return std::to_string(c.decodedValue.uint64Value);
        case Kind::Text: {
            const std::string text = strip_nul(c.decodedValue.text);
            if ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                easycore_ide::core::constant_text_uses_length_placeholder(text)) {
                return "<文本长度: " + std::to_string(text.size()) + ">";
            }
            return "\"" + text + "\"";
        }
        default:             return "<二进制 " + std::to_string(binary_payload_size(c)) + " 字节>";
    }
}

const eobjparse::sections::DataType* find_data_type(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& dt : proj.program.dataTypes)
        if (dt.id == id) return &dt;
    return nullptr;
}

const eobjparse::sections::DllCommand* find_dll_command(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& cmd : proj.program.dllCommands)
        if (cmd.id == id) return &cmd;
    return nullptr;
}

const eobjparse::sections::ResourceConstant* find_constant(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& c : proj.resource.constants)
        if (c.id == id) return &c;
    return nullptr;
}

const eobjparse::sections::Form* find_form(const eobjparse::Project& proj, uint32_t id) noexcept {
    for (const auto& f : proj.resource.forms)
        if (f.id == id) return &f;
    return nullptr;
}

std::string array_dims_text(const eobjparse::sections::Variable& v) {
    if (v.dimensions == 0 && v.arrayBounds.empty()) return {};
    if (v.dimensions > 200u) return {};
    if (v.arrayBounds.empty()) return "0";
    std::string out;
    for (size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i > 0) out += "，";
        out += std::to_string(v.arrayBounds[i]);
    }
    return out;
}

void append_extended_attributes(std::string& out,
                                const eobjparse::Project& proj,
                                uint32_t target_id,
                                uint32_t owner_id,
                                std::string_view indent) {
    if (proj.extendedAttributes.entries.empty()) return;
    for (const auto* ea : proj.extendedAttributes.FindForTarget(target_id, owner_id)) {
        out += indent;
        out += ".属性 ";
        out += clean_field(ea->name);
        if (!ea->value.empty()) {
            out += ", ";
            out += clean_stmt_text(ea->value);
        }
        out += "\n";
    }
}

std::string type_name(const eobjparse::Project& proj, uint32_t dt,
                      const easycore_ide::core::SdkMetadataIndex* sdk) {
    if (dt == 0u) return {};
    switch (dt) {
        case 0x80000000u: return "通用型";
        case 0x80000101u: return "字节型";
        case 0x80000201u: return "短整数型";
        case 0x80000301u: return "整数型";
        case 0x80000401u: return "长整数型";
        case 0x80000501u: return "小数型";
        case 0x80000601u: return "双精度小数型";
        case 0x80000701u: return "正整数型";
        case 0x80000801u: return "长正整数型";
        case 0x80000901u: return "短正整数型";
        case 0x80000A01u: return "平台整数型";
        case 0x80000B01u: return "平台正整数型";
        case 0x80000002u: return "逻辑型";
        case 0x80000003u: return "日期时间型";
        case 0x80000004u: return "文本型";
        case 0x80000005u: return "字节集";
        case 0x80000006u: return "子程序指针";
        default: break;
    }
    if (const auto* u = find_data_type(proj, dt)) return u->name;
    if (const auto* a = proj.program.FindAssembly(dt)) return a->name;
    if (sdk) {
        const std::string resolved = sdk->resolve_type_name(dt);
        if (!resolved.empty()) return resolved;
    }
    char buf[24]{};
    std::snprintf(buf, sizeof(buf), "类型_%X", dt);
    return buf;
}

std::string format_assembly_source(
    const eobjparse::Project& proj, size_t asm_idx,
    const easycore_ide::core::SdkMetadataIndex* sdk) {
    if (asm_idx >= proj.program.assemblies.size()) return {};
    const auto& a = proj.program.assemblies[asm_idx];
    std::string out;
    out.reserve(4096);

    if (a.IsClass()) {
        easy_lang::ClassHeaderDecl cls_hdr;
        cls_hdr.name = clean_field(a.name.empty() ? "类1" : a.name);
        if (a.baseClass != 0u && a.baseClass != 0xFFFFFFFFu) {
            if (const auto* b = proj.program.FindAssembly(a.baseClass)) {
                cls_hdr.base_class = clean_field(b->name);
            }
        }
        cls_hdr.is_public = a.IsPublicClass();
        cls_hdr.remark = clean_field(a.remark);
        out += easy_lang::format_class_header_line(cls_hdr);
    } else {
        easy_lang::AssemblyHeaderDecl asm_hdr;
        asm_hdr.name = clean_field(a.name.empty() ? "程序集1" : a.name);
        asm_hdr.remark = clean_field(a.remark);
        out += easy_lang::format_assembly_header_line(asm_hdr);
    }
    out += "\n";
    append_extended_attributes(out, proj, a.id, 0u, "    ");

    for (const auto& v : a.variableList) {
        out += ".程序集变量 ";
        out += clean_field(v.name);
        out += ", " + clean_field(type_name(proj, v.type, sdk));
        out += ", ";
        if (v.flags & 0x0100u) out += "公开";
        out += ", " + clean_field(array_dims_text(v));
        if (!v.remark.empty()) out += ", " + clean_field(v.remark);
        out += "\n";
        append_extended_attributes(out, proj, v.id, a.id, "    ");
    }

    detail::FormatContext ctx(proj, &a, nullptr, sdk);
    detail::IdeFormatResolver resolver(ctx);

    std::vector<const eobjparse::sections::Handler*> ordered;
    std::unordered_set<uint32_t> seen;
    for (uint32_t hid : a.members) {
        if (const auto* h = ctx.find_handler_fast(hid)) {
            ordered.push_back(h);
            seen.insert(hid);
        }
    }
    for (const auto& h : proj.program.handlers) {
        if (h.assembly == a.id && !seen.count(h.id)) {
            ordered.push_back(&h);
            seen.insert(h.id);
        }
    }

    std::unordered_map<uint32_t, std::string_view> pkg_by_handler;
    if (proj.packageInfo.present) {
        const size_t pn = std::min(proj.program.handlers.size(), proj.packageInfo.packageNames.size());
        pkg_by_handler.reserve(pn);
        for (size_t i = 0; i < pn; ++i) {
            if (!proj.packageInfo.packageNames[i].empty()) {
                pkg_by_handler.emplace(proj.program.handlers[i].id, proj.packageInfo.packageNames[i]);
            }
        }
    }

    for (const auto* h : ordered) {
        out += "\n.子程序 ";
        out += clean_field(h->name.empty() ? "子程序1" : h->name);
        const std::string ret = type_name(proj, h->resultType, sdk);
        const bool is_pub = h->IsPublic();
        std::string_view pkg_name;
        if (auto it = pkg_by_handler.find(h->id); it != pkg_by_handler.end()) {
            // 若 0x12 扩展属性已显式记录“易包”，则仅通过下方 .属性 易包 输出，避免 5 字段旧头与 .属性 重复出现
            if (proj.extendedAttributes.FindFirst(h->id, 0u, "易包") == nullptr) {
                pkg_name = it->second;
            }
        }
        if (!ret.empty() || is_pub || !h->remark.empty()) {
            out += ", " + clean_field(ret);
            if (is_pub || !h->remark.empty()) {
                out += ", ";
                if (is_pub) out += "公开";
                if (!h->remark.empty()) out += ", " + clean_field(h->remark);
            }
        }
        out += "\n";
        if (!pkg_name.empty()) {
            out += "    .属性 易包, “" + clean_field(pkg_name) + "”\n";
        }
        append_extended_attributes(out, proj, h->id, 0u, "    ");

        for (const auto& p : h->argumentVariables) {
            out += ".参数 ";
            out += clean_field(p.name);
            out += ", " + clean_field(type_name(proj, p.type, sdk));
            std::string pflags;
            if (p.flags & 0x02u) pflags += "参考";
            if (p.flags & 0x04u) { if (!pflags.empty()) pflags += ' '; pflags += "可空"; }
            if (p.flags & 0x08u) { if (!pflags.empty()) pflags += ' '; pflags += "数组"; }
            if (!pflags.empty() || !p.remark.empty()) {
                out += ", " + pflags;
                if (!p.remark.empty()) out += ", " + clean_field(p.remark);
            }
            out += "\n";
            append_extended_attributes(out, proj, p.id, h->id, "    ");
        }
        for (const auto& l : h->localVariables) {
            if (l.remark == "__easy_catch_var") continue;
            out += ".局部变量 ";
            out += clean_field(l.name);
            out += ", " + clean_field(type_name(proj, l.type, sdk));
            const bool is_static = (l.flags & 0x01u) != 0;
            const std::string dims = array_dims_text(l);
            if (is_static || !dims.empty() || !l.remark.empty()) {
                out += ", ";
                if (is_static) out += "静态";
                if (!dims.empty() || !l.remark.empty()) {
                    out += ", " + clean_field(dims);
                    if (!l.remark.empty()) out += ", " + clean_field(l.remark);
                }
            }
            out += "\n";
            append_extended_attributes(out, proj, l.id, h->id, "    ");
        }
        out += "\n";
        const size_t body_start_len = out.size();

        ctx.set_handler(h);

        // 预览/编辑/导出必须看到缩略程序块里的真实语句并保留首字节结构标记（如 0x6D SwitchBegin）
        // 与被屏蔽行（flags & 0x20），与 easycl/src/cli/source_export.cpp 保持完全同一解码口径；
        // 仅当顺序展开失败（旧/损坏流）时退回按行偏移容错解码。
        std::vector<eobjparse::program::Statement> statements;
        const std::span<const uint8_t> statementStream(h->code.statements.data(),
                                                        h->code.statements.size());
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(statementStream, proj.Charset())) {
            statements = std::move(*expanded);
        } else {
            auto display = eobjparse::program::DecodeHandlerCode(h->code, proj.Charset());
            statements = std::move(display.statements);
        }

        const std::vector<std::string> body_lines =
            easy_lang::format_handler_body(statements, resolver);
        for (const auto& line : body_lines) {
            out += line;
            out.push_back('\n');
        }
        if (out.size() == body_start_len) {
            out += "\n";
        }
    }

    return out;
}

std::string format_globals_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk) {
    std::string out = ".版本 2\n\n";
    for (const auto& g : proj.program.globals) {
        if (g.flags & 0x0200u) continue;
        out += ".全局变量 " + clean_field(g.name) + ", " + clean_field(type_name(proj, g.type, sdk));
        out += ", ";
        if (g.flags & 0x0100u) out += "公开";
        out += ", " + clean_field(array_dims_text(g));
        if (!g.remark.empty()) out += ", " + clean_field(g.remark);
        out += "\n";
        append_extended_attributes(out, proj, g.id, 0u, "    ");
    }
    return out;
}

std::string format_datatypes_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk) {
    std::string out = ".版本 2\n\n";
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.flags & 0x02u) continue;
        out += ".数据类型 " + clean_field(dt.name);
        out += ", ";
        if (dt.flags & 0x01u) out += "公开";
        if (!dt.remark.empty()) out += ", " + clean_field(dt.remark);
        out += "\n";
        append_extended_attributes(out, proj, dt.id, 0u, "    ");
        for (const auto& m : dt.memberList) {
            out += "    .成员 " + clean_field(m.name) + ", " + clean_field(type_name(proj, m.type, sdk));
            out += ", ";
            if (m.flags & 0x01u) out += "传址";
            out += ", " + clean_field(array_dims_text(m));
            if (!m.remark.empty()) out += ", " + clean_field(m.remark);
            out += "\n";
            append_extended_attributes(out, proj, m.id, dt.id, "        ");
        }
        out += "\n";
    }
    return out;
}

std::string format_dll_commands_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk) {
    std::string out = ".版本 2\n\n";
    for (const auto& cmd : proj.program.dllCommands) {
        if (cmd.flags & 0x04u) continue;
        out += ".DLL命令 " + clean_field(cmd.name) + ", " + clean_field(type_name(proj, cmd.returnType, sdk));
        out += ", ";
        if (cmd.IsPublic()) out += "公开";
        if (!cmd.remark.empty()) out += ", " + clean_field(cmd.remark);
        out += "\n";
        append_extended_attributes(out, proj, cmd.id, 0u, "    ");
        out += ".DLL库 " + clean_stmt_text(cmd.library) + "\n";
        out += ".DLL入口 " + clean_stmt_text(cmd.api) + "\n";
        for (const auto& p : cmd.parameterList) {
            out += ".DLL参数 " + clean_field(p.name) + ", " + clean_field(type_name(proj, p.type, sdk));
            out += ", ";
            if (p.flags & 0x02u) out += "传址";
            out += ", ";
            if (p.flags & 0x08u) out += "数组";
            if (!p.remark.empty()) out += ", " + clean_field(p.remark);
            out += "\n";
            append_extended_attributes(out, proj, p.id, cmd.id, "    ");
        }
        out += "\n";
    }
    return out;
}

std::string format_constants_source(const eobjparse::Project& proj, edk::ids::ResourceKind kind) {
    std::string out = ".版本 2\n\n";
    const char* dir = (kind == edk::ids::ResourceKind::Picture) ? ".图片资源 " :
                      (kind == edk::ids::ResourceKind::Sound)   ? ".声音资源 " : ".常量 ";
    for (const auto& c : proj.resource.constants) {
        if (c.hidden || c.kind != kind) continue;
        out += dir + clean_field(c.name) + ", " + format_constant_display(c);
        out += ", ";
        if (eobjparse::sections::IsConstantPublic(c.type)) out += "公开";
        if (!c.remark.empty()) out += ", " + clean_field(c.remark);
        out += "\n";
    }
    return out;
}

std::string format_resources_source(const eobjparse::Project& proj) {
    std::string out = ".版本 2\n\n";
    for (const auto& c : proj.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        const char* dir = (c.kind == edk::ids::ResourceKind::Sound) ? ".声音资源 " : ".图片资源 ";
        out += dir + clean_field(c.name) + ", " + std::to_string(binary_payload_size(c));
        out += ", ";
        if (eobjparse::sections::IsConstantPublic(c.type)) out += "公开";
        if (!c.remark.empty()) out += ", " + clean_field(c.remark);
        out += "\n";
    }
    return out;
}

bool TrustRegistry::is_builtin_safe(const eobjparse::sections::LibraryDescriptor& lib) const {
    return edk::runtime::from_guid(lib.guid) == edk::runtime::CoreKind::Ert &&
           edk::runtime::matches(to_lower_ascii(lib.file), lib.guid);
}

bool TrustRegistry::is_library_trusted(const eobjparse::sections::LibraryDescriptor& lib) const {
    if (is_builtin_safe(lib)) return true;
    return trusted_guids.count(to_lower_ascii(lib.guid)) != 0;
}

bool TrustRegistry::is_binary_trusted(const std::string& file_sha256) const {
    if (file_sha256.empty()) return false;
    return trusted_binary_hashes.count(to_lower_ascii(file_sha256)) != 0;
}

void TrustRegistry::trust_binary(const std::string& file_sha256, const std::string& guid) {
    const std::string h = to_lower_ascii(file_sha256);
    if (h.empty()) return;
    trusted_binary_hashes.insert(h);
    if (!guid.empty()) {
        const std::string g = to_lower_ascii(guid);
        trusted_guids.insert(g);
        binary_hash_to_guid[h] = g;
    }
}

std::vector<eobjparse::sections::LibraryDescriptor> TrustRegistry::untrusted_libraries(
    const eobjparse::Project& proj) const {
    std::vector<eobjparse::sections::LibraryDescriptor> out;
    for (const auto& lib : proj.program.libraries) {
        if (!is_library_trusted(lib)) out.push_back(lib);
    }
    return out;
}

bool TrustRegistry::needs_trust_prompt(const eobjparse::Project& proj, const std::string& file_sha256) const {
    if (!file_sha256.empty() && trusted_project_hashes.count(file_sha256)) {
        return !untrusted_libraries(proj).empty();
    }
    return true;
}

void TrustRegistry::trust_project(const eobjparse::Project& proj, const std::string& file_sha256) {
    if (!file_sha256.empty()) trusted_project_hashes.insert(file_sha256);
    for (const auto& lib : proj.program.libraries) {
        if (!lib.guid.empty()) trusted_guids.insert(to_lower_ascii(lib.guid));
    }
}

} // namespace ec::core
