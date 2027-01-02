#include "ide_project_store_decls_internal.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "edk/runtime_identity.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace {

std::string format_module_type_name(const eobjparse::Project& mod, uint32_t type_id) {
    if (type_id == 0u) return {};
    switch (type_id) {
        case edk::abi::Raw(edk::abi::SystemDataType::Byte):     return "字节型";
        case edk::abi::Raw(edk::abi::SystemDataType::Short):    return "短整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::Int):      return "整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::Int64):    return "长整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::Float):    return "小数型";
        case edk::abi::Raw(edk::abi::SystemDataType::Double):   return "双精度小数型";
        case edk::abi::Raw(edk::abi::SystemDataType::Bool):     return "逻辑型";
        case edk::abi::Raw(edk::abi::SystemDataType::DateTime): return "日期时间型";
        case edk::abi::Raw(edk::abi::SystemDataType::SubPtr):   return "子程序指针";
        case edk::abi::Raw(edk::abi::SystemDataType::Text):     return "文本型";
        case edk::abi::Raw(edk::abi::SystemDataType::Bin):      return "字节集";
        case edk::abi::Raw(edk::abi::SystemDataType::All):      return "通用型";
        case edk::abi::Raw(edk::abi::SystemDataType::UInt32):       return "正整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::UInt64):       return "长正整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::UInt16):       return "短正整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::PlatformInt):  return "平台整数型";
        case edk::abi::Raw(edk::abi::SystemDataType::PlatformUInt): return "平台正整数型";
        default: break;
    }
    for (const auto& dt : mod.program.dataTypes) {
        if (dt.id == type_id && !dt.name.empty()) return dt.name;
    }
    for (const auto& a : mod.program.assemblies) {
        if (a.id == type_id && !a.name.empty()) return a.name;
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "类型_0x%08X", static_cast<unsigned>(type_id));
    return buf;
}

std::string format_module_double(double v) {
    if (std::isfinite(v) && std::floor(v) == v && v >= -9007199254740992.0 && v <= 9007199254740992.0) {
        return std::to_string(static_cast<long long>(v));
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.15g", v);
    return buf;
}

std::string format_module_const_sig(const eobjparse::sections::ResourceConstant& c) {
    if (c.kind == edk::ids::ResourceKind::Picture) {
        return "图片资源 (" + std::to_string(binary_resource_payload_span(c).size()) + " 字节)";
    }
    if (c.kind == edk::ids::ResourceKind::Sound) {
        return "声音资源 (" + std::to_string(binary_resource_payload_span(c).size()) + " 字节)";
    }
    using Kind = eobjparse::sections::ConstantValue::Kind;
    switch (c.decodedValue.kind) {
        case Kind::Empty:    return {};
        case Kind::Number:   return format_module_double(c.decodedValue.number);
        case Kind::Boolean:  return c.decodedValue.booleanRaw ? "真" : "假";
        case Kind::DateTime: return "日期时间";
        case Kind::UInt64:   return std::to_string(c.decodedValue.uint64Value);
        case Kind::Text:     return "\"" + c.decodedValue.text + "\"";
        default:             return "二进制 (" + std::to_string(binary_resource_payload_span(c).size()) + " 字节)";
    }
}

std::string try_read_ec_password_hint(const std::filesystem::path& fs_path) {
    std::ifstream ifs(fs_path, std::ios::binary);
    if (!ifs) return {};
    std::array<eobjparse::u8, 2048> hdr{};
    ifs.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    const auto got = static_cast<size_t>(ifs.gcount());
    if (got < 52u) return {};
    auto hint_raw = eobjparse::crypto::ReadProtectedModuleHintRaw(
        std::span<const eobjparse::u8>(hdr.data(), got));
    if (!hint_raw || hint_raw->empty()) return {};
    // 新版 UTF-8 加密 .ec 的提示串为 UTF-8，旧版 GBK 加密 .ec 为 GBK：先按严格 UTF-8 校验，非 UTF-8 再按 GBK 解码。
    auto is_valid_utf8 = [](std::string_view s) noexcept -> bool {
        size_t i = 0;
        while (i < s.size()) {
            const uint8_t c = static_cast<uint8_t>(s[i]);
            if (c < 0x80u) { ++i; continue; }
            size_t need = 0;
            uint32_t cp = 0;
            if ((c & 0xE0u) == 0xC0u) { need = 1; cp = c & 0x1Fu; if (cp < 2u) return false; }
            else if ((c & 0xF0u) == 0xE0u) { need = 2; cp = c & 0x0Fu; }
            else if ((c & 0xF8u) == 0xF0u) { need = 3; cp = c & 0x07u; }
            else return false;
            if (i + need >= s.size()) return false;
            for (size_t k = 1; k <= need; ++k) {
                const uint8_t b = static_cast<uint8_t>(s[i + k]);
                if ((b & 0xC0u) != 0x80u) return false;
                cp = (cp << 6u) | (b & 0x3Fu);
            }
            if ((need == 2 && cp < 0x800u) || (need == 3 && (cp < 0x10000u || cp > 0x10FFFFu)) ||
                (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
            i += 1u + need;
        }
        return true;
    };
    return is_valid_utf8(*hint_raw) ? *hint_raw : eobjparse::text::GbkToUtf8(*hint_raw);
}

constexpr uint32_t module_id_category(uint32_t id) noexcept {
    return (id >> 24u) & 0x0Fu;
}

bool module_record_covers_cat_id(const eobjparse::sections::ModuleRecord& rec,
                                 uint32_t id,
                                 uint32_t want_cat) noexcept {
    if (module_id_category(id) != want_cat) return false;
    const uint32_t low = edk::ids::Low24(id);
    for (const auto& r : rec.ranges) {
        if (module_id_category(r.id) != want_cat || r.count == 0u) continue;
        const uint32_t start = edk::ids::Low24(r.id);
        if (low >= start && low - start < r.count) return true;
    }
    return false;
}

std::string_view extract_stripped_module_class_name(std::string_view remark) noexcept {
    constexpr std::string_view kPrefix = "_-@M<";
    const size_t pos = remark.find(kPrefix);
    if (pos == std::string_view::npos) return {};
    const size_t start = pos + kPrefix.size();
    const size_t end = remark.find('>', start);
    if (end == std::string_view::npos || end <= start) return {};
    const std::string_view name = remark.substr(start, end - start);
    if (name.starts_with("EPK_")) return {};
    return name;
}

void populate_ec_module_summary(const eobjparse::Project& mod,
                                const std::string& path_utf8,
                                EcModuleSummary& out_summary) {
    out_summary = EcModuleSummary{};
    out_summary.path = path_utf8;
    const std::filesystem::path fs_path = utf8_to_fs_path(path_utf8);
    if (!fs_path.empty()) {
        out_summary.name = fs_path_to_utf8(fs_path.stem());
    }
    out_summary.file_exists = true;
    out_summary.loaded = true;
    out_summary.was_encrypted = mod.wasEncrypted;
    out_summary.protected_module = mod.protectedModule || mod.program.protectedLayout;
    out_summary.password_hint = mod.modulePasswordHint;
    if (!mod.program.libraries.empty()) {
        const auto ck = edk::runtime::from_guid(mod.program.libraries.front().guid);
        if (ck == edk::runtime::CoreKind::Ert) {
            out_summary.runtime_kind = EcRuntimeKind::Ert;
        } else if (ck == edk::runtime::CoreKind::Legacy) {
            out_summary.runtime_kind = EcRuntimeKind::Legacy;
        }
    }
    if (out_summary.runtime_kind == EcRuntimeKind::Ert) {
        const auto charset = mod.Charset();
        for (const auto& h : mod.program.handlers) {
            if (h.code.statements.empty()) continue;
            auto rows = eobjparse::program::DecodeStatements(h.code.statements, charset);
            if (!rows) continue;
            for (const auto& st : *rows) {
                if (eobjparse::program::IsPendingStatementFlags(st.flags) &&
                    !eobjparse::program::IsMaskedStatement(st.flags) &&
                    !eobjparse::program::IsFoldedBlockHeader(st.tag, st.library, st.flags)) {
                    out_summary.has_pending_statements = true;
                    break;
                }
            }
            if (out_summary.has_pending_statements) break;
        }
    }

    if (mod.hasUserInfo) {
        const auto& u = mod.userInfo;
        if (!u.programName.empty()) out_summary.name = u.programName;
        out_summary.author = u.author;
        out_summary.description = u.programDescription;
        std::string ver = std::to_string(u.major) + "." + std::to_string(u.minor);
        if (u.build != 0u || u.revision != 0u) {
            ver += "." + std::to_string(u.build);
            if (u.revision != 0u) {
                ver += "." + std::to_string(u.revision);
            }
        }
        out_summary.version = std::move(ver);
    }

    // 探测反编译后重编译或第三方工具重打包特征：
    // 1) 资源段记录表使用含自身 4 字节头的非标准长度（W0103）；
    // 2) 程序集/类/子程序备注含反编译还原生成的匿名占位名（_-@M<匿名程序集_* / _-@M<匿名类_* / _-@S<匿名子程序_*）。
    for (const auto& w : mod.resource.warnings) {
        if (w.code == "W0103") {
            out_summary.suspected_decompiled_recompiled = true;
            out_summary.archive_warnings.push_back(w.ToString());
        }
    }
    size_t anon_asm_hits = 0u;
    size_t anon_sub_hits = 0u;
    for (const auto& a : mod.program.assemblies) {
        if (a.remark.find("_-@M<匿名程序集_") != std::string::npos ||
            a.remark.find("_-@M<匿名类_") != std::string::npos) {
            ++anon_asm_hits;
        }
    }
    for (const auto& h : mod.program.handlers) {
        if (h.remark.find("_-@S<匿名子程序_") != std::string::npos) {
            ++anon_sub_hits;
        }
    }
    if (anon_asm_hits > 0u || anon_sub_hits > 0u) {
        out_summary.suspected_decompiled_recompiled = true;
        out_summary.archive_warnings.push_back(
            "检测到反编译工具生成的匿名占位备注（匿名程序集/类 " + std::to_string(anon_asm_hits) +
            " 处，匿名子程序 " + std::to_string(anon_sub_hits) + " 处）");
    }

    // 1. 公开子程序（非类成员的公开子程序）
    for (const auto& h : mod.program.handlers) {
        if (!h.IsPublic()) continue;
        const auto* owner = mod.program.FindAssembly(h.assembly);
        if (owner && owner->IsClass()) continue;

        EcModuleSymbol sym;
        sym.name = h.name;
        sym.remark = h.remark;

        std::string sig = "(";
        for (size_t i = 0; i < h.argumentVariables.size(); ++i) {
            if (i > 0u) sig += ", ";
            const auto& arg = h.argumentVariables[i];
            const std::string at = format_module_type_name(mod, arg.type);
            if (!arg.name.empty()) {
                sig += arg.name;
                if (!at.empty()) sig += ": " + at;
            } else if (!at.empty()) {
                sig += at;
            }
        }
        sig += ")";
        if (h.resultType != 0u) {
            const std::string rt = format_module_type_name(mod, h.resultType);
            if (!rt.empty()) sig += " -> " + rt;
        }
        sym.signature = std::move(sig);
        out_summary.public_subs.push_back(std::move(sym));
    }

    // 1b. 公开动态库命令（DLL 命令）
    for (const auto& d : mod.program.dllCommands) {
        if (!d.IsPublic() || d.name.empty()) continue;
        EcModuleSymbol sym;
        sym.name = d.name;
        sym.remark = d.remark;
        std::string sig = "(";
        for (size_t i = 0; i < d.parameterList.size(); ++i) {
            if (i > 0u) sig += ", ";
            const auto& arg = d.parameterList[i];
            const std::string at = format_module_type_name(mod, arg.type);
            if (!arg.name.empty()) {
                sig += arg.name;
                if (!at.empty()) sig += ": " + at;
            } else if (!at.empty()) {
                sig += at;
            }
        }
        sig += ")";
        if (d.returnType != 0u) {
            const std::string rt = format_module_type_name(mod, d.returnType);
            if (!rt.empty()) sig += " -> " + rt;
        }
        sym.signature = std::move(sig);
        out_summary.public_dlls.push_back(std::move(sym));
    }

    // 2. 公开类模块
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsPublicClass()) continue;
        EcModuleSymbol sym;
        sym.name = decls_detail::resolve_module_class_name(mod, a);
        sym.remark = a.remark;

        std::string sig;
        if (a.baseClass != 0u && a.baseClass != 0xFFFFFFFFu) {
            const std::string base_name = format_module_type_name(mod, a.baseClass);
            if (!base_name.empty()) sig += "基类: " + base_name;
        }
        std::vector<std::string> pub_methods;
        for (const auto& h : mod.program.handlers) {
            if (h.assembly == a.id && h.IsPublic() && !h.name.empty()) {
                pub_methods.push_back(h.name);
            }
        }
        if (!pub_methods.empty()) {
            if (!sig.empty()) sig += "; ";
            sig += "公开方法(" + std::to_string(pub_methods.size()) + "): ";
            const size_t show_n = std::min<size_t>(pub_methods.size(), 6u);
            for (size_t i = 0; i < show_n; ++i) {
                if (i > 0u) sig += ", ";
                sig += pub_methods[i];
            }
            if (pub_methods.size() > show_n) sig += "...";
        } else if (sig.empty()) {
            sig = "公开类模块";
        }
        sym.signature = std::move(sig);
        out_summary.public_classes.push_back(std::move(sym));
    }

    // 3. 公开自定义数据类型
    for (const auto& dt : mod.program.dataTypes) {
        if ((dt.flags & 1u) == 0u) continue;
        EcModuleSymbol sym;
        sym.name = dt.name;
        sym.remark = dt.remark;

        std::string sig = "成员(" + std::to_string(dt.memberList.size()) + ")";
        if (!dt.memberList.empty()) {
            sig += ": ";
            const size_t show_n = std::min<size_t>(dt.memberList.size(), 6u);
            for (size_t i = 0; i < show_n; ++i) {
                if (i > 0u) sig += ", ";
                const auto& m = dt.memberList[i];
                sig += m.name;
                const std::string mt = format_module_type_name(mod, m.type);
                if (!mt.empty()) sig += "(" + mt + ")";
            }
            if (dt.memberList.size() > show_n) sig += "...";
        }
        sym.signature = std::move(sig);
        out_summary.public_types.push_back(std::move(sym));
    }

    // 4. 公开常量/资源
    for (const auto& c : mod.resource.constants) {
        if (c.hidden || !eobjparse::sections::IsConstantPublic(c.type)) continue;
        EcModuleSymbol sym;
        sym.name = c.name;
        sym.signature = format_module_const_sig(c);
        sym.remark = c.remark;
        out_summary.public_consts.push_back(std::move(sym));
    }
}

} // namespace

namespace decls_detail {

std::string resolve_module_class_name(const eobjparse::Project& mod,
                                      const eobjparse::sections::Assembly& a) {
    if (!a.name.empty()) return a.name;
    if (const auto* saved = mod.lostProgram.FindSavedName(a.id); saved && !saved->name.empty()) {
        return saved->name;
    }
    return std::string(extract_stripped_module_class_name(a.remark));
}

std::string const_stub_key(edk::ids::ResourceKind kind, std::string_view name) {
    std::string k;
    k.reserve(name.size() + 2u);
    k.push_back(static_cast<char>('0' + static_cast<int>(kind)));
    k.push_back('\x1F');
    k.append(name);
    return k;
}

void recompute_module_span_high_water(eobjparse::sections::ModuleRecords& mr) noexcept {
    uint32_t high = 0u;
    for (const auto& rec : mr.modules) {
        for (const auto& r : rec.ranges) {
            if (r.count == 0u) continue;
            const uint32_t end_low = edk::ids::Low24(r.id) + r.count - 1u;
            if (end_low > high) high = end_low;
        }
    }
    mr.spanHighWater = high;
}

void sync_aux_info2_records(eobjparse::Project& raw) {
    std::vector<eobjparse::sections::ClassPublicityRecord> recs;
    std::unordered_set<uint32_t> seen;
    recs.reserve(raw.program.assemblies.size());
    for (const auto& a : raw.program.assemblies) {
        if (!a.IsClass() || a.classFlags == 0u || a.id == 0u) continue;
        if (seen.insert(a.id).second) {
            recs.push_back({a.id, a.classFlags});
        }
    }
    raw.auxInfo2.records = std::move(recs);
    raw.auxInfo2.present = !raw.auxInfo2.records.empty() || !raw.auxInfo2.extraTrailing.empty();
    if (raw.auxInfo2.present) {
        store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::AuxInfo2);
    }
}

void remove_module_reference_stubs(eobjparse::Project& raw,
                                   const eobjparse::sections::ModuleRecord& rec,
                                   OldModuleStubSnapshot* out_snapshot) {
    if (rec.ranges.empty()) return;

    std::unordered_set<uint32_t> removed_asm_ids;
    std::unordered_set<uint32_t> removed_handler_ids;
    std::unordered_set<uint32_t> removed_dt_ids;
    std::unordered_set<uint32_t> removed_global_ids;
    std::unordered_set<uint32_t> removed_dll_ids;
    std::unordered_set<uint32_t> removed_const_ids;
    std::unordered_map<uint32_t, std::string> removed_asm_names;

    // 1. Collect assembly stubs (range Low24 match + contiguous assembly slice match)
    for (const auto& r : rec.ranges) {
        if (module_id_category(r.id) != 9u || r.count == 0u) continue;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (raw.program.assemblies[i].id == r.id) {
                const size_t end = std::min(raw.program.assemblies.size(), i + static_cast<size_t>(r.count));
                for (size_t k = i; k < end; ++k) {
                    const auto& a = raw.program.assemblies[k];
                    removed_asm_ids.insert(a.id);
                    if (a.IsClass() && !a.name.empty()) removed_asm_names[a.id] = a.name;
                    for (uint32_t mid : a.members) removed_handler_ids.insert(mid);
                }
                break;
            }
        }
    }
    for (const auto& a : raw.program.assemblies) {
        if (module_record_covers_cat_id(rec, a.id, 9u)) {
            removed_asm_ids.insert(a.id);
            if (a.IsClass() && !a.name.empty()) removed_asm_names[a.id] = a.name;
            for (uint32_t mid : a.members) removed_handler_ids.insert(mid);
        }
    }
    for (const auto& h : raw.program.handlers) {
        if (module_record_covers_cat_id(rec, h.id, 4u) || removed_asm_ids.contains(h.assembly)) {
            removed_handler_ids.insert(h.id);
        }
    }
    for (const auto& dt : raw.program.dataTypes) {
        if (module_record_covers_cat_id(rec, dt.id, 1u)) {
            removed_dt_ids.insert(dt.id);
        }
    }
    for (const auto& g : raw.program.globals) {
        if (module_record_covers_cat_id(rec, g.id, 5u)) {
            removed_global_ids.insert(g.id);
        }
    }
    for (const auto& d : raw.program.dllCommands) {
        if (module_record_covers_cat_id(rec, d.id, 10u)) {
            removed_dll_ids.insert(d.id);
        }
    }
    for (const auto& c : raw.resource.constants) {
        if (module_record_covers_cat_id(rec, c.id, 8u)) {
            removed_const_ids.insert(c.id);
        }
    }

    if (out_snapshot) {
        for (const auto& a : raw.program.assemblies) {
            if (!removed_asm_ids.contains(a.id)) continue;
            out_snapshot->had_any = true;
            if (a.IsClass() && !a.name.empty()) {
                out_snapshot->classes.try_emplace(a.name, a.id);
                out_snapshot->id_to_name.try_emplace(a.id, a.name);
            }
        }
        for (const auto& dt : raw.program.dataTypes) {
            if (!removed_dt_ids.contains(dt.id)) continue;
            out_snapshot->had_any = true;
            if (!dt.name.empty()) {
                out_snapshot->datatypes.try_emplace(dt.name, dt.id);
                out_snapshot->id_to_name.try_emplace(dt.id, dt.name);
                for (const auto& m : dt.memberList) {
                    if (!m.name.empty() && m.id != 0u) {
                        out_snapshot->dt_members.try_emplace(dt.name + '\x1F' + m.name, m.id);
                        out_snapshot->id_to_name.try_emplace(m.id, m.name);
                    }
                }
            }
        }
        for (const auto& h : raw.program.handlers) {
            if (!removed_handler_ids.contains(h.id)) continue;
            out_snapshot->had_any = true;
            if (h.name.empty()) continue;
            out_snapshot->id_to_name.try_emplace(h.id, h.name);
            if (auto it = removed_asm_names.find(h.assembly); it != removed_asm_names.end()) {
                out_snapshot->methods.try_emplace(it->second + '\x1F' + h.name, h.id);
            } else {
                out_snapshot->subs[h.name].push_back(h.id);
            }
        }
        for (const auto& g : raw.program.globals) {
            if (!removed_global_ids.contains(g.id)) continue;
            out_snapshot->had_any = true;
            if (!g.name.empty()) {
                out_snapshot->globals.try_emplace(g.name, g.id);
                out_snapshot->id_to_name.try_emplace(g.id, g.name);
            }
        }
        for (const auto& d : raw.program.dllCommands) {
            if (!removed_dll_ids.contains(d.id)) continue;
            out_snapshot->had_any = true;
            if (!d.name.empty()) {
                out_snapshot->dlls.try_emplace(d.name, d.id);
                out_snapshot->id_to_name.try_emplace(d.id, d.name);
            }
        }
        for (const auto& c : raw.resource.constants) {
            if (!removed_const_ids.contains(c.id)) continue;
            out_snapshot->had_any = true;
            if (!c.name.empty()) {
                out_snapshot->consts.try_emplace(const_stub_key(c.kind, c.name), c.id);
                out_snapshot->id_to_name.try_emplace(c.id, c.name);
            }
        }
    }

    if (!removed_handler_ids.empty() || !removed_asm_ids.empty()) {
        std::unordered_set<uint32_t> erased_handlers;
        store_detail::erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_handler_ids, erased_handlers);
        if (raw.program.mainMethod != 0u && erased_handlers.contains(raw.program.mainMethod)) {
            raw.program.mainMethod = 0u;
        }
        for (uint32_t hid : erased_handlers) {
            raw.extendedAttributes.RemoveForTarget(hid, 0u);
            raw.extendedAttributes.RemoveForOwner(hid);
        }
    }
    if (!removed_asm_ids.empty()) {
        std::erase_if(raw.program.assemblies, [&](const auto& a) { return removed_asm_ids.contains(a.id); });
        for (uint32_t aid : removed_asm_ids) {
            raw.extendedAttributes.RemoveForTarget(aid, 0u);
            raw.extendedAttributes.RemoveForOwner(aid);
        }
        sync_aux_info2_records(raw);
    }
    if (!removed_dt_ids.empty()) {
        std::erase_if(raw.program.dataTypes, [&](const auto& dt) { return removed_dt_ids.contains(dt.id); });
        for (uint32_t did : removed_dt_ids) {
            raw.extendedAttributes.RemoveForTarget(did, 0u);
            raw.extendedAttributes.RemoveForOwner(did);
        }
    }
    if (!removed_global_ids.empty()) {
        std::erase_if(raw.program.globals, [&](const auto& g) { return removed_global_ids.contains(g.id); });
        raw.program.storedGlobalVariableCount = static_cast<uint32_t>(raw.program.globals.size());
        raw.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(
            raw.program.globals, raw.Charset(), false);
        for (uint32_t gid : removed_global_ids) {
            raw.extendedAttributes.RemoveForTarget(gid, 0u);
        }
    }
    if (!removed_dll_ids.empty()) {
        std::erase_if(raw.program.dllCommands, [&](const auto& d) { return removed_dll_ids.contains(d.id); });
        for (uint32_t did : removed_dll_ids) {
            raw.extendedAttributes.RemoveForTarget(did, 0u);
            raw.extendedAttributes.RemoveForOwner(did);
        }
    }
    if (!removed_const_ids.empty()) {
        std::erase_if(raw.resource.constants, [&](const auto& c) { return removed_const_ids.contains(c.id); });
        raw.resource.rawConstantCollection.clear();
    }
}

bool module_has_stubbable_public_declarations(const eobjparse::Project& mod) {
    const bool has_aux2 = mod.auxInfo2.present;
    std::unordered_map<std::string, uint32_t> cls_counts;
    std::unordered_set<uint32_t> cls_ids;
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        cls_ids.insert(a.id);
        const std::string nm = resolve_module_class_name(mod, a);
        if (!nm.empty()) ++cls_counts[nm];
    }
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        if (has_aux2 && !a.IsPublicClass()) continue;
        const std::string nm = resolve_module_class_name(mod, a);
        if (!nm.empty() && cls_counts[nm] == 1u) return true;
    }
    std::unordered_map<std::string, uint32_t> dt_counts;
    for (const auto& dt : mod.program.dataTypes) {
        if (!dt.name.empty()) ++dt_counts[dt.name];
    }
    for (const auto& dt : mod.program.dataTypes) {
        if ((dt.flags & 1u) != 0u && !dt.name.empty() && dt_counts[dt.name] == 1u) return true;
    }
    for (const auto& h : mod.program.handlers) {
        if (h.IsPublic() && !h.name.empty() && !cls_ids.contains(h.assembly)) return true;
    }
    std::unordered_map<std::string, uint32_t> g_counts;
    for (const auto& g : mod.program.globals) {
        if (!g.name.empty()) ++g_counts[g.name];
    }
    for (const auto& g : mod.program.globals) {
        if ((g.flags & 0x0100u) != 0u && !g.name.empty() && g_counts[g.name] == 1u) return true;
    }
    std::unordered_map<std::string, uint32_t> dll_counts;
    for (const auto& d : mod.program.dllCommands) {
        if (!d.name.empty()) ++dll_counts[d.name];
    }
    for (const auto& d : mod.program.dllCommands) {
        if (d.IsPublic() && !d.name.empty() && dll_counts[d.name] == 1u) return true;
    }
    std::unordered_map<std::string, uint32_t> c_counts;
    for (const auto& c : mod.resource.constants) {
        if (!c.name.empty()) ++c_counts[const_stub_key(c.kind, c.name)];
    }
    for (const auto& c : mod.resource.constants) {
        if (!c.hidden && eobjparse::sections::IsConstantPublic(c.type) && !c.name.empty() &&
            c_counts[const_stub_key(c.kind, c.name)] == 1u) {
            return true;
        }
    }
    return false;
}

bool load_ec_module_and_summary(const std::string& path_utf8,
                                const std::string& password_utf8,
                                eobjparse::Project& out_mod,
                                EcModuleSummary& out_summary,
                                std::string& out_error) {
    out_summary = EcModuleSummary{};
    out_error.clear();
    out_summary.path = path_utf8;

    const std::filesystem::path fs_path = utf8_to_fs_path(path_utf8);
    if (!fs_path.empty()) {
        out_summary.name = fs_path_to_utf8(fs_path.stem());
    }

    std::error_code fs_ec;
    out_summary.file_exists =
        !fs_path.empty() && std::filesystem::is_regular_file(fs_path, fs_ec) && !fs_ec;
    if (!out_summary.file_exists) {
        out_error = "易模块文件不存在：" + path_utf8;
        return false;
    }

    auto loaded = eobjparse::LoadProjectFile(fs_path, password_utf8);
    if (!loaded) {
        const auto& diag = loaded.error();
        if (diag.code == "A0012") {
            out_summary.was_encrypted = true;
            out_summary.needs_password = true;
            out_summary.password_hint = try_read_ec_password_hint(fs_path);
        } else if (diag.code == "A0013") {
            out_summary.was_encrypted = true;
            out_summary.wrong_password = true;
            out_summary.password_hint = try_read_ec_password_hint(fs_path);
        }
        out_error = diag.code.empty() ? diag.message : (diag.code + ": " + diag.message);
        return false;
    }

    out_mod = std::move(*loaded);
    populate_ec_module_summary(out_mod, path_utf8, out_summary);
    return true;
}

} // namespace decls_detail

bool inspect_ec_module_file(const std::string& path_utf8,
                            const std::string& password_utf8,
                            EcModuleSummary& out_summary,
                            std::string& out_error) {
    eobjparse::Project mod;
    return decls_detail::load_ec_module_and_summary(path_utf8, password_utf8, mod, out_summary, out_error);
}

} // namespace easycore_ide::core
