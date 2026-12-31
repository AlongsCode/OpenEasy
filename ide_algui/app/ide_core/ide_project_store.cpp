#include <eobjparse/universal_controls.hpp>
#include <eobjparse/universal_events.hpp>
#include "ide_project_store.hpp"
#include "ide_window_types.hpp"
#include "ide_universal_symbols.hpp"

#include "../platform/ec_platform_cpp.h"
#include "easy_lang/ez_project.hpp"
#include "edk/abi.hpp"
#include "edk/runtime_identity.hpp"
#include "edk/form_layout.hpp"
#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/text.hpp"
#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <unordered_map>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide::core {

namespace {

// 原版 BuildStatementCall(0, 0xffff, 1, 0x6a, {})：一条空白可编辑语句行
eobjparse::bytes make_empty_statement_bytes() {
    static constexpr uint8_t kEmpty[] = {
        0x6A, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x01
    };
    eobjparse::bytes b;
    b.assign(kEmpty, sizeof(kEmpty));
    return b;
}

// 原版 BuildStatementCall(13 /* 返回 */, 0 /* ert/krnln */, 0, 0x6a, {NumberLiteral(0.0)})：
// 一条完整的 `返回 (0)` 语句（纯二进制令牌，与系统字符集无关）
eobjparse::bytes make_return_zero_statement_bytes() {
    static constexpr uint8_t kReturnZero[] = {
        0x6A,                                           // Token::CallStatement
        0x0D, 0x00, 0x00, 0x00,                         // command = 13 (返回)
        0x00, 0x00,                                     // library = 0 (ert / krnln)
        0x00, 0x00,                                     // flags = 0
        0x00, 0x00, 0x00, 0x00,                         // firstText len = 0
        0x00, 0x00, 0x00, 0x00,                         // secondText len = 0
        0x36,                                           // Token::NoCallTarget
        0x17,                                           // Token::NumberLiteral
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // double 0.0 (IEEE-754 LE)
        0x01                                            // Token::ArgumentsEnd
    };
    eobjparse::bytes b;
    b.assign(kReturnZero, sizeof(kReturnZero));
    return b;
}

std::array<eobjparse::u8, 16> generate_random_guid() {
    std::array<eobjparse::u8, 16> out{};
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    const uint64_t hi = gen();
    const uint64_t lo = gen();
    std::memcpy(out.data(), &hi, 8);
    std::memcpy(out.data() + 8, &lo, 8);
    out[6] = static_cast<eobjparse::u8>((out[6] & 0x0Fu) | 0x40u); // UUID v4
    out[8] = static_cast<eobjparse::u8>((out[8] & 0x3Fu) | 0x80u); // RFC 4122 variant
    return out;
}

bool write_temp_file(const std::filesystem::path& target,
                     const uint8_t* data, size_t size,
                     std::filesystem::path& out_tmp,
                     std::string& out_error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
    }

    std::random_device rd;
    const std::string suffix = ".tmp." + std::to_string(rd());
    fs::path tmp = target;
    tmp += utf8_to_fs_path(suffix);

    {
        std::ofstream ofs(tmp, std::ios::binary
#ifdef __cpp_lib_ios_noreplace
                          | std::ios::noreplace
#endif
        );
        if (!ofs) {
            out_error = "无法创建临时保存文件：" + fs_path_to_utf8(tmp);
            return false;
        }
        if (size > 0) {
            ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        }
        ofs.close();
        if (!ofs.good()) {
            out_error = "写入工程字节流失败：" + fs_path_to_utf8(tmp);
            fs::remove(tmp, ec);
            return false;
        }
    }
    out_tmp = std::move(tmp);
    return true;
}

bool commit_temp_to_target(const std::filesystem::path& tmp,
                           const std::filesystem::path& target,
                           std::string& out_error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        // 目标被占用等情况下，原地复制可能截断仍在使用的原件。
        out_error = "原子替换目标文件失败：" + fs_path_to_utf8(target) + " (" + ec.message() + ")";
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

bool write_bytes_atomic(const std::filesystem::path& target,
                        const uint8_t* data, size_t size,
                        std::string& out_error) {
    std::filesystem::path tmp;
    if (!write_temp_file(target, data, size, tmp, out_error)) return false;
    return commit_temp_to_target(tmp, target, out_error);
}

uint32_t next_project_serial(const eobjparse::Project& raw) {
    uint32_t serial = std::max(edk::ids::Low24(raw.program.allocatedId),
                               edk::ids::Low24(raw.moduleRecords.spanHighWater));
    auto take = [&](uint32_t id) {
        const uint32_t v = edk::ids::Low24(id);
        if (v > serial) serial = v;
    };
    for (const auto& mod : raw.moduleRecords.modules) {
        for (const auto& r : mod.ranges) {
            if (r.count == 0u) continue;
            const uint32_t end_low = edk::ids::Low24(r.id) + r.count - 1u;
            if (end_low > serial) serial = end_low;
        }
    }
    for (const auto& a : raw.program.assemblies) {
        take(a.id);
        for (uint32_t m : a.members) take(m);
        for (const auto& v : a.variableList) take(v.id);
    }
    for (const auto& h : raw.program.handlers) {
        take(h.id);
        for (const auto& p : h.argumentVariables) take(p.id);
        for (const auto& l : h.localVariables) take(l.id);
    }
    for (const auto& g : raw.program.globals) take(g.id);
    for (const auto& dt : raw.program.dataTypes) {
        take(dt.id);
        for (const auto& m : dt.memberList) take(m.id);
    }
    for (const auto& d : raw.program.dllCommands) {
        take(d.id);
        for (const auto& p : d.parameterList) take(p.id);
    }
    for (const auto& c : raw.resource.constants) take(c.id);
    for (const auto& f : raw.resource.forms) {
        take(f.id);
        for (const auto& u : f.units) take(u.id);
        for (const auto& m : f.menus) take(m.id);
    }
    return serial + 1u;
}

size_t total_form_units(const eobjparse::Project& raw) {
    size_t n = 0;
    for (const auto& f : raw.resource.forms) n += f.units.size();
    return n;
}

size_t total_form_menus(const eobjparse::Project& raw) {
    size_t n = 0;
    for (const auto& f : raw.resource.forms) n += f.menus.size();
    return n;
}

bool verify_written_project_file(const std::filesystem::path& tmp_path,
                                 const eobjparse::Project& expected,
                                 const std::string& password_utf8,
                                 bool preserve_encoding,
                                 SaveProjectStats* out_stats,
                                 std::string& out_error) {
    auto check = eobjparse::LoadProjectFile(tmp_path, password_utf8);
    if (!check) {
        out_error = "写出的 .e 候选文件回读校验失败（未覆盖原文件）：" +
                    (check.error().code.empty() ? check.error().message
                                                : (check.error().code + ": " + check.error().message));
        return false;
    }
    const auto& got = *check;
    const auto charset = preserve_encoding ? expected.Charset() : eobjparse::text::Charset::Utf8;
    if (got.Charset() != charset) {
        out_error = "写出的工程字符集与保存目标不一致。";
        return false;
    }
    const size_t exp_u = total_form_units(expected);
    const size_t got_u = total_form_units(got);
    const size_t exp_m = total_form_menus(expected);
    const size_t got_m = total_form_menus(got);
    if (got.program.assemblies.size() != expected.program.assemblies.size() ||
        got.program.handlers.size() != expected.program.handlers.size() ||
        got.program.globals.size() != expected.program.globals.size() ||
        got.program.dataTypes.size() != expected.program.dataTypes.size() ||
        got.program.dllCommands.size() != expected.program.dllCommands.size() ||
        got.resource.forms.size() != expected.resource.forms.size() ||
        got.resource.constants.size() != expected.resource.constants.size() ||
        got_u != exp_u || got_m != exp_m) {
        out_error = "写出的 .e 候选文件对象计数与编辑模型不一致（已中止覆写）：程序集 " +
                    std::to_string(got.program.assemblies.size()) + "/" + std::to_string(expected.program.assemblies.size()) +
                    "、子程序 " + std::to_string(got.program.handlers.size()) + "/" + std::to_string(expected.program.handlers.size()) +
                    "、窗口 " + std::to_string(got.resource.forms.size()) + "/" + std::to_string(expected.resource.forms.size()) +
                    "、组件 " + std::to_string(got_u) + "/" + std::to_string(exp_u) +
                    "、菜单 " + std::to_string(got_m) + "/" + std::to_string(exp_m);
        return false;
    }
    if (preserve_encoding) {
        for (const auto& before : expected.program.handlers) {
            const auto* after = got.program.FindHandler(before.id);
            if (!after || !std::ranges::equal(after->code.statements, before.code.statements) ||
                !std::ranges::equal(after->code.statementOffsets, before.code.statementOffsets)) {
                out_error = "回读校验发现子程序「" + before.name + "」的语句或行索引不一致。";
                return false;
            }
        }
    }
    if (out_stats) {
        out_stats->sections = got.sectionSlots.size();
        out_stats->assemblies = got.program.assemblies.size();
        out_stats->handlers = got.program.handlers.size();
        out_stats->forms = got.resource.forms.size();
        out_stats->units = got_u;
        out_stats->menus = got_m;
    }
    return true;
}

std::string trim_utf8(std::string_view sv) {
    size_t b = 0;
    size_t e = sv.size();
    while (b < e && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) ++b;
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) --e;
    return std::string(sv.substr(b, e - b));
}

std::string path_compare_key(std::string_view p) {
    std::string out = trim_utf8(p);
#ifdef _WIN32
    for (char& ch : out) {
        if (ch == '/') ch = '\\';
        else ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
#endif
    return out;
}

void ensure_section_slot(eobjparse::Project& raw, eobjparse::archive::SectionKind kind) {
    if (raw.sectionSlots.empty()) return;
    const uint32_t target_id = eobjparse::archive::SectionKindId(kind);
    for (const auto& s : raw.sectionSlots) {
        if (s.id == target_id) return;
    }
    eobjparse::SectionSlot slot;
    slot.id = target_id;
    slot.name = eobjparse::text::GbkToUtf8(eobjparse::archive::CanonicalSectionNameGbk(kind));
    slot.align = 0u;
    slot.important = (kind == eobjparse::archive::SectionKind::ProgramResource) ? 1u : 0u;
    auto insert_it = std::find_if(raw.sectionSlots.begin(), raw.sectionSlots.end(),
                                  [](const eobjparse::SectionSlot& s) {
                                      return s.id == eobjparse::archive::kClosingSectionId;
                                  });
    raw.sectionSlots.insert(insert_it, std::move(slot));
}

void erase_handlers_and_sync_pkg(eobjparse::Project& raw,
                                 const std::unordered_set<uint32_t>& asm_ids,
                                 const std::unordered_set<uint32_t>& member_ids,
                                 std::unordered_set<uint32_t>& out_erased_ids) {
    const bool sync_pkg = raw.packageInfo.present &&
                          raw.packageInfo.packageNames.size() == raw.program.handlers.size();
    std::vector<eobjparse::sections::Handler> kept_handlers;
    std::vector<std::string> kept_pkgs;
    kept_handlers.reserve(raw.program.handlers.size());
    if (sync_pkg) kept_pkgs.reserve(raw.packageInfo.packageNames.size());

    for (size_t i = 0; i < raw.program.handlers.size(); ++i) {
        const auto& h = raw.program.handlers[i];
        if (asm_ids.count(h.assembly) != 0 || member_ids.count(h.id) != 0) {
            out_erased_ids.insert(h.id);
            continue;
        }
        kept_handlers.push_back(std::move(raw.program.handlers[i]));
        if (sync_pkg) kept_pkgs.push_back(std::move(raw.packageInfo.packageNames[i]));
    }
    raw.program.handlers = std::move(kept_handlers);
    if (sync_pkg) {
        raw.packageInfo.packageNames = std::move(kept_pkgs);
    } else if (raw.packageInfo.present) {
        raw.packageInfo.packageNames.resize(raw.program.handlers.size());
    }
}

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

size_t count_persisted_modules(const eobjparse::sections::ModuleRecords& mr) noexcept {
    size_t n = 0;
    for (const auto& m : mr.modules) {
        if (!m.legacy) ++n;
    }
    return n;
}

} // namespace

std::filesystem::path utf8_to_fs_path(const std::string& utf8) {
    if (utf8.empty()) return {};
#ifdef _WIN32
    const int src_len = static_cast<int>(utf8.size());
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), src_len, nullptr, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (wlen <= 0) {
        // 兼容 Windows 命令行/资源管理器以本地代码页（ACP/GBK）传入的中文路径，避免 std::filesystem::path 抛异常崩溃
        cp = CP_ACP;
        flags = 0;
        wlen = MultiByteToWideChar(cp, flags, utf8.data(), src_len, nullptr, 0);
    }
    if (wlen > 0) {
        std::wstring ws(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(cp, flags, utf8.data(), src_len, ws.data(), wlen);
        return std::filesystem::path(std::move(ws));
    }
#endif
    return std::filesystem::path(std::u8string_view(
        reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

bool write_project_sidecar(const std::filesystem::path& path, std::string_view text, std::string& error) {
    return write_bytes_atomic(path, reinterpret_cast<const uint8_t*>(text.data()), text.size(), error);
}

std::string fs_path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

const char* template_kind_title(ProjectTemplateKind kind) noexcept {
    switch (kind) {
        case ProjectTemplateKind::WinForm:          return "Windows窗口程序";
        case ProjectTemplateKind::WinConsole:       return "Windows控制台程序";
        case ProjectTemplateKind::WinDll:           return "Windows动态链接库";
        case ProjectTemplateKind::WinModule:        return "Windows易语言模块";
        case ProjectTemplateKind::LinuxConsole:     return "Linux控制台程序";
        case ProjectTemplateKind::LinuxModule:      return "Linux易语言模块";
        case ProjectTemplateKind::UniversalApp:     return "全平台程序";
        case ProjectTemplateKind::AndroidNativeApp: return "安卓原生程序 (实验性)";
        case ProjectTemplateKind::HarmonyNativeApp: return "鸿蒙原生程序 (实验性)";
        default:                                    return "易语言工程";
    }
}

bool utf8_lossless_in_gbk(std::string_view utf8) {
    if (utf8.empty()) return true;
    bool all_ascii = true;
    for (unsigned char c : utf8) {
        if (c >= 0x80u) { all_ascii = false; break; }
    }
    if (all_ascii) return true;
    const std::string gbk = eobjparse::text::Utf8ToGbk(utf8);
    if (gbk.empty()) return false;
    return eobjparse::text::GbkToUtf8(gbk) == utf8;
}

bool project_has_non_gbk_text(const eobjparse::Project& raw) {
    auto bad = [](std::string_view sv) { return !utf8_lossless_in_gbk(sv); };
    if (raw.hasUserInfo) {
        if (bad(raw.userInfo.programName) || bad(raw.userInfo.programDescription) ||
            bad(raw.userInfo.author) || bad(raw.userInfo.copyright)) {
            return true;
        }
    }
    for (const auto& a : raw.program.assemblies) {
        if (bad(a.name) || bad(a.remark)) return true;
        for (const auto& v : a.variableList) {
            if (bad(v.name) || bad(v.remark)) return true;
        }
    }
    for (const auto& h : raw.program.handlers) {
        if (bad(h.name) || bad(h.remark)) return true;
        for (const auto& p : h.argumentVariables) if (bad(p.name) || bad(p.remark)) return true;
        for (const auto& l : h.localVariables) if (bad(l.name) || bad(l.remark)) return true;
    }
    for (const auto& g : raw.program.globals) if (bad(g.name) || bad(g.remark)) return true;
    for (const auto& dt : raw.program.dataTypes) {
        if (bad(dt.name) || bad(dt.remark)) return true;
        for (const auto& m : dt.memberList) if (bad(m.name) || bad(m.remark)) return true;
    }
    for (const auto& d : raw.program.dllCommands) {
        if (bad(d.name) || bad(d.remark) || bad(d.library) || bad(d.api)) return true;
        for (const auto& p : d.parameterList) if (bad(p.name) || bad(p.remark)) return true;
    }
    for (const auto& c : raw.resource.constants) {
        if (bad(c.name) || bad(c.remark)) return true;
        if (c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
            bad(c.decodedValue.text)) {
            return true;
        }
    }
    for (const auto& f : raw.resource.forms) {
        if (bad(f.name) || bad(f.remark)) return true;
        for (const auto& u : f.units) if (bad(u.name) || bad(u.remark) || bad(u.tag)) return true;
        for (const auto& m : f.menus) if (bad(m.caption) || bad(m.name) || bad(m.remark)) return true;
    }
    return false;
}

void sync_library_requirements(eobjparse::Project& raw) {
    if (!raw.hasProgram) return;
    for (auto& lib : raw.program.libraries) {
        if (lib.raw.empty()) {
            lib.wellFormed = true;
            lib.raw = eobjparse::sections::FormatLibraryDescriptor(lib);
        }
    }
    const size_t n = raw.program.libraries.size();
    if (raw.program.libraryRequirements.size() != n) {
        raw.program.libraryRequirements.resize(n);
    }
    const auto req_blobs = eobjparse::sections::EncodeLibraryRequirements(raw.program.libraryRequirements);
    raw.program.libMinCmdCountsRaw = req_blobs.commandCounts;
    raw.program.libMinTypeCountsRaw = req_blobs.typeCounts;
    raw.program.libMinConstCountsRaw = req_blobs.constantCounts;
}

bool sync_universal_form(eobjparse::Project& raw, size_t index, const SdkMetadataIndex& sdk) {
    using namespace eobjparse;
    if (index >= raw.resource.forms.size()) return false;
    auto& form = raw.resource.forms[index];
    const auto* layout = universal::layout(raw.resource, form);
    if (!layout || form.units.empty()) return false;
    const auto& text = layout->decodedValue.text;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(text.data(), text.size(),
                    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS),
        yyjson_doc_free);
    auto* window = yyjson_obj_get(yyjson_doc_get_root(doc.get()), "window");
    if (!yyjson_is_obj(window)) return false;
    const auto types = universal_types(sdk);
    std::unordered_map<std::string_view, const sections::FormUnit*> old;
    for (const auto& unit : form.units) old.emplace(unit.name, &unit);
    std::unordered_set<std::string> names{form.name};
    auto serial = next_project_serial(raw);
    std::vector<sections::FormUnit> units{form.units.front()};
    units.front().childIds.clear();
    auto dimension = [](yyjson_val* n, int fallback) {
        return yyjson_is_num(n) ? static_cast<int>(std::clamp(yyjson_get_num(n), -1e6, 1e6)) : fallback;
    };
    units.front().width = dimension(yyjson_obj_get(window, "width"), 400);
    units.front().height = dimension(yyjson_obj_get(window, "height"), 280);
    auto visit = [&](auto&& self, yyjson_val* children, size_t parent, unsigned depth) -> bool {
        if (!children) return true;
        if (depth > 64 || !yyjson_is_arr(children)) return false;
        size_t i, count;
        yyjson_val* node;
        yyjson_arr_foreach(children, i, count, node) {
            if (!yyjson_is_obj(node)) return false;
            auto field = [node](const char* key) {
                const char* value = yyjson_get_str(yyjson_obj_get(node, key));
                return value ? value : "";
            };
            std::string name = field("name");
            if (name.empty()) name = field("id");
            size_t next = parent;
            if (!name.empty()) {
                if (!names.insert(name).second) return false;
                const auto found = old.find(name);
                auto& u = units.emplace_back();
                if (found != old.end()) u = *found->second;
                else {
                    u.id = edk::ids::SetLow24(edk::ids::kKindFormUnit, serial++);
                    u.flags = 1;
                    u.complete = true;
                }
                u.name = std::move(name);
                const auto type = types.resolve(field("type"));
                if (type || !sdk.types().empty()) u.dataType = type;
                u.parent = units[parent].id;
                units[parent].childIds.push_back(u.id);
                u.childIds.clear();
                auto* rect = yyjson_obj_get(node, "rect");
                u.left = dimension(yyjson_arr_get(rect, 0), 0);
                u.top = dimension(yyjson_arr_get(rect, 1), 0);
                u.width = dimension(yyjson_arr_get(rect, 2), 0);
                u.height = dimension(yyjson_arr_get(rect, 3), 0);
                next = units.size() - 1;
            }
            if (!self(self, yyjson_obj_get(node, "children"), next, depth + 1)) return false;
        }
        return true;
    };
    if (!visit(visit, yyjson_obj_get(window, "children"), 0, 0)) return false;
    form.units = std::move(units);
    form.itemOrder.clear();
    form.rawUnitTable.clear();
    raw.program.allocatedId = std::max(raw.program.allocatedId, serial - 1);
    return true;
}

static void append_form(eobjparse::Project& raw, const std::string& fname, uint32_t& serial) {
    const bool universal = raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const uint32_t root_uid = edk::ids::SetLow24(edk::ids::kKindUnit, serial++);
    const uint32_t form_id  = edk::ids::SetLow24(edk::ids::kKindForm, serial++);
    raw.program.allocatedId = serial;

    eobjparse::sections::Form form;
    form.id = form_id;
    form.name = fname;
    form.record.assemblyId = 0u;

    eobjparse::sections::FormUnit root;
    root.id = root_uid;
    root.dataType = universal ? form.id : window_root_type(raw);
    root.name = fname;
    root.left = 50;
    root.top = 50;
    root.width = universal ? 400 : 380;
    root.height = universal ? 280 : 250;
    root.parent = 0u;
    root.flags = 1u;
    root.tabIndex = -1;
    root.complete = true;
    form.units.push_back(std::move(root));

    raw.resource.forms.push_back(std::move(form));
    raw.resource.present = true;
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);
}

bool insert_new_form(eobjparse::Project& raw,
                     std::string& out_form_name,
                     size_t& out_form_index,
                     size_t& out_assembly_index,
                     bool page) {
    out_assembly_index = std::string::npos;
    if (!raw.hasProgram) return false;

    const bool universal = raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    if (page && (!universal || raw.resource.forms.empty())) return false;
    if (!universal && !window_root_type(raw)) return false;

    auto form_name_used = [&](const std::string& cand) {
        for (const auto& f : raw.resource.forms) {
            if (f.name == cand) return true;
        }
        return universal && std::ranges::any_of(raw.resource.constants, [&](const auto& c) {
            return c.name == cand + "布局" || c.name == cand + "样式";
        });
    };
    std::string fname;
    if (universal && raw.resource.forms.empty()) fname = "主界面";
    for (int n = 1; fname.empty() && n < 10000; ++n) {
        std::string cand = (page ? "页面" : "窗口") + std::to_string(n);
        if (!form_name_used(cand)) { fname = std::move(cand); break; }
    }
    if (fname.empty()) return false;

    // Win32 defers its assembly until the first event. The AlGUI template includes a ready event.
    out_form_index = raw.resource.forms.size();
    auto serial = next_project_serial(raw);
    append_form(raw, fname, serial);
    out_form_name = fname;
    if (!universal) return true;

    auto& created = raw.resource.forms[out_form_index];
    auto add_text = [&](std::string name, std::string text) {
        auto& c = raw.resource.constants.emplace_back();
        c.id = edk::ids::SetLow24(0x18000000u, serial++);
        c.name = std::move(name);
        c.type = 0x10;
        c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        c.decodedValue.text = std::move(text);
        c.complete = true;
        return c.id;
    };
    const auto layout = add_text(fname + "布局", R"({"version":1,"window":{"title":")" + fname +
                                 R"(","width":400,"height":280,"children":[]}})");
    const auto style = add_text(fname + "样式", {});
    eobjparse::universal::set_resources(created, layout, style, page);
    raw.program.allocatedId = serial;
    if (!ensure_form_assembly(raw, out_form_index, out_assembly_index)) return false;
    auto& h = raw.program.handlers.emplace_back();
    h.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, ++raw.program.allocatedId);
    h.assembly = created.record.assemblyId;
    h.name = "_" + fname + "_创建完毕";
    h.code.statements = make_empty_statement_bytes();
    (void)eobjparse::program::ReindexHandlerBlocks(h.code);
    raw.program.assemblies[out_assembly_index].members.push_back(h.id);
    return true;
}

bool ensure_form_assembly(eobjparse::Project& raw,
                          size_t form_index,
                          size_t& out_assembly_index,
                          bool* out_created) {
    if (out_created) *out_created = false;
    out_assembly_index = std::string::npos;
    if (!raw.hasProgram || form_index >= raw.resource.forms.size()) return false;

    auto& form = raw.resource.forms[form_index];
    out_assembly_index = assembly_index_for_form(raw, form);
    if (out_assembly_index != std::string::npos) {
        form.record.assemblyId = raw.program.assemblies[out_assembly_index].id;
        return true;
    }

    uint32_t serial = next_project_serial(raw);
    const uint32_t win_asm_id = edk::ids::SetLow24(
        static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift, serial++);
    raw.program.allocatedId = serial;

    const std::string base = (eobjparse::universal::is_page(form) ? "页面程序集" : "窗口程序集") +
        std::string((!form.name.empty() && form.name[0] == '_') ? "" : "_") + form.name;
    std::string aname = base;
    auto asm_name_taken = [&](const std::string& cand) {
        for (const auto& a : raw.program.assemblies) {
            if (a.name == cand) return true;
        }
        return false;
    };
    for (int suffix = 1; asm_name_taken(aname) && suffix < 10000; ++suffix) {
        aname = base + std::to_string(suffix);
    }

    eobjparse::sections::Assembly a;
    a.id = win_asm_id;
    a.owner = form.id;
    a.name = std::move(aname);
    out_assembly_index = raw.program.assemblies.size();
    raw.program.assemblies.push_back(std::move(a));
    form.record.assemblyId = win_asm_id;
    if (out_created) *out_created = true;
    return true;
}

// Compiled references already use form IDs. Only the original text of
// pending expressions needs editing. Stage changes until all indices rebuild.
static bool rename_window_references(eobjparse::Project& raw, const std::string& from,
                                     const std::string& to) {
    using namespace eobjparse;
    std::vector<std::pair<size_t, sections::HandlerCode>> updates;
    const auto charset = raw.Charset();
    for (size_t hi = 0; hi < raw.program.handlers.size(); ++hi) {
        const auto& h = raw.program.handlers[hi];
        const auto shadow = [&](const auto& v) { return v.name == from; };
        const auto* a = raw.program.FindAssembly(h.assembly);
        if ((a && std::ranges::any_of(a->variableList, shadow)) ||
            std::ranges::any_of(h.argumentVariables, shadow) ||
            std::ranges::any_of(h.localVariables, shadow)) continue;
        const std::span<const u8> stream(h.code.statements.data(), h.code.statements.size());
        const auto rows = program::DecodeStatements(stream, charset);
        if (!rows) return false;
        ByteWriter out;
        size_t pos = 0;
        for (const auto& row : *rows) {
            if (!row.hasCall || !(row.flags & 0x40u) || row.firstText.empty()) continue;
            // DecodeStatements includes the on-disk terminator in firstText.
            std::string_view textRow(row.firstText);
            if (textRow.ends_with('\0')) textRow.remove_suffix(1);
            const auto updated = universal::Scope::rename_window(textRow, from, to);
            if (updated.empty()) continue;
            const auto len = row.offset + program::kCallFirstTextLenOffset;
            ByteReader reader(stream.subspan(len));
            u32 bytes;
            if (len < pos || !reader.U32(bytes) || bytes > reader.Remaining()) return false;
            const auto encoded = text::EncodeFromUtf8(updated, charset);
            if (text::DecodeToUtf8(encoded, charset) != updated) return false;
            out.Raw(stream.subspan(pos, len - pos));
            out.U32(static_cast<u32>(encoded.size() + 1));
            out.ZeroTerminatedRaw(encoded);
            pos = len + sizeof(u32) + bytes;
        }
        if (!pos) continue;
        out.Raw(stream.subspan(pos));
        sections::HandlerCode next;
        next.statements = std::move(out.buffer);
        if (!program::ReindexHandlerBlocks(next)) return false;
        next.offsets = program::DecodeStatementOffsets({next.statementOffsets.data(), next.statementOffsets.size()});
        updates.emplace_back(hi, std::move(next));
    }
    for (auto& [i, code] : updates) raw.program.handlers[i].code = std::move(code);
    return true;
}

// A page reference is a property of its host, never an arbitrary string in a layout.
bool rewrite_initial_pages(const std::string& text, const std::unordered_map<std::string, std::string>& targets,
                           std::string& updated) {
    updated.clear();
    if (targets.empty()) return true;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> source(
        yyjson_read(text.data(), text.size(),
                    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS),
        yyjson_doc_free);
    if (!source) return false;
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(
        yyjson_doc_mut_copy(source.get(), nullptr), yyjson_mut_doc_free);
    auto* window = yyjson_mut_obj_get(yyjson_mut_doc_get_root(doc.get()), "window");
    bool changed = false;
    auto visit = [&](auto&& self, yyjson_mut_val* node, int depth) -> bool {
        if (depth > 64 || !yyjson_mut_is_obj(node)) return false;
        const char* tag = yyjson_mut_get_str(yyjson_mut_obj_get(node, "type"));
        auto* initial = yyjson_mut_obj_get(node, "initialPage");
        if ((node == window || (tag && (std::string_view(tag) == "page_host" ||
                                       std::string_view(tag) == "页面容器"))) &&
            yyjson_mut_is_str(initial)) {
            if (auto it = targets.find(yyjson_mut_get_str(initial)); it != targets.end()) {
                if (it->second.empty()) yyjson_mut_obj_remove_key(node, "initialPage");
                else yyjson_mut_set_str(initial, it->second.c_str());
                changed = true;
            }
        }
        size_t i, count;
        yyjson_mut_val* child;
        yyjson_mut_arr_foreach(yyjson_mut_obj_get(node, "children"), i, count, child) {
            if (!self(self, child, depth + 1)) return false;
        }
        return true;
    };
    if (!visit(visit, window, 0)) return false;
    if (!changed) return true;
    std::unique_ptr<char, decltype(&std::free)> json(
        yyjson_mut_write(doc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr), std::free);
    if (!json) return false;
    updated = json.get();
    return true;
}

// Stage every affected layout before editing the project or renaming source symbols.
struct PageLinks {
    std::vector<std::pair<eobjparse::sections::ResourceConstant*, std::string>> edits;

    bool prepare(eobjparse::Project& raw, const std::string& from, const std::string& to) {
        const std::unordered_map<std::string, std::string> targets{{from, to}};
        for (const auto& f : raw.resource.forms) {
            auto* c = eobjparse::universal::layout(raw.resource, f);
            if (!c) return false;
            std::string value;
            if (!rewrite_initial_pages(c->decodedValue.text, targets, value)) return false;
            if (!value.empty()) edits.emplace_back(c, std::move(value));
        }
        return true;
    }

    void commit() {
        for (auto& [c, value] : edits) {
            c->decodedValue.text = std::move(value);
            c->rawBody.clear();
            c->rawValue.clear();
        }
    }
};

bool rename_form(eobjparse::Project& raw,
                 size_t form_index,
                 const std::string& new_name_utf8,
                 std::string& out_error) {
    out_error.clear();
    if (form_index >= raw.resource.forms.size()) {
        out_error = "窗口索引越界";
        return false;
    }
    const std::string name = trim_utf8(new_name_utf8);
    if (name.empty()) {
        out_error = "窗口名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "窗口名称不能包含逗号或换行符";
        return false;
    }
    for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
        if (i != form_index && raw.resource.forms[i].name == name) {
            out_error = "已存在同名窗口：" + name;
            return false;
        }
    }

    auto& form = raw.resource.forms[form_index];
    const std::string old_name = form.name;
    if (old_name == name) return true;
    if (eobjparse::universal::is_form(form)) {
        if (form_index == 0 || name.find_first_of(" .()\t#&\"") != name.npos ||
            name.contains("。") || name.contains("．") || name.contains("（") || name.contains("）")) {
            out_error = form_index == 0 ? "请在属性栏修改主界面的标题" : "窗口名必须是有效的标识符";
            return false;
        }
        const auto ids = eobjparse::universal::describe(form);
        for (const auto& c : raw.resource.constants) {
            if ((c.name == name + "布局" && c.id != ids.layoutId) ||
                (c.name == name + "样式" && c.id != ids.styleId)) {
                out_error = "窗口布局或样式常量重名";
                return false;
            }
        }
        for (const auto& f : raw.resource.forms)
            for (const auto& u : f.units)
                if (u.name == name) { out_error = "窗口名和组件重名"; return false; }
        const auto events = eobjparse::universal::form_events(ids.page);
        auto event_for = [&](const std::string& owner, const std::string& handler) {
            return std::ranges::find_if(events, [&](const auto& e) {
                return handler == "_" + owner + "_" + std::string(e.name);
            });
        };
        for (const auto& h : raw.program.handlers) {
            if (h.assembly == form.record.assemblyId && event_for(name, h.name) != events.end()) {
                out_error = "已有同名事件子程序";
                return false;
            }
        }
        PageLinks links;
        if (ids.page && !links.prepare(raw, old_name, name)) {
            out_error = "无法更新初始页面，请先检查窗口布局";
            return false;
        }
        if (!rename_window_references(raw, old_name, name)) {
            out_error = "无法安全更新窗口引用，请先检查程序代码";
            return false;
        }
        links.commit();
        for (auto& c : raw.resource.constants) {
            if (c.id == ids.layoutId) c.name = name + "布局";
            if (c.id == ids.styleId) c.name = name + "样式";
        }
        for (auto& h : raw.program.handlers) {
            if (h.assembly != form.record.assemblyId) continue;
            if (const auto e = event_for(old_name, h.name); e != events.end())
                h.name = "_" + name + "_" + std::string(e->name);
        }
    }
    form.name = name;
    if (!form.units.empty()) {
        form.units[0].name = name;
        if (form.units[0].complete) {
            form.units[0].rawPayload.clear();
        }
        form.rawUnitTable.clear();
    }

    // 仅跟随改名默认程序集，保留用户自行指定的名称。
    const std::string prefix = eobjparse::universal::is_page(form) ? "页面程序集" : "窗口程序集";
    const uint32_t form_id = form.id;
    const uint32_t linked_asm_id = form.record.assemblyId;
    for (size_t ai = 0; ai < raw.program.assemblies.size(); ++ai) {
        auto& a = raw.program.assemblies[ai];
        const bool is_linked = (linked_asm_id != 0u && a.id == linked_asm_id) ||
                               (a.IsWindow() && form_id != 0u && a.owner == form_id);
        if (!is_linked) continue;

        const bool matches_old =
            a.name == (prefix + "_" + old_name) ||
            (!old_name.empty() && old_name[0] == '_' && a.name == (prefix + old_name)) ||
            a.name == old_name;
        if (matches_old) {
            std::string cand = prefix + "_" + name;
            auto name_taken = [&](const std::string& s) {
                for (size_t j = 0; j < raw.program.assemblies.size(); ++j) {
                    if (j != ai && raw.program.assemblies[j].name == s) return true;
                }
                return false;
            };
            if (name_taken(cand)) {
                for (int suffix = 2; suffix < 10000; ++suffix) {
                    std::string alt = cand + "_" + std::to_string(suffix);
                    if (!name_taken(alt)) {
                        cand = std::move(alt);
                        break;
                    }
                }
            }
            a.name = std::move(cand);
        }
        break;
    }
    return true;
}

bool delete_form(eobjparse::Project& raw,
                 size_t form_index,
                 std::string& out_error) {
    out_error.clear();
    if (form_index >= raw.resource.forms.size()) {
        out_error = "窗口索引越界";
        return false;
    }
    if (form_index == 0 && eobjparse::universal::is_form(raw.resource.forms.front())) {
        out_error = "全平台程序需要保留主界面";
        return false;
    }
    const bool is_winform_target =
        !raw.hasSystemInfo ||
        raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm;
    if (is_winform_target && raw.resource.forms.size() <= 1u) {
        out_error = "Windows 窗口程序至少需要保留一个窗口，不能删除最后一个窗口";
        return false;
    }

    const auto& form = raw.resource.forms[form_index];
    const uint32_t form_id = form.id;
    const uint32_t linked_asm_id = form.record.assemblyId;

    std::unordered_set<uint32_t> removed_asm_ids;
    std::unordered_set<uint32_t> removed_member_ids;
    for (const auto& a : raw.program.assemblies) {
        const bool is_linked = (linked_asm_id != 0u && a.id == linked_asm_id) ||
                               (a.IsWindow() && form_id != 0u && a.owner == form_id);
        if (is_linked) {
            removed_asm_ids.insert(a.id);
            for (uint32_t mid : a.members) removed_member_ids.insert(mid);
        }
    }
    if (!is_winform_target && !removed_asm_ids.empty() &&
        removed_asm_ids.size() >= raw.program.assemblies.size()) {
        out_error = "不能删除工程中唯一剩余的程序集";
        return false;
    }

    if (eobjparse::universal::is_page(form)) {
        PageLinks links;
        if (!links.prepare(raw, form.name, {})) {
            out_error = "无法清除初始页面，请先检查窗口布局";
            return false;
        }
        links.commit();
    }
    std::unordered_set<uint32_t> erased_handlers;
    erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_member_ids, erased_handlers);
    if (raw.program.mainMethod != 0u && erased_handlers.count(raw.program.mainMethod) != 0u) {
        raw.program.mainMethod = 0u;
    }

    raw.program.assemblies.erase(
        std::remove_if(raw.program.assemblies.begin(), raw.program.assemblies.end(),
                       [&](const eobjparse::sections::Assembly& a) {
                           return removed_asm_ids.count(a.id) != 0u;
                       }),
        raw.program.assemblies.end());

    if (const auto resources = eobjparse::universal::describe(form); resources.id) {
        std::erase_if(raw.resource.constants, [&](const auto& c) {
            return c.id == resources.layoutId || c.id == resources.styleId;
        });
    }
    raw.resource.forms.erase(raw.resource.forms.begin() + static_cast<std::ptrdiff_t>(form_index));
    return true;
}

bool rename_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     const std::string& new_name_utf8,
                     std::string& out_error) {
    out_error.clear();
    if (asm_index >= raw.program.assemblies.size()) {
        out_error = "程序集索引越界";
        return false;
    }
    if (raw.program.assemblies[asm_index].IsWindow()) {
        out_error = "窗口程序集不能直接重命名，请重命名对应的窗口";
        return false;
    }
    const std::string name = trim_utf8(new_name_utf8);
    if (name.empty()) {
        out_error = "程序集名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "程序集名称不能包含逗号或换行符";
        return false;
    }
    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
        if (i != asm_index && raw.program.assemblies[i].name == name) {
            out_error = "已存在同名程序集或类模块：" + name;
            return false;
        }
    }
    raw.program.assemblies[asm_index].name = name;
    return true;
}

bool delete_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     std::string& out_error) {
    out_error.clear();
    if (asm_index >= raw.program.assemblies.size()) {
        out_error = "程序集索引越界";
        return false;
    }
    const auto& target_asm = raw.program.assemblies[asm_index];
    if (target_asm.IsWindow()) {
        out_error = "窗口程序集不能直接删除，请删除对应的窗口";
        return false;
    }
    const bool is_winform_target =
        !raw.hasSystemInfo ||
        raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm;
    if ((!is_winform_target || raw.resource.forms.empty()) && raw.program.assemblies.size() <= 1u) {
        out_error = "工程至少需要保留一个程序集，不能删除最后一个程序集";
        return false;
    }

    const uint32_t asm_id = target_asm.id;
    std::unordered_set<uint32_t> removed_asm_ids{asm_id};
    std::unordered_set<uint32_t> removed_member_ids(target_asm.members.begin(), target_asm.members.end());

    std::unordered_set<uint32_t> erased_handlers;
    erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_member_ids, erased_handlers);

    raw.program.assemblies.erase(raw.program.assemblies.begin() + static_cast<std::ptrdiff_t>(asm_index));

    if (raw.auxInfo2.present) {
        raw.auxInfo2.records.erase(
            std::remove_if(raw.auxInfo2.records.begin(), raw.auxInfo2.records.end(),
                           [asm_id](const eobjparse::sections::ClassPublicityRecord& r) {
                               return r.classId == asm_id;
                           }),
            raw.auxInfo2.records.end());
    }

    if (raw.program.mainMethod != 0u && erased_handlers.count(raw.program.mainMethod) != 0u) {
        uint32_t replacement = 0u;
        for (const auto& h : raw.program.handlers) {
            if (h.name == "_启动子程序") {
                const auto* owner = raw.program.FindAssembly(h.assembly);
                if (!owner || owner->IsOrdinary()) {
                    replacement = h.id;
                    break;
                }
                if (replacement == 0u) replacement = h.id;
            }
        }
        raw.program.mainMethod = replacement;
    }
    return true;
}

namespace {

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

std::string resolve_module_class_name(const eobjparse::Project& mod,
                                      const eobjparse::sections::Assembly& a) {
    if (!a.name.empty()) return a.name;
    if (const auto* saved = mod.lostProgram.FindSavedName(a.id); saved && !saved->name.empty()) {
        return saved->name;
    }
    return std::string(extract_stripped_module_class_name(a.remark));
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
        ensure_section_slot(raw, eobjparse::archive::SectionKind::AuxInfo2);
    }
}

struct OldModuleStubSnapshot {
    std::unordered_map<std::string, uint32_t> classes;
    std::unordered_map<std::string, uint32_t> datatypes;
    std::unordered_map<std::string, uint32_t> dt_members; // dt_name + '\x1F' + mem_name
    std::unordered_map<std::string, uint32_t> globals;
    std::unordered_map<std::string, uint32_t> dlls;
    std::unordered_map<std::string, uint32_t> consts; // kind_char + '\x1F' + name
    std::unordered_map<std::string, std::vector<uint32_t>> subs;
    std::unordered_map<std::string, uint32_t> methods; // cls_name + '\x1F' + method_name
    std::unordered_map<uint32_t, std::string> id_to_name;
    bool had_any = false;
};

std::string const_stub_key(edk::ids::ResourceKind kind, std::string_view name) {
    std::string k;
    k.reserve(name.size() + 2u);
    k.push_back(static_cast<char>('0' + static_cast<int>(kind)));
    k.push_back('\x1F');
    k.append(name);
    return k;
}

void remove_module_reference_stubs(eobjparse::Project& raw,
                                   const eobjparse::sections::ModuleRecord& rec,
                                   OldModuleStubSnapshot* out_snapshot = nullptr) {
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
        erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_handler_ids, erased_handlers);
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

// 为 raw.moduleRecords.modules[mod_index] 同步该 .ec 模块的全部公开声明签名桩：
// - 严格按类别分配连续 Low24 区间（单段 <= 0xFFFF）写入 rec.ranges/rec.rawRanges，
//   保证 EasyCL AnalyzeModuleMerge/CollectRange 零 M0102 错误且 removeHiddenAssemblies 精准保活；
// - 先分配全部顶层桩 ID，再在第二遍分配成员/参数 ID，绝不在顶层区间内穿插子对象 ID；
// - 刷新替换已有桩时自动重映射宿主声明引用并保留旧 ID 名字表，避免宿主变量/类型悬空。
void sync_module_reference_stubs(eobjparse::Project& raw,
                                 size_t mod_index,
                                 const eobjparse::Project& mod,
                                 bool* out_changed = nullptr) {
    if (out_changed) *out_changed = false;
    if (mod_index >= raw.moduleRecords.modules.size()) return;
    auto& rec = raw.moduleRecords.modules[mod_index];
    if (rec.legacy) return;

    const auto charset = raw.Charset();
    OldModuleStubSnapshot old_snap;
    const bool had_old_ranges = !rec.ranges.empty();
    if (had_old_ranges) {
        remove_module_reference_stubs(raw, rec, &old_snap);
        rec.ranges.clear();
        rec.rawRanges.clear();
        rec.idSpan = 0u;
    }

    // 1. 收集模块中可被 AnalyzeModuleMerge 无歧义匹配的公开声明
    const bool has_aux2 = mod.auxInfo2.present;
    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*> mod_class_by_id;
    std::unordered_map<std::string, uint32_t> total_cls_counts;
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        mod_class_by_id[a.id] = &a;
        const std::string nm = resolve_module_class_name(mod, a);
        if (!nm.empty()) ++total_cls_counts[nm];
    }
    struct PubClassSpec {
        const eobjparse::sections::Assembly* src = nullptr;
        std::string name;
    };
    std::vector<PubClassSpec> pub_classes;
    std::unordered_set<uint32_t> stubbed_mod_class_ids;
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        if (has_aux2 && !a.IsPublicClass()) continue;
        std::string nm = resolve_module_class_name(mod, a);
        if (nm.empty() || total_cls_counts[nm] != 1u) continue;
        stubbed_mod_class_ids.insert(a.id);
        pub_classes.push_back({&a, std::move(nm)});
    }

    std::unordered_map<std::string, uint32_t> total_dt_counts;
    for (const auto& dt : mod.program.dataTypes) {
        if (!dt.name.empty()) ++total_dt_counts[dt.name];
    }
    std::vector<const eobjparse::sections::DataType*> pub_dts;
    for (const auto& dt : mod.program.dataTypes) {
        if ((dt.flags & 1u) == 0u || dt.name.empty()) continue;
        if (total_dt_counts[dt.name] != 1u) continue;
        pub_dts.push_back(&dt);
    }

    // 统计每个类内的全部方法名出现次数，防止类内重名方法在 FindModuleMethod 中报歧义
    std::unordered_map<uint32_t, std::unordered_map<std::string, uint32_t>> cls_method_counts;
    for (const auto& h : mod.program.handlers) {
        if (stubbed_mod_class_ids.contains(h.assembly) && !h.name.empty()) {
            ++cls_method_counts[h.assembly][h.name];
        }
    }
    struct PubMethodSpec {
        size_t stub_cls_offset = 0u;
        const eobjparse::sections::Handler* src = nullptr;
    };
    std::unordered_map<uint32_t, size_t> mod_cls_to_offset;
    for (size_t i = 0; i < pub_classes.size(); ++i) {
        mod_cls_to_offset[pub_classes[i].src->id] = i;
    }
    std::vector<PubMethodSpec> pub_methods;
    std::vector<const eobjparse::sections::Handler*> pub_subs;
    for (const auto& h : mod.program.handlers) {
        if (!h.IsPublic() || h.name.empty()) continue;
        if (mod_class_by_id.contains(h.assembly)) {
            if (h.name == "_初始化" || h.name == "_销毁") continue;
            auto it = mod_cls_to_offset.find(h.assembly);
            if (it == mod_cls_to_offset.end()) continue;
            if (cls_method_counts[h.assembly][h.name] != 1u) continue;
            pub_methods.push_back({it->second, &h});
        } else {
            pub_subs.push_back(&h);
        }
    }

    std::unordered_map<std::string, uint32_t> total_global_counts;
    for (const auto& g : mod.program.globals) {
        if (!g.name.empty()) ++total_global_counts[g.name];
    }
    std::vector<const eobjparse::sections::Variable*> pub_globals;
    for (const auto& g : mod.program.globals) {
        if ((g.flags & 0x0100u) == 0u || g.name.empty()) continue;
        if (total_global_counts[g.name] != 1u) continue;
        pub_globals.push_back(&g);
    }

    std::unordered_map<std::string, uint32_t> total_dll_counts;
    for (const auto& d : mod.program.dllCommands) {
        if (!d.name.empty()) ++total_dll_counts[d.name];
    }
    std::vector<const eobjparse::sections::DllCommand*> pub_dlls;
    for (const auto& d : mod.program.dllCommands) {
        if (!d.IsPublic() || d.name.empty()) continue;
        if (total_dll_counts[d.name] != 1u) continue;
        pub_dlls.push_back(&d);
    }

    std::unordered_map<std::string, uint32_t> total_const_counts;
    for (const auto& c : mod.resource.constants) {
        if (!c.name.empty()) ++total_const_counts[const_stub_key(c.kind, c.name)];
    }
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_val;
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_pic;
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_snd;
    for (const auto& c : mod.resource.constants) {
        if (c.hidden || !eobjparse::sections::IsConstantPublic(c.type) || c.name.empty()) continue;
        if (total_const_counts[const_stub_key(c.kind, c.name)] != 1u) continue;
        if (c.kind == edk::ids::ResourceKind::Picture) pub_consts_pic.push_back(&c);
        else if (c.kind == edk::ids::ResourceKind::Sound) pub_consts_snd.push_back(&c);
        else pub_consts_val.push_back(&c);
    }

    const bool has_any_new =
        !pub_classes.empty() || !pub_dts.empty() || !pub_methods.empty() || !pub_subs.empty() ||
        !pub_globals.empty() || !pub_dlls.empty() ||
        !pub_consts_val.empty() || !pub_consts_pic.empty() || !pub_consts_snd.empty();
    if (!has_any_new) {
        recompute_module_span_high_water(raw.moduleRecords);
        if (out_changed) *out_changed = had_old_ranges;
        return;
    }

    // 2. 支持库槽位映射（模块支持库槽 -> 宿主支持库槽）
    std::unordered_map<uint16_t, uint16_t> mod_lib_remap;
    for (size_t ms = 0; ms < mod.program.libraries.size(); ++ms) {
        const auto& mlib = mod.program.libraries[ms];
        for (size_t hs = 0; hs < raw.program.libraries.size(); ++hs) {
            const auto& hlib = raw.program.libraries[hs];
            if (eobjparse::library_identity::same(mlib.file, mlib.guid, hlib.file, hlib.guid)) {
                mod_lib_remap[static_cast<uint16_t>(ms)] = static_cast<uint16_t>(hs);
                break;
            }
        }
    }

    uint32_t next_serial = next_project_serial(raw);
    auto append_range_chunked = [&](uint32_t hi_bits, uint32_t start_serial, uint32_t count) {
        constexpr uint32_t kMaxChunk = 0xFFFFu;
        uint32_t off = 0u;
        while (off < count) {
            const uint32_t chunk = std::min(count - off, kMaxChunk);
            const eobjparse::sections::ModuleIdRange r{
                edk::ids::SetLow24(hi_bits, start_serial + off), chunk};
            rec.ranges.push_back(r);
            rec.rawRanges.push_back(r);
            rec.idSpan += chunk;
            off += chunk;
        }
    };

    std::unordered_map<uint32_t, uint32_t> mod_type_remap;
    std::unordered_map<uint32_t, uint32_t> mod_id_to_stub_id;
    std::unordered_map<uint32_t, uint32_t> old_to_new;

    // ---- Phase 1: 严格连续分配全部顶层桩 ID（不含成员/参数子 ID） ----

    // 1a) 公开类模块桩 (0x49xxxxxx)
    const size_t cls_base_idx = raw.program.assemblies.size();
    if (!pub_classes.empty()) {
        const uint32_t cls_hi = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << edk::ids::kKindShift;
        const uint32_t cls_start = next_serial;
        raw.program.assemblies.reserve(raw.program.assemblies.size() + pub_classes.size() + (pub_subs.empty() ? 0u : 1u));
        for (const auto& pc : pub_classes) {
            eobjparse::sections::Assembly stub;
            stub.id = edk::ids::SetLow24(cls_hi, next_serial++);
            stub.classFlags = pc.src->classFlags | 1u | 2u; // bit0=公开, bit1=隐藏
            stub.name = pc.name;
            stub.remark = pc.src->remark;
            mod_type_remap[pc.src->id] = stub.id;
            mod_id_to_stub_id[pc.src->id] = stub.id;
            if (auto it = old_snap.classes.find(stub.name); it != old_snap.classes.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.assemblies.push_back(std::move(stub));
        }
        append_range_chunked(cls_hi, cls_start, static_cast<uint32_t>(pub_classes.size()));
    }

    // 1b) 非类公开子程序容器壳 __HIDDEN_TEMP_MOD__ (0x09xxxxxx)
    size_t container_asm_idx = std::string::npos;
    uint32_t container_asm_id = 0u;
    if (!pub_subs.empty()) {
        const uint32_t cont_serial = next_serial++;
        eobjparse::sections::Assembly cont;
        cont.id = edk::ids::SetLow24(edk::ids::kKindAssembly, cont_serial);
        cont.name = "__HIDDEN_TEMP_MOD__";
        container_asm_id = cont.id;
        container_asm_idx = raw.program.assemblies.size();
        raw.program.assemblies.push_back(std::move(cont));
        append_range_chunked(edk::ids::kKindAssembly, cont_serial, 1u);
    }

    // 1c) 公开自定义数据类型桩 (0x41xxxxxx)
    const size_t dt_base_idx = raw.program.dataTypes.size();
    if (!pub_dts.empty()) {
        const uint32_t dt_start = next_serial;
        raw.program.dataTypes.reserve(raw.program.dataTypes.size() + pub_dts.size());
        for (const auto* src : pub_dts) {
            eobjparse::sections::DataType stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindDataType, next_serial++);
            stub.flags = src->flags | 0x02u; // bit0=公开, bit1=隐藏
            stub.name = src->name;
            stub.remark = src->remark;
            mod_type_remap[src->id] = stub.id;
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.datatypes.find(stub.name); it != old_snap.datatypes.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.dataTypes.push_back(std::move(stub));
        }
        append_range_chunked(edk::ids::kKindDataType, dt_start, static_cast<uint32_t>(pub_dts.size()));
    }

    auto remap_mod_type = [&](uint32_t t) -> uint32_t {
        if (t == 0u || (t & 0x80000000u) != 0u) return t;
        if (const auto it = mod_type_remap.find(t); it != mod_type_remap.end()) {
            return it->second;
        }
        const uint32_t hi = (t >> 16u);
        if (hi > 0u && hi < 0x100u) {
            const uint16_t src_slot = static_cast<uint16_t>(hi - 1u);
            if (const auto it = mod_lib_remap.find(src_slot); it != mod_lib_remap.end()) {
                return (static_cast<uint32_t>(it->second + 1u) << 16u) | (t & 0xFFFFu);
            }
        }
        return t;
    };

    // 1d) 公开类方法桩 + 非类公开子程序桩 (0x04xxxxxx)
    const size_t h_base_idx = raw.program.handlers.size();
    const size_t total_pub_handlers = pub_methods.size() + pub_subs.size();
    if (total_pub_handlers > 0u) {
        const uint32_t h_start = next_serial;
        raw.program.handlers.reserve(raw.program.handlers.size() + total_pub_handlers);
        const eobjparse::bytes empty_stmt = make_empty_statement_bytes();
        eobjparse::sections::HandlerCode empty_code;
        empty_code.statements = empty_stmt;
        (void)eobjparse::program::ReindexHandlerBlocks(empty_code);
        empty_code.offsets = eobjparse::program::DecodeStatementOffsets(
            {empty_code.statementOffsets.data(), empty_code.statementOffsets.size()});

        for (const auto& pm : pub_methods) {
            auto& owner_cls = raw.program.assemblies[cls_base_idx + pm.stub_cls_offset];
            eobjparse::sections::Handler stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, next_serial++);
            stub.assembly = owner_cls.id;
            stub.flags = pm.src->flags | 0x08u;
            stub.resultType = remap_mod_type(pm.src->resultType);
            stub.name = pm.src->name;
            stub.remark = pm.src->remark;
            stub.code = empty_code;
            mod_id_to_stub_id[pm.src->id] = stub.id;
            owner_cls.members.push_back(stub.id);
            owner_cls.memberIdsRaw.clear();
            if (auto it = old_snap.methods.find(owner_cls.name + '\x1F' + stub.name);
                it != old_snap.methods.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.handlers.push_back(std::move(stub));
        }
        std::unordered_map<std::string, size_t> sub_seen_rank;
        for (const auto* src : pub_subs) {
            eobjparse::sections::Handler stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, next_serial++);
            stub.assembly = container_asm_id;
            stub.flags = src->flags | 0x08u;
            stub.resultType = remap_mod_type(src->resultType);
            stub.name = src->name;
            stub.remark = src->remark;
            stub.code = empty_code;
            mod_id_to_stub_id[src->id] = stub.id;
            raw.program.assemblies[container_asm_idx].members.push_back(stub.id);
            raw.program.assemblies[container_asm_idx].memberIdsRaw.clear();
            const size_t rank = sub_seen_rank[stub.name]++;
            if (auto it = old_snap.subs.find(stub.name);
                it != old_snap.subs.end() && rank < it->second.size()) {
                old_to_new[it->second[rank]] = stub.id;
            }
            raw.program.handlers.push_back(std::move(stub));
        }
        if (raw.packageInfo.present) {
            raw.packageInfo.packageNames.resize(raw.program.handlers.size());
        }
        append_range_chunked(edk::ids::kKindSubprogram, h_start, static_cast<uint32_t>(total_pub_handlers));
    }

    // 1e) 公开全局变量桩 (0x05xxxxxx)
    if (!pub_globals.empty()) {
        const uint32_t g_start = next_serial;
        raw.program.globals.reserve(raw.program.globals.size() + pub_globals.size());
        for (const auto* src : pub_globals) {
            eobjparse::sections::Variable stub = *src;
            stub.decoded = true;
            stub.id = edk::ids::SetLow24(edk::ids::kKindVariable, next_serial++);
            stub.flags = static_cast<uint16_t>(src->flags | 0x0200u); // 保留 0x0100 公开位 + 置 0x0200 隐藏位
            stub.type = remap_mod_type(src->type);
            stub.rawBody.clear();
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.globals.find(stub.name); it != old_snap.globals.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.globals.push_back(std::move(stub));
        }
        raw.program.storedGlobalVariableCount = static_cast<uint32_t>(raw.program.globals.size());
        raw.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(
            raw.program.globals, charset, false);
        append_range_chunked(edk::ids::kKindVariable, g_start, static_cast<uint32_t>(pub_globals.size()));
    }

    // 1f) 公开 DLL 命令桩 (0x0Axxxxxx)
    const size_t dll_base_idx = raw.program.dllCommands.size();
    if (!pub_dlls.empty()) {
        const uint32_t dll_start = next_serial;
        raw.program.dllCommands.reserve(raw.program.dllCommands.size() + pub_dlls.size());
        for (const auto* src : pub_dlls) {
            eobjparse::sections::DllCommand stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindDllCommand, next_serial++);
            stub.flags = src->flags | eobjparse::sections::kDllCommandHiddenFlag;
            stub.returnType = remap_mod_type(src->returnType);
            stub.name = src->name;
            stub.remark = src->remark;
            stub.library = src->library;
            stub.api = src->api;
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.dlls.find(stub.name); it != old_snap.dlls.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.dllCommands.push_back(std::move(stub));
        }
        append_range_chunked(edk::ids::kKindDllCommand, dll_start, static_cast<uint32_t>(pub_dlls.size()));
    }

    // 1g) 公开常量 / 图片 / 声音资源桩 (0x18 / 0x28 / 0x38)
    auto append_const_group = [&](const std::vector<const eobjparse::sections::ResourceConstant*>& group,
                                  uint32_t hi_bits,
                                  bool binary_placeholder) {
        if (group.empty()) return;
        const uint32_t c_start = next_serial;
        raw.resource.constants.reserve(raw.resource.constants.size() + group.size());
        for (const auto* src : group) {
            eobjparse::sections::ResourceConstant stub;
            stub.id = edk::ids::SetLow24(hi_bits, next_serial++);
            stub.kind = src->kind;
            stub.type = static_cast<uint16_t>(src->type | eobjparse::sections::kConstantHiddenFlag);
            stub.hidden = true;
            stub.name = src->name;
            stub.remark = src->remark;
            stub.complete = true;
            if (binary_placeholder) {
                stub.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
            } else {
                stub.decodedValue = src->decodedValue;
            }
            if (auto it = old_snap.consts.find(const_stub_key(stub.kind, stub.name));
                it != old_snap.consts.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.resource.constants.push_back(std::move(stub));
        }
        raw.resource.rawConstantCollection.clear();
        raw.resource.present = true;
        ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);
        append_range_chunked(hi_bits, c_start, static_cast<uint32_t>(group.size()));
    };
    append_const_group(pub_consts_val, (1u << 28u) | edk::ids::kKindResource, false);
    append_const_group(pub_consts_pic, (2u << 28u) | edk::ids::kKindResource, true);
    append_const_group(pub_consts_snd, (3u << 28u) | edk::ids::kKindResource, true);

    // ---- Phase 2: 分配类基类、数据结构成员、子程序参数、DLL 参数（绝不干扰顶层连续区间） ----

    for (size_t i = 0; i < pub_classes.size(); ++i) {
        const uint32_t src_base = pub_classes[i].src->baseClass;
        if (src_base != 0u && src_base != 0xFFFFFFFFu) {
            if (auto it = mod_type_remap.find(src_base); it != mod_type_remap.end()) {
                raw.program.assemblies[cls_base_idx + i].baseClass = it->second;
            }
        }
    }

    for (size_t i = 0; i < pub_dts.size(); ++i) {
        auto& stub = raw.program.dataTypes[dt_base_idx + i];
        const auto* src = pub_dts[i];
        stub.memberList.reserve(src->memberList.size());
        for (const auto& sm : src->memberList) {
            eobjparse::sections::Variable m = sm;
            m.decoded = true;
            m.id = edk::ids::SetLow24(edk::ids::kScopeMember | edk::ids::kKindVariable, next_serial++);
            m.type = remap_mod_type(sm.type);
            m.rawBody.clear();
            mod_id_to_stub_id[sm.id] = m.id;
            if (!m.name.empty()) {
                if (auto it = old_snap.dt_members.find(stub.name + '\x1F' + m.name);
                    it != old_snap.dt_members.end()) {
                    old_to_new[it->second] = m.id;
                }
            }
            stub.memberList.push_back(std::move(m));
        }
        stub.memberCount = static_cast<uint32_t>(stub.memberList.size());
        stub.membersRaw = eobjparse::sections::EncodeVariables(stub.memberList, charset, false);
    }

    auto populate_handler_args = [&](eobjparse::sections::Handler& stub,
                                     const eobjparse::sections::Handler& src) {
        stub.argumentVariables.reserve(src.argumentVariables.size());
        for (const auto& sa : src.argumentVariables) {
            eobjparse::sections::Variable arg = sa;
            arg.decoded = true;
            arg.id = edk::ids::SetLow24(edk::ids::kScopeLocal | edk::ids::kKindVariable, next_serial++);
            arg.type = remap_mod_type(sa.type);
            arg.rawBody.clear();
            mod_id_to_stub_id[sa.id] = arg.id;
            stub.argumentVariables.push_back(std::move(arg));
        }
        stub.argumentCount = static_cast<uint32_t>(stub.argumentVariables.size());
        stub.argumentsRaw = eobjparse::sections::EncodeVariables(stub.argumentVariables, charset, false);
    };
    for (size_t i = 0; i < pub_methods.size(); ++i) {
        populate_handler_args(raw.program.handlers[h_base_idx + i], *pub_methods[i].src);
    }
    for (size_t i = 0; i < pub_subs.size(); ++i) {
        populate_handler_args(raw.program.handlers[h_base_idx + pub_methods.size() + i], *pub_subs[i]);
    }

    for (size_t i = 0; i < pub_dlls.size(); ++i) {
        auto& stub = raw.program.dllCommands[dll_base_idx + i];
        const auto* src = pub_dlls[i];
        stub.parameterList.reserve(src->parameterList.size());
        for (const auto& sp : src->parameterList) {
            eobjparse::sections::Variable p = sp;
            p.decoded = true;
            p.id = edk::ids::SetLow24(edk::ids::kScopeLocal | edk::ids::kKindVariable, next_serial++);
            p.type = remap_mod_type(sp.type);
            p.rawBody.clear();
            mod_id_to_stub_id[sp.id] = p.id;
            stub.parameterList.push_back(std::move(p));
        }
        stub.parameterCount = static_cast<uint32_t>(stub.parameterList.size());
        stub.parametersRaw = eobjparse::sections::EncodeVariables(stub.parameterList, charset, false);
    }

    // 2.5 同步公开声明对应的扩展属性（@异步、@可错误、@JSON名 等），使 IDE 实时校验/补全/悬停与编译器一致
    if (!mod.extendedAttributes.entries.empty()) {
        bool copied_any_attr = false;
        for (const auto& ea : mod.extendedAttributes.entries) {
            const auto tit = mod_id_to_stub_id.find(ea.targetId);
            if (tit == mod_id_to_stub_id.end()) continue;
            uint32_t mapped_owner = 0u;
            if (ea.ownerId != 0u) {
                const auto oit = mod_id_to_stub_id.find(ea.ownerId);
                if (oit == mod_id_to_stub_id.end()) continue;
                mapped_owner = oit->second;
            }
            auto stub_ea = ea;
            stub_ea.targetId = tit->second;
            stub_ea.ownerId = mapped_owner;
            raw.extendedAttributes.entries.push_back(std::move(stub_ea));
            copied_any_attr = true;
        }
        if (copied_any_attr) {
            raw.extendedAttributes.present = true;
            ensure_section_slot(raw, eobjparse::archive::SectionKind::ExtendedAttributes);
        }
    }

    // 3. 若替换了已有桩，自动重映射宿主声明里的类型引用，并登记旧 ID 名字以便合并重连字节码引用
    if (old_snap.had_any && !old_to_new.empty()) {
        auto remap_old = [&](uint32_t& id) -> bool {
            if (auto it = old_to_new.find(id); it != old_to_new.end() && it->second != id) {
                id = it->second;
                return true;
            }
            return false;
        };
        for (auto& a : raw.program.assemblies) {
            (void)remap_old(a.baseClass);
            bool vars_changed = false;
            for (auto& v : a.variableList) {
                if (remap_old(v.type)) { v.rawBody.clear(); vars_changed = true; }
            }
            if (vars_changed) {
                a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, charset, false);
            }
        }
        for (auto& h : raw.program.handlers) {
            (void)remap_old(h.resultType);
            bool args_changed = false, locs_changed = false;
            for (auto& v : h.argumentVariables) {
                if (remap_old(v.type)) { v.rawBody.clear(); args_changed = true; }
            }
            for (auto& v : h.localVariables) {
                if (remap_old(v.type)) { v.rawBody.clear(); locs_changed = true; }
            }
            if (args_changed) {
                h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, charset, false);
            }
            if (locs_changed) {
                h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, charset, false);
            }
        }
        bool globals_changed = false;
        for (auto& g : raw.program.globals) {
            if (remap_old(g.type)) { g.rawBody.clear(); globals_changed = true; }
        }
        if (globals_changed) {
            raw.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(raw.program.globals, charset, false);
        }
        for (auto& dt : raw.program.dataTypes) {
            bool mems_changed = false;
            for (auto& m : dt.memberList) {
                if (remap_old(m.type)) { m.rawBody.clear(); mems_changed = true; }
            }
            if (mems_changed) {
                dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, charset, false);
            }
        }
        for (auto& d : raw.program.dllCommands) {
            (void)remap_old(d.returnType);
            bool params_changed = false;
            for (auto& p : d.parameterList) {
                if (remap_old(p.type)) { p.rawBody.clear(); params_changed = true; }
            }
            if (params_changed) {
                d.parametersRaw = eobjparse::sections::EncodeVariables(d.parameterList, charset, false);
            }
        }
        for (const auto& [old_id, nm] : old_snap.id_to_name) {
            if (!nm.empty()) {
                raw.lostProgram.SetSavedName(old_id, nm);
                raw.lostProgram.present = true;
            }
        }
        if (raw.lostProgram.present) {
            ensure_section_slot(raw, eobjparse::archive::SectionKind::LostProgram);
        }
    }

    if (next_serial > edk::ids::Low24(raw.program.allocatedId)) {
        raw.program.allocatedId = next_serial;
    }
    recompute_module_span_high_water(raw.moduleRecords);
    sync_aux_info2_records(raw);
    if (out_changed) *out_changed = true;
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
        sym.name = resolve_module_class_name(mod, a);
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

} // namespace

bool inspect_ec_module_file(const std::string& path_utf8,
                            const std::string& password_utf8,
                            EcModuleSummary& out_summary,
                            std::string& out_error) {
    eobjparse::Project mod;
    return load_ec_module_and_summary(path_utf8, password_utf8, mod, out_summary, out_error);
}

bool add_module_reference(eobjparse::Project& raw,
                          const std::string& ec_path_utf8,
                          const std::string& password_utf8,
                          std::string& out_error) {
    out_error.clear();
    const std::string path = trim_utf8(ec_path_utf8);
    if (path.empty()) {
        out_error = "易模块路径不能为空";
        return false;
    }

    eobjparse::Project mod;
    EcModuleSummary summary;
    if (!load_ec_module_and_summary(path, password_utf8, mod, summary, out_error)) {
        return false;
    }

    const std::filesystem::path fs_path = utf8_to_fs_path(path);
    std::string mod_name = trim_utf8(summary.name);
    if (mod_name.empty()) {
        mod_name = fs_path_to_utf8(fs_path.stem());
    }
    if (mod_name.empty()) {
        mod_name = "未命名模块";
    }

    const std::string new_path_key = path_compare_key(path);
    for (const auto& existing : raw.moduleRecords.modules) {
        if (!new_path_key.empty() && path_compare_key(existing.path) == new_path_key) {
            out_error = "该易模块文件已引用：" + mod_name;
            return false;
        }
        if (!existing.name.empty() && existing.name == mod_name) {
            out_error = "工程中已存在同名易模块引用：" + mod_name;
            return false;
        }
    }

    eobjparse::sections::ModuleRecord rec;
    rec.version = 2u;
    rec.flags = 0u;
    rec.hidden = false;
    rec.legacy = false;
    rec.name = mod_name;
    rec.path = path;
    if (const auto stamp = eobjparse::sections::ReadFileStamp(fs_path)) {
        rec.fileSizeLow = stamp->fileSizeLow;
        rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
        rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    }

    const size_t new_index = raw.moduleRecords.modules.size();
    raw.moduleRecords.modules.push_back(std::move(rec));
    raw.moduleRecords.present = true;
    eobjparse::sections::SyncModuleRecords2(
        raw.moduleRecords2, count_persisted_modules(raw.moduleRecords));
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord2);
    sync_module_reference_stubs(raw, new_index, mod);
    return true;
}

bool remove_module_reference(eobjparse::Project& raw,
                             size_t mod_index,
                             std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }

    const bool was_legacy = raw.moduleRecords.modules[mod_index].legacy;
    size_t persisted_idx = 0;
    for (size_t i = 0; i < mod_index; ++i) {
        if (!raw.moduleRecords.modules[i].legacy) ++persisted_idx;
    }

    remove_module_reference_stubs(raw, raw.moduleRecords.modules[mod_index]);
    raw.moduleRecords.modules.erase(
        raw.moduleRecords.modules.begin() + static_cast<std::ptrdiff_t>(mod_index));
    recompute_module_span_high_water(raw.moduleRecords);

    if (!was_legacy && persisted_idx < raw.moduleRecords2.records.size()) {
        raw.moduleRecords2.records.erase(
            raw.moduleRecords2.records.begin() + static_cast<std::ptrdiff_t>(persisted_idx));
    }

    const size_t remaining_persisted = count_persisted_modules(raw.moduleRecords);
    eobjparse::sections::SyncModuleRecords2(raw.moduleRecords2, remaining_persisted);
    if (remaining_persisted == 0u && raw.moduleRecords.modules.empty()) {
        raw.moduleRecords.present = true;
    }
    return true;
}

bool relocate_module_reference(eobjparse::Project& raw,
                               size_t mod_index,
                               const std::string& new_ec_path_utf8,
                               std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    const std::string new_path = trim_utf8(new_ec_path_utf8);
    if (new_path.empty()) {
        out_error = "新的易模块路径不能为空";
        return false;
    }
    const std::filesystem::path new_fs = utf8_to_fs_path(new_path);
    std::error_code fs_ec;
    if (!std::filesystem::is_regular_file(new_fs, fs_ec) || fs_ec) {
        out_error = "指定的易模块文件不存在：" + new_path;
        return false;
    }

    const std::string new_key = path_compare_key(new_path);
    for (size_t i = 0; i < raw.moduleRecords.modules.size(); ++i) {
        if (i != mod_index && path_compare_key(raw.moduleRecords.modules[i].path) == new_key) {
            out_error = "该易模块路径已被其他模块项引用";
            return false;
        }
    }

    const auto stamp = eobjparse::sections::ReadFileStamp(new_fs);
    if (!stamp) {
        out_error = "无法读取易模块文件大小或时间戳：" + new_path;
        return false;
    }

    auto& rec = raw.moduleRecords.modules[mod_index];
    const bool stamp_changed =
        rec.fileSizeLow != stamp->fileSizeLow ||
        rec.lastWriteTimeLow != stamp->lastWriteTimeLow ||
        rec.lastWriteTimeHigh != stamp->lastWriteTimeHigh;
    rec.path = new_path;
    rec.fileSizeLow = stamp->fileSizeLow;
    rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
    rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    raw.moduleRecords.present = true;
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (stamp_changed || rec.ranges.empty()) {
        if (auto mod = eobjparse::LoadProjectFile(new_fs, "")) {
            if (stamp_changed || module_has_stubbable_public_declarations(*mod)) {
                sync_module_reference_stubs(raw, mod_index, *mod);
            }
        }
    }
    return true;
}

std::string derive_ert_module_output_path(const std::string& source_ec_path_utf8) {
    const std::string trimmed = trim_utf8(source_ec_path_utf8);
    if (trimmed.empty()) return {};
    const std::filesystem::path src = utf8_to_fs_path(trimmed);
    const std::string stem = fs_path_to_utf8(src.stem());
    const std::string ext = fs_path_to_utf8(src.extension());
    std::string out_name;
    auto ends_ci = [](std::string_view s, std::string_view suffix) {
        if (s.size() < suffix.size()) return false;
        for (size_t i = 0; i < suffix.size(); ++i) {
            unsigned char a = static_cast<unsigned char>(s[s.size() - suffix.size() + i]);
            unsigned char b = static_cast<unsigned char>(suffix[i]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    };
    if (ends_ci(stem, ".ert")) {
        out_name = stem + (ext.empty() ? ".ec" : ext);
    } else {
        out_name = stem + ".ert" + (ext.empty() ? ".ec" : ext);
    }
    const std::filesystem::path dst = src.parent_path() / utf8_to_fs_path(out_name);
    return fs_path_to_utf8(dst);
}

bool update_upgraded_module_reference(eobjparse::Project& raw,
                                      size_t mod_index,
                                      const std::string& new_ec_disk_path_utf8,
                                      const std::string& project_file_or_dir_utf8,
                                      std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    const std::string disk_path = trim_utf8(new_ec_disk_path_utf8);
    if (disk_path.empty()) {
        out_error = "升级后的易模块路径不能为空";
        return false;
    }
    const std::filesystem::path new_fs = utf8_to_fs_path(disk_path);
    std::error_code fs_ec;
    if (!std::filesystem::is_regular_file(new_fs, fs_ec) || fs_ec) {
        out_error = "升级后的易模块文件不存在：" + disk_path;
        return false;
    }
    const auto stamp = eobjparse::sections::ReadFileStamp(new_fs);
    if (!stamp) {
        out_error = "无法读取升级后的易模块文件戳：" + disk_path;
        return false;
    }

    auto& rec = raw.moduleRecords.modules[mod_index];
    std::string recorded = disk_path;
    const std::string old_trimmed = trim_utf8(rec.path);
    if (!old_trimmed.empty() && old_trimmed.front() == '$' && !project_file_or_dir_utf8.empty()) {
        std::filesystem::path proj_dir = utf8_to_fs_path(project_file_or_dir_utf8);
        if (!proj_dir.empty()) {
            std::error_code dir_ec;
            if (!std::filesystem::is_directory(proj_dir, dir_ec) || dir_ec) {
                proj_dir = proj_dir.parent_path();
            }
            if (!proj_dir.empty()) {
                const std::string proj_dir_key = path_compare_key(fs_path_to_utf8(proj_dir));
                const std::string new_dir_key = path_compare_key(fs_path_to_utf8(new_fs.parent_path()));
                if (!proj_dir_key.empty() && proj_dir_key == new_dir_key) {
                    recorded = "$" + fs_path_to_utf8(new_fs.filename());
                }
            }
        }
    }

    rec.path = std::move(recorded);
    rec.fileSizeLow = stamp->fileSizeLow;
    rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
    rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    raw.moduleRecords.present = true;
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (auto mod = eobjparse::LoadProjectFile(new_fs, "")) {
        if (!rec.ranges.empty() || module_has_stubbable_public_declarations(*mod)) {
            sync_module_reference_stubs(raw, mod_index, *mod);
        }
    }
    return true;
}

std::string normalize_module_password_key(std::string_view path_or_name) {
    return path_compare_key(path_or_name);
}

void remember_module_password(IdeProjectDoc& doc,
                              std::string_view ec_path_utf8,
                              std::string_view password_utf8) {
    const std::string norm_key = normalize_module_password_key(ec_path_utf8);
    if (norm_key.empty()) return;

    for (auto it = doc.module_passwords.begin(); it != doc.module_passwords.end(); ) {
        if (it->first == ec_path_utf8 || normalize_module_password_key(it->first) == norm_key) {
            it = doc.module_passwords.erase(it);
        } else {
            ++it;
        }
    }
    if (!password_utf8.empty()) {
        doc.module_passwords.emplace(norm_key, std::string(password_utf8));
    }
}

std::string lookup_module_password(const IdeProjectDoc& doc,
                                   std::string_view ec_path_utf8,
                                   std::string_view mod_name_utf8) {
    if (doc.module_passwords.empty()) return {};

    auto try_key = [&](const std::string& key) -> std::string {
        if (key.empty()) return {};
        if (auto it = doc.module_passwords.find(key); it != doc.module_passwords.end() && !it->second.empty()) {
            return it->second;
        }
        return {};
    };

    const std::string raw_path(ec_path_utf8);
    if (std::string pw = try_key(raw_path); !pw.empty()) return pw;

    const std::string norm_path = normalize_module_password_key(ec_path_utf8);
    if (std::string pw = try_key(norm_path); !pw.empty()) return pw;

    std::string norm_fname;
    std::string norm_stem;
    if (!raw_path.empty()) {
        std::string bare_path = raw_path;
        if (bare_path.front() == '$') {
            bare_path.erase(bare_path.begin());
            while (!bare_path.empty() && (bare_path.front() == '\\' || bare_path.front() == '/')) {
                bare_path.erase(bare_path.begin());
            }
        }
        const std::filesystem::path fs_p = utf8_to_fs_path(bare_path);
        norm_fname = normalize_module_password_key(fs_path_to_utf8(fs_p.filename()));
        norm_stem = normalize_module_password_key(fs_path_to_utf8(fs_p.stem()));
    }
    const std::string norm_name = normalize_module_password_key(mod_name_utf8);

    if (std::string pw = try_key(norm_fname); !pw.empty()) return pw;
    if (std::string pw = try_key(norm_stem); !pw.empty()) return pw;
    if (std::string pw = try_key(norm_name); !pw.empty()) return pw;

    // 兜底：兼容调用方直接以未归一化路径或大小写不同的文件名/短名写入 doc.module_passwords
    for (const auto& [k, v] : doc.module_passwords) {
        if (v.empty()) continue;
        const std::string nk = normalize_module_password_key(k);
        if (nk.empty()) continue;
        if ((!norm_path.empty() && nk == norm_path) ||
            (!norm_fname.empty() && nk == norm_fname) ||
            (!norm_stem.empty() && nk == norm_stem) ||
            (!norm_name.empty() && nk == norm_name)) {
            return v;
        }
    }
    return {};
}

std::string resolve_build_password(const IdeProjectDoc& doc) {
    for (const auto& rec : doc.raw.moduleRecords.modules) {
        std::string pw = lookup_module_password(doc, rec.path, rec.name);
        if (!pw.empty()) return pw;
    }
    if (!doc.source_password.empty()) {
        return doc.source_password;
    }
    return {};
}

std::vector<std::pair<std::string, std::string>> resolve_build_module_passwords(const IdeProjectDoc& doc) {
    std::vector<std::pair<std::string, std::string>> out;
    std::unordered_set<std::string> seen_keys;
    for (const auto& rec : doc.raw.moduleRecords.modules) {
        std::string pw = lookup_module_password(doc, rec.path, rec.name);
        if (pw.empty()) continue;
        std::string key = rec.name;
        if (key.empty() && !rec.path.empty()) {
            std::string bare = rec.path;
            if (bare.front() == '$') {
                bare.erase(bare.begin());
                while (!bare.empty() && (bare.front() == '\\' || bare.front() == '/')) {
                    bare.erase(bare.begin());
                }
            }
            key = fs_path_to_utf8(utf8_to_fs_path(bare).filename());
        }
        if (key.empty()) continue;
        const std::string norm = normalize_module_password_key(key);
        if (seen_keys.insert(norm).second) {
            out.emplace_back(std::move(key), std::move(pw));
        }
    }
    return out;
}

bool set_module_reexport(IdeProjectDoc& doc,
                         size_t mod_index,
                         bool reexport,
                         std::string* out_error) {
    if (out_error) out_error->clear();
    if (mod_index >= doc.raw.moduleRecords.modules.size()) {
        if (out_error) *out_error = "易模块索引越界";
        return false;
    }
    auto& rec = doc.raw.moduleRecords.modules[mod_index];
    if (rec.legacy) {
        if (out_error) *out_error = "旧式内嵌易模块不支持设置「继续公开」标志";
        return false;
    }
    if (rec.version < 2u) {
        rec.version = 2u;
    }
    const bool prev = (rec.flags & 1u) != 0u;
    if (reexport) {
        rec.flags |= 1u;
    } else {
        rec.flags &= ~1u;
    }
    // eobjparse::sections::WriteModuleRecords 写出 bit0 时依据 rec.hidden，必须同步保持一致
    rec.hidden = reexport;
    doc.raw.moduleRecords.present = true;
    ensure_section_slot(doc.raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (prev != reexport) {
        doc.dirty = true;
    }
    return true;
}

std::vector<std::string> collect_module_search_dirs(
    const std::vector<std::string>& configured_module_dirs) {
    namespace fs = std::filesystem;
    std::vector<std::string> dirs;
    std::unordered_set<std::string> seen;
    auto push_dir = [&](const std::string& raw) {
        const std::string trimmed = trim_utf8(raw);
        if (trimmed.empty()) return;
        const std::string key = path_compare_key(trimmed);
        if (key.empty() || !seen.insert(key).second) return;
        dirs.push_back(trimmed);
    };
    auto push_env_paths = [&](const char* env_name) {
        const std::string raw = ec::platform::env_get(env_name);
        if (raw.empty()) return;
#ifdef _WIN32
        const char sep = ';';
#else
        const char sep = ':';
#endif
        size_t pos = 0;
        while (pos <= raw.size()) {
            const size_t next = raw.find(sep, pos);
            const std::string part = (next == std::string::npos)
                ? raw.substr(pos) : raw.substr(pos, next - pos);
            push_dir(part);
            if (next == std::string::npos) break;
            pos = next + 1;
        }
    };

    const std::string exe_dir_str = trim_utf8(ec::platform::executable_dir());
    const fs::path exe_dir = exe_dir_str.empty() ? fs::path{} : utf8_to_fs_path(exe_dir_str);
    std::error_code pec;
    const bool is_portable = !exe_dir.empty() &&
        ((fs::exists(exe_dir / "portable", pec) && !pec) ||
         (exe_dir.has_parent_path() && fs::exists(exe_dir.parent_path() / "portable", pec) && !pec));

    if (!is_portable) {
        push_env_paths("OPENEASY_MODULE_PATH");
        push_env_paths("EASYCORE_MODULE_PATH");
        push_env_paths("EASYC_MODULE_PATH");
    }
    for (const auto& d : configured_module_dirs) {
        push_dir(d);
    }

    auto try_ecom_under = [&](const fs::path& base) {
        if (base.empty()) return;
        std::error_code ec;
        const fs::path ecom = (base / "ecom").lexically_normal();
        if (fs::is_directory(ecom, ec) && !ec) {
            push_dir(fs_path_to_utf8(ecom));
        }
    };
    if (!exe_dir.empty()) {
        try_ecom_under(exe_dir);
        if (exe_dir.has_parent_path()) {
            try_ecom_under(exe_dir.parent_path());
            if (!is_portable && exe_dir.parent_path().has_parent_path()) {
                try_ecom_under(exe_dir.parent_path().parent_path());
            }
        }
    }
    if (!is_portable) {
        for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
            if (const std::string home = trim_utf8(ec::platform::env_get(env_var)); !home.empty()) {
                try_ecom_under(utf8_to_fs_path(home));
            }
        }
    }
    return dirs;
}

std::string resolve_module_reference_path(
    std::string_view recorded_path_utf8,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs) {
    namespace fs = std::filesystem;
    const std::string recorded = trim_utf8(std::string(recorded_path_utf8));
    if (recorded.empty()) return {};

    const bool installed = recorded.front() == '$';
    std::string bare = installed ? recorded.substr(1) : recorded;
    while (installed && !bare.empty() && (bare.front() == '\\' || bare.front() == '/')) {
        bare.erase(bare.begin());
    }
    if (bare.empty()) return {};

    const fs::path recorded_path = utf8_to_fs_path(bare);
    const fs::path filename = recorded_path.filename();

    fs::path project_dir;
    if (!project_file_or_dir_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(std::string(project_file_or_dir_utf8));
        std::error_code ec;
        if (fs::is_directory(p, ec) && !ec) {
            project_dir = p;
        } else {
            project_dir = p.parent_path();
        }
    }

    std::vector<fs::path> candidates;
    if (!installed && recorded_path.is_absolute()) {
        candidates.push_back(recorded_path);
    }
    if (!project_dir.empty()) {
        if (!filename.empty()) candidates.push_back(project_dir / filename);
        if (!recorded_path.is_absolute()) candidates.push_back(project_dir / recorded_path);
        if (!filename.empty() && project_dir.has_parent_path()) {
            candidates.push_back(project_dir.parent_path() / filename);
        }
    }
    for (const auto& dir_u8 : collect_module_search_dirs(configured_module_dirs)) {
        const fs::path dir = utf8_to_fs_path(dir_u8);
        if (dir.empty()) continue;
        if (!filename.empty()) candidates.push_back(dir / filename);
        if (!recorded_path.is_absolute()) candidates.push_back(dir / recorded_path);
    }

    for (const auto& cand : candidates) {
        std::error_code ec;
        if (!cand.empty() && fs::is_regular_file(cand, ec) && !ec) {
            return fs_path_to_utf8(cand.lexically_normal());
        }
    }
    return {};
}

bool refresh_module_reference(IdeProjectDoc& doc,
                              size_t mod_index,
                              const std::string& password_utf8,
                              ModuleRefreshResult& out_result,
                              std::string& out_error,
                              const std::vector<std::string>& configured_module_dirs) {
    out_result = ModuleRefreshResult{};
    out_error.clear();
    if (mod_index >= doc.raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    auto& rec = doc.raw.moduleRecords.modules[mod_index];
    const std::string resolved_path =
        resolve_module_reference_path(rec.path, doc.path_utf8, configured_module_dirs);
    const std::string& inspect_path = resolved_path.empty() ? rec.path : resolved_path;
    const std::string eff_pw =
        !password_utf8.empty() ? password_utf8 : lookup_module_password(doc, rec.path, rec.name);

    eobjparse::Project mod;
    if (!load_ec_module_and_summary(inspect_path, eff_pw, mod, out_result.summary, out_error)) {
        out_result.needs_password = out_result.summary.needs_password;
        out_result.wrong_password = out_result.summary.wrong_password;
        if (out_result.wrong_password && password_utf8.empty()) {
            remember_module_password(doc, rec.path, "");
        }
        return false;
    }

    const std::filesystem::path fs_path = utf8_to_fs_path(inspect_path);
    if (const auto stamp = eobjparse::sections::ReadFileStamp(fs_path)) {
        if (rec.fileSizeLow != stamp->fileSizeLow ||
            rec.lastWriteTimeLow != stamp->lastWriteTimeLow ||
            rec.lastWriteTimeHigh != stamp->lastWriteTimeHigh) {
            rec.fileSizeLow = stamp->fileSizeLow;
            rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
            rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
            out_result.changed = true;
        }
    }

    const std::string next_name = trim_utf8(out_result.summary.name);
    if (!next_name.empty() && next_name != rec.name) {
        bool dup = false;
        for (size_t i = 0; i < doc.raw.moduleRecords.modules.size(); ++i) {
            if (i != mod_index && doc.raw.moduleRecords.modules[i].name == next_name) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            rec.name = next_name;
            out_result.changed = true;
        }
    }

    const bool missing_stubs = !rec.legacy && rec.ranges.empty() &&
                               module_has_stubbable_public_declarations(mod);
    if (out_result.changed || missing_stubs) {
        bool stub_changed = false;
        sync_module_reference_stubs(doc.raw, mod_index, mod, &stub_changed);
        if (stub_changed) out_result.changed = true;
    }

    if (out_result.summary.was_encrypted && !eff_pw.empty()) {
        remember_module_password(doc, rec.path, eff_pw);
    } else if (!out_result.summary.was_encrypted) {
        remember_module_password(doc, rec.path, "");
    }

    if (out_result.changed) {
        doc.raw.moduleRecords.present = true;
        ensure_section_slot(doc.raw, eobjparse::archive::SectionKind::ModuleRecord);
        doc.dirty = true;
    }
    return true;
}

bool sync_module_reference_stubs_from_disk(
    eobjparse::Project& raw,
    size_t mod_index,
    const std::string& resolved_ec_path_utf8,
    const std::string& password_utf8,
    bool* out_changed) {
    if (out_changed) *out_changed = false;
    if (mod_index >= raw.moduleRecords.modules.size()) return false;
    if (raw.moduleRecords.modules[mod_index].legacy) return false;
    const std::filesystem::path fs_path = utf8_to_fs_path(resolved_ec_path_utf8);
    if (fs_path.empty()) return false;
    auto loaded = eobjparse::LoadProjectFile(fs_path, password_utf8);
    if (!loaded) return false;
    sync_module_reference_stubs(raw, mod_index, *loaded, out_changed);
    return true;
}

void sync_missing_module_stubs(
    eobjparse::Project& raw,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs,
    bool force_upgrade_partial) {
    for (size_t i = 0; i < raw.moduleRecords.modules.size(); ++i) {
        const auto& rec = raw.moduleRecords.modules[i];
        if (rec.legacy) continue;
        if (!force_upgrade_partial && !rec.ranges.empty()) continue;
        const std::string resolved = resolve_module_reference_path(
            rec.path, project_file_or_dir_utf8, configured_module_dirs);
        if (resolved.empty()) continue;
        auto loaded = eobjparse::LoadProjectFile(utf8_to_fs_path(resolved), "");
        if (!loaded) continue;
        if (!force_upgrade_partial && !module_has_stubbable_public_declarations(*loaded)) continue;
        sync_module_reference_stubs(raw, i, *loaded);
    }
}

std::vector<BinaryResourceItem> list_binary_resources(const eobjparse::Project& raw,
                                                      edk::ids::ResourceKind kind) {
    std::vector<BinaryResourceItem> out;
    for (const auto& c : raw.resource.constants) {
        if (c.hidden || c.kind != kind) continue;
        BinaryResourceItem item;
        item.id = c.id;
        item.kind = c.kind;
        item.name = c.name;
        item.remark = c.remark;
        item.is_public = eobjparse::sections::IsConstantPublic(c.type);
        const auto payload = binary_resource_payload_span(c);
        if (!payload.empty()) {
            item.data.assign(payload.data(), payload.data() + payload.size());
        }
        out.push_back(std::move(item));
    }
    return out;
}

std::vector<BinaryResourceItem> list_all_binary_resources(const eobjparse::Project& raw) {
    std::vector<BinaryResourceItem> out;
    for (const auto& c : raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        BinaryResourceItem item;
        item.id = c.id;
        item.kind = c.kind;
        item.name = c.name;
        item.remark = c.remark;
        item.is_public = eobjparse::sections::IsConstantPublic(c.type);
        const auto payload = binary_resource_payload_span(c);
        if (!payload.empty()) {
            item.data.assign(payload.data(), payload.data() + payload.size());
        }
        out.push_back(std::move(item));
    }
    return out;
}

bool upsert_binary_resource(eobjparse::Project& raw,
                            const BinaryResourceItem& item,
                            uint32_t& out_id,
                            std::string& out_error) {
    out_id = 0u;
    out_error.clear();
    if (item.kind != edk::ids::ResourceKind::Picture &&
        item.kind != edk::ids::ResourceKind::Sound) {
        out_error = "二进制资源仅支持图片资源或声音资源";
        return false;
    }
    const std::string name = trim_utf8(item.name);
    if (name.empty()) {
        out_error = "资源名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "资源名称不能包含逗号或换行符";
        return false;
    }

    size_t existing_idx = std::string::npos;
    edk::ids::ResourceKind effective_kind = item.kind;
    if (item.id != 0u) {
        for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
            if (raw.resource.constants[i].id == item.id) {
                existing_idx = i;
                break;
            }
        }
        if (existing_idx != std::string::npos) {
            const auto cur_kind = raw.resource.constants[existing_idx].kind;
            if (cur_kind != edk::ids::ResourceKind::Picture &&
                cur_kind != edk::ids::ResourceKind::Sound) {
                out_error = "资源 ID 对应的条目不是二进制资源";
                return false;
            }
            // 编辑/替换已有资源时保留其原始 ID 高字节（0x28 或 0x38），确保旧代码与字节码引用不断裂
            effective_kind = cur_kind;
        }
    }

    for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
        if (i == existing_idx) continue;
        const auto& c = raw.resource.constants[i];
        if (!c.hidden && c.name == name) {
            out_error = "已存在同名常量或资源：" + name;
            return false;
        }
    }

    eobjparse::sections::ResourceConstant rc;
    if (existing_idx != std::string::npos) {
        rc = raw.resource.constants[existing_idx];
        rc.type = static_cast<uint16_t>((rc.type & ~(eobjparse::sections::kConstantPublicFlag | 0x01u)) |
                                        (item.is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u));
    } else {
        const uint32_t serial = next_project_serial(raw);
        // 高 4 位：2 = Picture (0x28xxxxxx)，3 = Sound (0x38xxxxxx)；组类型均为 kKindResource (0x08000000)
        const uint32_t hi = (effective_kind == edk::ids::ResourceKind::Picture)
                                ? ((2u << 28u) | edk::ids::kKindResource)
                                : ((3u << 28u) | edk::ids::kKindResource);
        rc.id = edk::ids::SetLow24(hi, serial);
        raw.program.allocatedId = serial + 1u;
        rc.type = item.is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u;
    }
    rc.kind = effective_kind;
    rc.hidden = (rc.type & eobjparse::sections::kConstantHiddenFlag) != 0u;
    rc.name = name;
    rc.remark = item.remark;
    try {
        rc.decodedValue = eobjparse::sections::ConstantValue{};
        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
        if (!item.data.empty()) {
            rc.decodedValue.binary.assign(item.data.data(), item.data.size());
        } else {
            rc.decodedValue.binary.clear();
        }
        rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw.Charset());
    } catch (const std::bad_alloc&) {
        out_error = "内存不足，无法保存该资源（" + std::to_string(item.data.size() / (1024u * 1024u)) +
                    " MB），建议减小体积或改用外部文件加载";
        return false;
    }
    rc.rawBody.clear();
    rc.complete = true;

    const uint32_t saved_id = rc.id;
    if (existing_idx != std::string::npos) {
        raw.resource.constants[existing_idx] = std::move(rc);
    } else {
        raw.resource.constants.push_back(std::move(rc));
    }
    raw.resource.rawConstantCollection.clear();
    raw.resource.present = true;
    ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);

    out_id = saved_id;
    return true;
}

bool delete_binary_resource(eobjparse::Project& raw,
                            uint32_t res_id,
                            std::string& out_error) {
    out_error.clear();
    if (res_id == 0u) {
        out_error = "无效的资源 ID";
        return false;
    }
    auto it = std::find_if(raw.resource.constants.begin(), raw.resource.constants.end(),
                           [res_id](const eobjparse::sections::ResourceConstant& c) {
                               return c.id == res_id;
                           });
    if (it == raw.resource.constants.end()) {
        out_error = "未找到指定的资源项";
        return false;
    }
    raw.resource.constants.erase(it);
    raw.resource.rawConstantCollection.clear();
    return true;
}

const char* detect_binary_resource_format(const uint8_t* data,
                                          size_t size,
                                          edk::ids::ResourceKind /*kind*/) noexcept {
    if (!data || size == 0u) return "(无)";
    if (size >= 8u && data[0] == 0x89u && data[1] == 'P' && data[2] == 'N' && data[3] == 'G' &&
        data[4] == 0x0Du && data[5] == 0x0Au && data[6] == 0x1Au && data[7] == 0x0Au) {
        return "PNG";
    }
    if (size >= 3u && data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        return "JPEG";
    }
    if (size >= 2u && data[0] == 'B' && data[1] == 'M') {
        return "BMP";
    }
    if (size >= 6u && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8' &&
        (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        return "GIF";
    }
    if (size >= 4u && data[0] == 0x00u && data[1] == 0x00u &&
        data[2] == 0x01u && data[3] == 0x00u) {
        return "ICO";
    }
    if (size >= 4u && data[0] == 0x00u && data[1] == 0x00u &&
        data[2] == 0x02u && data[3] == 0x00u) {
        return "CUR";
    }
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 &&
        std::memcmp(data + 8u, "WEBP", 4u) == 0) {
        return "WEBP";
    }
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 &&
        std::memcmp(data + 8u, "WAVE", 4u) == 0) {
        return "WAV";
    }
    if (size >= 4u && std::memcmp(data, "MThd", 4u) == 0) {
        return "MIDI";
    }
    if (size >= 4u && std::memcmp(data, "OggS", 4u) == 0) {
        return "OGG";
    }
    if (size >= 4u && std::memcmp(data, "fLaC", 4u) == 0) {
        return "FLAC";
    }
    if ((size >= 3u && std::memcmp(data, "ID3", 3u) == 0) ||
        (size >= 2u && data[0] == 0xFFu && (data[1] & 0xE0u) == 0xE0u)) {
        return "MP3";
    }
    if (size >= 12u && std::memcmp(data, "FORM", 4u) == 0 &&
        (std::memcmp(data + 8u, "AIFF", 4u) == 0 || std::memcmp(data + 8u, "AIFC", 4u) == 0)) {
        return "AIFF";
    }
    if (size >= 12u && std::memcmp(data + 4u, "ftyp", 4u) == 0) {
        return "M4A";
    }
    if (size >= 16u && data[0] == 0x30u && data[1] == 0x26u && data[2] == 0xB2u &&
        data[3] == 0x75u && data[4] == 0x8Eu && data[5] == 0x66u && data[6] == 0xCFu &&
        data[7] == 0x11u) {
        return "WMA";
    }
    if (size >= 2u && data[0] == 0xFFu && (data[1] & 0xF6u) == 0xF0u) {
        return "AAC";
    }
    if (size >= 4u && data[0] == 'P' && data[1] == 'K' && data[2] == 0x03u && data[3] == 0x04u) {
        return "ZIP";
    }
    if (size >= 4u && std::memcmp(data, "%PDF", 4u) == 0) {
        return "PDF";
    }
    return "二进制数据";
}

size_t count_utf8_codepoints(std::string_view utf8) noexcept {
    size_t count = 0u;
    for (unsigned char ch : utf8) {
        if ((ch & 0xC0u) != 0x80u) ++count;
    }
    return count;
}

void split_program_description_and_remark(std::string_view combined,
                                          std::string& out_description,
                                          std::string& out_remark) {
    if (const size_t pos = combined.find(kProgramRemarkSeparator); pos != std::string_view::npos) {
        out_description.assign(combined.substr(0u, pos));
        out_remark.assign(combined.substr(pos + kProgramRemarkSeparator.size()));
        return;
    }
    constexpr std::string_view kLfSep = "\n@备注:\n";
    if (const size_t pos = combined.find(kLfSep); pos != std::string_view::npos) {
        out_description.assign(combined.substr(0u, pos));
        out_remark.assign(combined.substr(pos + kLfSep.size()));
        return;
    }
    out_description.assign(combined);
    out_remark.clear();
}

std::string join_program_description_and_remark(std::string_view description,
                                                std::string_view remark) {
    std::string out(description);
    if (!remark.empty()) {
        out.append(kProgramRemarkSeparator);
        out.append(remark);
    }
    return out;
}

bool validate_ico_bytes(const uint8_t* data,
                        size_t size,
                        uint16_t* out_image_count,
                        std::string* out_error) {
    if (out_image_count) *out_image_count = 0u;
    if (out_error) out_error->clear();
    constexpr size_t kMaxIconBytes = 16u * 1024u * 1024u;
    if (!data || size < 6u) {
        if (out_error) *out_error = "图标文件为空或头长度不足 6 字节";
        return false;
    }
    if (size > kMaxIconBytes) {
        if (out_error) *out_error = "图标文件超过 16 MB 上限";
        return false;
    }
    auto rd_u16 = [](const uint8_t* p) noexcept -> uint16_t {
        return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                     (static_cast<uint16_t>(p[1]) << 8u));
    };
    auto rd_u32 = [](const uint8_t* p) noexcept -> uint32_t {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8u) |
               (static_cast<uint32_t>(p[2]) << 16u) |
               (static_cast<uint32_t>(p[3]) << 24u);
    };
    if (rd_u16(data) != 0u || rd_u16(data + 2u) != 1u) {
        if (out_error) *out_error = "不是有效的 Windows ICO 图标文件";
        return false;
    }
    const uint16_t count = rd_u16(data + 4u);
    if (count == 0u || static_cast<size_t>(count) > (size - 6u) / 16u) {
        if (out_error) *out_error = "ICO 图标目录项数量无效";
        return false;
    }
    for (uint16_t i = 0u; i < count; ++i) {
        const uint8_t* entry = data + 6u + static_cast<size_t>(i) * 16u;
        const uint32_t img_size = rd_u32(entry + 8u);
        const uint32_t img_off = rd_u32(entry + 12u);
        if (img_size == 0u || img_off > size || img_size > size - img_off) {
            if (out_error) *out_error = "ICO 图标内嵌图像数据越界或损坏";
            return false;
        }
    }
    if (out_image_count) *out_image_count = count;
    return true;
}

bool load_project_icon_from_file(const std::string& ico_path_utf8,
                                 eobjparse::bytes& out_icon_bytes,
                                 std::string& out_error) {
    out_icon_bytes.clear();
    out_error.clear();
    if (ico_path_utf8.empty()) {
        out_error = "图标文件路径为空";
        return false;
    }
    const std::filesystem::path fsp = utf8_to_fs_path(ico_path_utf8);
    std::ifstream ifs(fsp, std::ios::binary | std::ios::ate);
    if (!ifs) {
        out_error = "无法打开图标文件：" + ico_path_utf8;
        return false;
    }
    const std::streamoff sz = ifs.tellg();
    constexpr std::streamoff kMaxIconBytes = static_cast<std::streamoff>(16u * 1024u * 1024u);
    if (sz <= 0 || sz > kMaxIconBytes) {
        out_error = "图标文件为空或超过 16 MB 上限";
        return false;
    }
    const size_t n = static_cast<size_t>(sz);
    eobjparse::bytes buf(n);
    ifs.seekg(0, std::ios::beg);
    ifs.read(reinterpret_cast<char*>(buf.mutable_data()), static_cast<std::streamsize>(n));
    if (ifs.gcount() != static_cast<std::streamsize>(n)) {
        out_error = "读取图标文件不完整：" + ico_path_utf8;
        return false;
    }
    if (!validate_ico_bytes(buf.data(), buf.size(), nullptr, &out_error)) {
        return false;
    }
    out_icon_bytes = std::move(buf);
    return true;
}

std::string format_project_icon_summary(const eobjparse::bytes& icon_bytes) {
    if (icon_bytes.empty()) return {};
    uint16_t count = 0u;
    const bool valid = validate_ico_bytes(icon_bytes.data(), icon_bytes.size(), &count, nullptr);
    char size_buf[48]{};
    if (icon_bytes.size() < 1024u) {
        std::snprintf(size_buf, sizeof(size_buf), "%zu 字节", icon_bytes.size());
    } else if (icon_bytes.size() < 1024u * 1024u) {
        std::snprintf(size_buf, sizeof(size_buf), "%.1f KB",
                      static_cast<double>(icon_bytes.size()) / 1024.0);
    } else {
        std::snprintf(size_buf, sizeof(size_buf), "%.2f MB",
                      static_cast<double>(icon_bytes.size()) / (1024.0 * 1024.0));
    }
    if (valid && count > 0u) {
        return "已嵌入自定义图标（" + std::to_string(count) + " 帧，" + size_buf + "）";
    }
    return std::string("已嵌入图标数据（") + size_buf + "）";
}

bool validate_compiler_plugin_name(std::string_view plugin_utf8,
                                   eobjparse::text::Charset charset,
                                   std::string& out_error) {
    out_error.clear();
    if (plugin_utf8.empty()) return true;
    if (plugin_utf8.find('\0') != std::string_view::npos) {
        out_error = "编译插件名称不能包含空字节";
        return false;
    }
    const std::string encoded = eobjparse::text::EncodeFromUtf8(plugin_utf8, charset);
    if (plugin_utf8.size() > eobjparse::sections::kUserInfoCompilerPluginBytes ||
        encoded.size() > eobjparse::sections::kUserInfoCompilerPluginBytes) {
        out_error = "编译插件名称长度不能超过 20 字节";
        return false;
    }
    return true;
}

bool apply_module_protection_change(eobjparse::Project& raw,
                                    std::string_view old_password_utf8,
                                    std::string_view new_password_utf8,
                                    std::string_view confirm_password_utf8,
                                    bool change_password,
                                    std::string_view hint_utf8,
                                    std::string& out_error) {
    out_error.clear();
    if (change_password) {
        if (raw.auxInfo3.HasPassword() && old_password_utf8 != raw.auxInfo3.password) {
            out_error = "易模块旧密码不正确";
            return false;
        }
        if (new_password_utf8 != confirm_password_utf8) {
            out_error = "易模块新密码与复核不一致";
            return false;
        }
        if (new_password_utf8.find('\0') != std::string_view::npos) {
            out_error = "易模块密码不能包含空字节";
            return false;
        }
    }
    if (count_utf8_codepoints(hint_utf8) > kMaxModulePasswordHintChars) {
        out_error = "易模块密码提示不能超过 500 字";
        return false;
    }
    const std::string encoded_hint = eobjparse::text::EncodeFromUtf8(hint_utf8, raw.Charset());
    if (hint_utf8.size() > kMaxModulePasswordHintBytes ||
        encoded_hint.size() > kMaxModulePasswordHintBytes) {
        out_error = "易模块密码提示超出 1024 字节上限";
        return false;
    }

    if (change_password) {
        raw.auxInfo3.password.assign(new_password_utf8);
    }
    raw.auxInfo3.hint.assign(hint_utf8);
    // 密码、提示、外部文件全塞在辅助段3，原版的段划分真是想到哪写到哪
    const bool need_aux3 = !raw.auxInfo3.password.empty() ||
                           !raw.auxInfo3.hint.empty() ||
                           !raw.auxInfo3.relatedExternalFiles.empty() ||
                           !raw.auxInfo3.extraTrailing.empty();
    raw.auxInfo3.present = need_aux3;
    if (need_aux3) {
        ensure_section_slot(raw, eobjparse::archive::SectionKind::AuxInfo3);
    }
    return true;
}

bool apply_source_password_change(IdeProjectDoc& doc,
                                  std::string_view old_password_utf8,
                                  std::string_view new_password_utf8,
                                  std::string_view confirm_password_utf8,
                                  bool change_password,
                                  std::string& out_error) {
    out_error.clear();
    if (!change_password) return true;
    const bool has_existing = !doc.source_password.empty();
    if (has_existing && old_password_utf8 != doc.source_password) {
        out_error = "源程序旧密码不正确";
        return false;
    }
    if (new_password_utf8 != confirm_password_utf8) {
        out_error = "源程序新密码与复核不一致";
        return false;
    }
    if (!new_password_utf8.empty()) {
        if (new_password_utf8.find('\0') != std::string_view::npos) {
            out_error = "源程序密码不能包含空字节";
            return false;
        }
        if (!utf8_lossless_in_gbk(new_password_utf8)) {
            out_error = "源程序密码须可用 GBK 无损表示（兼容 WTLE 源码加密外壳）";
            return false;
        }
    }
    doc.source_password.assign(new_password_utf8);
    doc.raw.wasEncrypted = !doc.source_password.empty();
    return true;
}

namespace {

// One-time import for the pre-release designer. A project with native
// forms never depends on assembly names, including after the first save.
bool upgrade_designer_forms(eobjparse::Project& raw, std::string& error) {
    using namespace eobjparse;
    if (raw.systemInfo.target != sections::CompileTarget::UniversalApp ||
        !raw.resource.forms.empty() || !raw.hasProgram) return true;
    auto& assemblies = raw.program.assemblies;
    auto find_assembly = [&](const std::string& name) {
        return std::ranges::find(assemblies, "窗口程序集_" + name, &sections::Assembly::name);
    };
    const auto& constants = raw.resource.constants;
    if (find_assembly("主界面") == assemblies.end() ||
        std::ranges::find(constants, "主界面布局", &sections::ResourceConstant::name) == constants.end()) return true;
    std::vector<std::string> names{"主界面"};
    for (const auto& c : constants) {
        if (!c.name.starts_with("窗口") || !c.name.ends_with("布局")) continue;
        auto name = c.name.substr(0, c.name.size() - std::string_view("布局").size());
        if (find_assembly(name) != assemblies.end()) names.push_back(std::move(name));
    }
    const SdkMetadataIndex pending;
    for (const auto& name : names) {
        auto a = find_assembly(name);
        const auto layout = std::ranges::find(constants, name + "布局", &sections::ResourceConstant::name);
        const auto style = std::ranges::find(constants, name + "样式", &sections::ResourceConstant::name);
        if (layout == constants.end() || style == constants.end() || !a->IsOrdinary() || a->owner) {
            error = "旧设计窗口的程序集或布局资源不完整：" + name;
            return false;
        }
        auto serial = next_project_serial(raw);
        append_form(raw, name, serial);
        auto& f = raw.resource.forms.back();
        universal::set_resources(f, layout->id, style->id);
        const auto old = a->id;
        a->owner = f.id;
        a->id = f.record.assemblyId = edk::ids::SetLow24(
            static_cast<u32>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift, old);
        for (auto& h : raw.program.handlers) if (h.assembly == old) h.assembly = a->id;
        for (auto& attr : raw.extendedAttributes.entries) {
            if (attr.ownerId == old) attr.ownerId = a->id;
            if (attr.targetId == old) attr.targetId = a->id;
        }
        if (!sync_universal_form(raw, raw.resource.forms.size() - 1, pending)) {
            error = "无法导入旧设计窗口的布局：" + name;
            return false;
        }
    }
    return true;
}

// 兼容属性可能已经在源码中。比较单个或分组的布尔宏时忽略空格和显式的“=真”。
std::string legacy_condition_key(std::string_view expr) {
    std::string key;
    while (!expr.empty()) {
        if (expr.starts_with("＝")) {
            key += '=';
            expr.remove_prefix(std::string_view("＝").size());
        } else {
            if (static_cast<unsigned char>(expr.front()) > 0x20) key += expr.front();
            expr.remove_prefix(1);
        }
    }
    for (size_t pos = 0; (pos = key.find("=真", pos)) != std::string::npos;) {
        const size_t len = std::string_view("=真").size();
        if (pos + len == key.size() || std::string_view(key).substr(pos + len).starts_with("或"))
            key.erase(pos, len);
        else
            pos += len;
    }
    return key;
}

void upgrade_condition_remarks(IdeProjectDoc& doc) {
    using Kind = eobjparse::sections::AttrTargetKind;
    auto& p = doc.raw;
    if (!p.hasProgram || p.systemInfo.fileType != eobjparse::sections::FileType::Source ||
        !doc.source_statement_issues.empty()) return;

    auto& attrs = p.extendedAttributes;
    // 只比较同一声明的条件。新增属性时 vector 可能重新分配，索引中只保留下标。
    std::unordered_multimap<uint32_t, size_t> by_target;
    for (size_t i = 0; i < attrs.entries.size(); ++i) {
        const auto& a = attrs.entries[i];
        if (eobjparse::sections::IsEnableCondition(a.name)) by_target.emplace(a.targetId, i);
    }
    const auto upgrade = [&](auto& item, Kind kind, uint32_t owner = 0) {
        if (!item.id || item.remark.find('$') == std::string::npos) return;
        auto prefix = p.compileConditions.ParseLegacyPrefix(item.remark);
        if (!prefix) return;
        doc.legacy_condition_remarks.emplace(item.id, item.remark);
        for (auto& expr : prefix->expressions) {
            const auto key = legacy_condition_key(expr);
            const auto [first, last] = by_target.equal_range(item.id);
            if (std::any_of(first, last, [&](const auto& entry) {
                const auto& a = attrs.entries[entry.second];
                return a.ownerId == owner && a.targetKind == kind &&
                       eobjparse::text::CaseInsensitiveEqualUtf8(legacy_condition_key(a.value), key);
            })) continue;
            by_target.emplace(item.id, attrs.entries.size());
            attrs.Add({.targetId = item.id, .ownerId = owner, .targetKind = kind,
                       .name = "启用条件", .value = std::move(expr)});
        }
        item.remark.erase(0, prefix->bodyOffset);
    };
    for (auto& a : p.program.assemblies) {
        upgrade(a, a.IsClass() ? Kind::Class : Kind::Assembly);
        for (auto& v : a.variableList) if (v.decoded) upgrade(v, Kind::AssemblyVar, a.id);
    }
    for (auto& h : p.program.handlers) {
        upgrade(h, Kind::Handler);
        for (auto& v : h.localVariables) if (v.decoded) upgrade(v, Kind::Local, h.id);
    }
    for (auto& v : p.program.globals) if (v.decoded) upgrade(v, Kind::Global);
    for (auto& d : p.program.dllCommands) upgrade(d, Kind::DllCommand);
    for (auto& t : p.program.dataTypes) upgrade(t, Kind::DataType);
}

} // namespace

bool load_project_from_file(const std::string& path_utf8,
                            const std::string& password_utf8,
                            IdeProjectDoc& out_doc,
                            std::string& out_error,
                            LoadProjectInfo* out_info) {
    out_error.clear();
    if (out_info) *out_info = LoadProjectInfo{};
    auto loaded = eobjparse::LoadProjectFile(utf8_to_fs_path(path_utf8), password_utf8);
    if (!loaded) {
        const auto& diag = loaded.error();
        if (out_info) {
            if (diag.code == "A0012") {
                out_info->needs_password = true;
                out_info->was_encrypted = true;
            } else if (diag.code == "A0013") {
                out_info->wrong_password = true;
                out_info->was_encrypted = true;
            }
        }
        out_error = diag.code.empty() ? diag.message : (diag.code + ": " + diag.message);
        return false;
    }

    IdeProjectDoc doc;
    doc.raw = std::move(*loaded);
    const eobjparse::text::Charset original_charset = doc.raw.Charset();
    doc.source_charset = original_charset;
    if (doc.raw.hasProgram && doc.raw.systemInfo.fileType == eobjparse::sections::FileType::Source)
        doc.source_statement_issues = eobjparse::sections::CheckSourceStatementIndices(doc.raw.program);
    // 转码会重建行索引。保留可疑工程的原始语句和索引供查看。
    const bool upgraded = doc.source_statement_issues.empty() &&
                          eobjparse::UpgradeProjectToUtf8(doc.raw, &out_error);
    if (!out_error.empty()) return false;
    if (doc.source_statement_issues.empty() && !upgrade_designer_forms(doc.raw, out_error)) return false;
    upgrade_condition_remarks(doc);
    if (doc.raw.hasProgram && doc.raw.systemInfo.fileType == eobjparse::sections::FileType::Source &&
        doc.source_statement_issues.empty() && !doc.raw.moduleRecords.modules.empty()) {
        sync_missing_module_stubs(doc.raw, path_utf8);
    }
    doc.path_utf8 = path_utf8;
    doc.file_sha256 = ec::platform::sha256_file_hex(path_utf8);
    if (doc.raw.wasEncrypted) {
        doc.source_password = password_utf8;
    }
    doc.loaded = true;
    doc.dirty = false;
    if (out_info) {
        out_info->was_encrypted = doc.raw.wasEncrypted;
        out_info->upgraded_from_gbk = upgraded;
        out_info->source_charset = original_charset;
        out_info->password_hint = doc.raw.modulePasswordHint;
    }
    out_doc = std::move(doc);
    return true;
}

std::string project_target_change_error(const eobjparse::Project& raw,
                                        eobjparse::sections::CompileTarget target) {
    using Target = eobjparse::sections::CompileTarget;
    const auto previous = raw.systemInfo.target;
    if (previous == target) return {};
    if (eobjparse::sections::IsMobileNativeTarget(previous) !=
        eobjparse::sections::IsMobileNativeTarget(target)) {
        return "移动原生程序 (实验性) 与桌面/全平台工程不能直接互转。请新建目标工程并迁移所需代码。";
    }
    if (previous == Target::UniversalApp || target == Target::UniversalApp)
        return "全平台程序与普通工程不能直接互转。请新建目标工程并迁移所需代码。";
    return {};
}

bool create_new_project(ProjectTemplateKind kind,
                        const std::string& project_name_utf8,
                        const CoreLibraryMeta& core_meta,
                        IdeProjectDoc& out_doc,
                        uint32_t entry_preference) {
    IdeProjectDoc doc;
    doc.project_format = ProjectFormat::EzDir;
    auto& raw = doc.raw;

    // 1. 系统信息段 (0x02) —— 新版工程统一默认 UTF-8
    raw.hasSystemInfo = true;
    raw.systemInfo.major = 5;
    raw.systemInfo.minor = 9;
    raw.systemInfo.magic = eobjparse::sections::kSystemInfoMagic;
    raw.systemInfo.charset = eobjparse::text::Charset::Utf8;
    set_ert_source_version(raw.systemInfo);
    raw.systemInfo.fileType = eobjparse::sections::FileType::Source;
    raw.systemInfo.reserved = 0;
    raw.systemInfo.target = static_cast<eobjparse::sections::CompileTarget>(static_cast<uint32_t>(kind));

    // 2. 用户信息段 (0x01)
    raw.hasUserInfo = true;
    raw.userInfo.programName = project_name_utf8.empty() ? "新建程序" : project_name_utf8;
    raw.userInfo.major = 1;
    raw.userInfo.minor = 0;
    raw.userInfo.build = 0;
    raw.userInfo.revision = 0;
    raw.userInfo.omitVersion = 0;
    raw.userInfo.writeVersionInApp = true;

    // 3. 程序段 (0x03)
    raw.hasProgram = true;
    raw.program.magic = eobjparse::sections::kProgramMagic;
    raw.program.allocatedId = 0x10005u;
    raw.program.flags = 1u;
    raw.program.hasProgramGuid = true;
    raw.program.programGuid = generate_random_guid();

    if (edk::runtime::from_guid(core_meta.guid) != edk::runtime::CoreKind::Ert) return false;
    const bool universal = kind == ProjectTemplateKind::UniversalApp;
    eobjparse::sections::LibraryDescriptor runtime;
    runtime.file = "ert";
    runtime.guid = core_meta.guid;
    runtime.major = core_meta.major_ver;
    runtime.minor = core_meta.minor_ver;
    runtime.name = core_meta.name;
    runtime.wellFormed = true;
    runtime.raw = eobjparse::sections::FormatLibraryDescriptor(runtime);
    raw.program.libraries.push_back(std::move(runtime));

    eobjparse::sections::LibraryRequirement req;
    req.commands = core_meta.cmd_count;
    req.types = core_meta.type_count;
    req.constants = core_meta.const_count;
    raw.program.libraryRequirements.push_back(req);
    if (project_ui_kind(raw.systemInfo.target) != edk::runtime::UiKind::None) {
        eobjparse::sections::LibraryDescriptor ui;
        ui.file = universal ? "algui" : "win32";
        ui.guid = universal ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
        ui.name = universal ? "AlGUI 界面支持库" : "Windows 基础窗口支持库";
        ui.major = 1;
        ui.minor = 0;
        ui.wellFormed = true;
        ui.raw = eobjparse::sections::FormatLibraryDescriptor(ui);
        raw.program.libraries.push_back(std::move(ui));
        raw.program.libraryRequirements.emplace_back();
    }
    const auto req_blobs = eobjparse::sections::EncodeLibraryRequirements(raw.program.libraryRequirements);
    raw.program.libMinCmdCountsRaw = req_blobs.commandCounts;
    raw.program.libMinTypeCountsRaw = req_blobs.typeCounts;
    raw.program.libMinConstCountsRaw = req_blobs.constantCounts;

    // 4. 程序资源段 (0x04)
    raw.resource.present = true;

    auto make_handler = [](uint32_t id, uint32_t asm_id, uint32_t flags,
                           uint32_t result_type, const std::string& name,
                           eobjparse::bytes statements) {
        eobjparse::sections::Handler h;
        h.id = id;
        h.assembly = asm_id;
        h.flags = flags;
        h.resultType = result_type;
        h.name = name;
        h.code.statements = std::move(statements);
        (void)eobjparse::program::ReindexHandlerBlocks(h.code);
        return h;
    };
    auto make_empty_handler = [&](uint32_t id, uint32_t asm_id, uint32_t flags,
                                  uint32_t result_type, const std::string& name) {
        return make_handler(id, asm_id, flags, result_type, name, make_empty_statement_bytes());
    };

    if (kind == ProjectTemplateKind::WinForm && entry_preference == 2u) {
        // 对齐原版易语言「系统配置 -> 基本 -> 通过名称为“_启动子程序”的子程序启动」：
        // 新建 Windows 窗口程序时创建「程序集1」与「_启动子程序 (整数型)」，不预先生成「_启动窗口」；
        // 保留 WindowsForm 目标与 win32 支持库，后续可随时插入窗口并由载入()调入。
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kMainId = 0x04010001u;

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.name = "程序集1";
        a.members.push_back(kMainId);

        auto main_h = make_handler(
            kMainId, kAsmId, 0u, edk::abi::Raw(edk::abi::SystemDataType::Int), "_启动子程序",
            make_return_zero_statement_bytes());
        main_h.remark = "本子程序在程序启动后最先执行";
        raw.program.handlers.push_back(std::move(main_h));
        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod = 0u;
    } else if (kind == ProjectTemplateKind::WinForm) {
        constexpr uint32_t kFormId = 0x52010001u;
        constexpr uint32_t kRootUnitId = 0x06010000u;

        // 对齐原版易语言（e-window-exe-new-proj.e）与 MFC CreateBlankWindowProgram：
        // 新建 Windows 窗口程序默认只创建「_启动窗口」（record.assemblyId = 0），
        // 不预先生成「窗口程序集_启动窗口」，直到首次添加事件时才由 ensure_form_assembly 延迟创建。
        raw.program.mainMethod = 0u;

        eobjparse::sections::Form form;
        form.id = kFormId;
        form.name = "_启动窗口";
        form.remark = "在程序启动后自动调入本窗口";
        form.record.assemblyId = 0u;

        eobjparse::sections::FormUnit root;
        root.id = kRootUnitId;
        root.dataType = window_root_type(raw);
        root.name = "_启动窗口";
        root.remark = form.remark;
        root.left = 50;
        root.top = 50;
        root.width = 380;
        root.height = 250;
        root.parent = 0u;
        root.flags = 1u;
        root.tabIndex = -1;
        root.complete = true;
        form.units.push_back(std::move(root));
        raw.resource.forms.push_back(std::move(form));
    } else if (universal) {
        std::string name;
        size_t fi, ai;
        if (!insert_new_form(raw, name, fi, ai)) return false;
    } else if (eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target)) {
        constexpr uint32_t kFormId = 0x52010001u;
        constexpr uint32_t kRootUnitId = 0x16010001u;
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kInitId = 0x04010001u;

        eobjparse::sections::Form form;
        form.id = kFormId;
        form.name = "主页面";
        form.remark = "移动原生主页面（@后端: mobile）";
        form.record.assemblyId = kAsmId;

        eobjparse::sections::FormUnit root;
        root.id = kRootUnitId;
        root.dataType = eobjparse::universal::kMobilePageDataType;
        root.name = "主页面";
        root.remark = form.remark;
        root.left = 0;
        root.top = 0;
        root.width = 390;
        root.height = 844;
        root.parent = 0u;
        root.flags = 1u;
        root.tabIndex = -1;
        root.complete = true;
        form.units.push_back(std::move(root));
        raw.resource.forms.push_back(std::move(form));

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.owner = kFormId;
        a.name = "主页面";
        a.members.push_back(kInitId);

        auto init_h = make_empty_handler(kInitId, kAsmId, 0u, 0u, "初始化");
        init_h.remark = "页面首次展示时调用";
        raw.program.handlers.push_back(std::move(init_h));
        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod = 0u;

        doc.mobile_page_uis["主页面"] = default_mobile_page_ui_ez(
            raw.systemInfo.target, raw.userInfo.programName, "主页面", true);
    } else {
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kMainId = 0x04010001u;

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.name = "程序集1";
        a.members.push_back(kMainId);

        const bool is_console =
            (kind == ProjectTemplateKind::WinConsole || kind == ProjectTemplateKind::LinuxConsole);
        const uint32_t main_ret =
            is_console ? edk::abi::Raw(edk::abi::SystemDataType::Int) : 0u;
        auto main_h = is_console
            ? make_handler(kMainId, kAsmId, 0u, main_ret, "_启动子程序",
                           make_return_zero_statement_bytes())
            : make_empty_handler(kMainId, kAsmId, 0u, main_ret, "_启动子程序");
        if (is_console) {
            main_h.remark = "本子程序在程序启动后最先执行";
        }
        raw.program.handlers.push_back(std::move(main_h));

        if (kind == ProjectTemplateKind::WinDll) {
            constexpr uint32_t kPubId = 0x04010002u;
            constexpr uint32_t kPrivId = 0x04010003u;
            a.members.push_back(kPubId);
            a.members.push_back(kPrivId);
            raw.program.handlers.push_back(make_empty_handler(kPubId, kAsmId, 8u, 0u, "TestPub1"));
            raw.program.handlers.push_back(make_empty_handler(kPrivId, kAsmId, 0u, 0u, "未公开子程序"));
        } else if (kind == ProjectTemplateKind::WinModule || kind == ProjectTemplateKind::LinuxModule) {
            constexpr uint32_t kTmpId = 0x04010002u;
            a.members.push_back(kTmpId);
            raw.program.handlers.push_back(make_empty_handler(kTmpId, kAsmId, 0u, 0u, "_临时子程序"));
        }

        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod =
            (kind == ProjectTemplateKind::WinModule || kind == ProjectTemplateKind::LinuxModule)
                ? 0u
                : kMainId;
    }

    doc.loaded = true;
    doc.dirty = false;
    out_doc = std::move(doc);
    return true;
}

std::string default_mobile_page_ui_ez(eobjparse::sections::CompileTarget target,
                                      const std::string& project_name_utf8,
                                      const std::string& page_name_utf8,
                                      bool is_main_page) {
    (void)target;
    (void)project_name_utf8;
    const std::string page_name = trim_utf8(page_name_utf8).empty()
        ? std::string("主页面") : trim_utf8(page_name_utf8);
    const std::string asm_name = is_main_page ? ("窗口程序集_" + page_name) : page_name;
    return
        "@后端: mobile\n"
        "@程序集: " + asm_name + "\n"
        "\n"
        "页面 " + page_name + " {\n"
        "    滚动区域 主滚动区 {\n"
        "        内边距: 16\n"
        "        间距: 12\n"
        "    }\n"
        "}\n";
}

bool insert_new_mobile_page(IdeProjectDoc& doc,
                            std::string& out_page_name,
                            size_t& out_form_idx,
                            size_t& out_asm_idx) {
    out_page_name.clear();
    out_form_idx = 0;
    out_asm_idx = 0;
    auto& raw = doc.raw;
    if (!eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target)) return false;

    auto name_exists = [&](const std::string& n) -> bool {
        for (const auto& f : raw.resource.forms) if (f.name == n) return true;
        for (const auto& a : raw.program.assemblies) {
            if (a.name == n || a.name == ("窗口程序集_" + n)) return true;
        }
        return doc.mobile_page_uis.count(n) != 0u;
    };

    std::string page_name;
    for (int idx = 2; idx < 1000; ++idx) {
        std::string cand = "页面" + std::to_string(idx);
        if (!name_exists(cand)) {
            page_name = std::move(cand);
            break;
        }
    }
    if (page_name.empty()) return false;

    uint32_t max_form_id = 0x52010000u;
    uint32_t max_unit_id = 0x16010000u;
    for (const auto& f : raw.resource.forms) {
        if (edk::ids::AllType(f.id) == edk::ids::kKindForm && f.id > max_form_id) max_form_id = f.id;
        for (const auto& u : f.units) {
            if (edk::ids::AllType(u.id) == edk::ids::kKindFormUnit && u.id > max_unit_id) max_unit_id = u.id;
        }
    }
    constexpr uint32_t kWinAsmKind =
        static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift;
    uint32_t max_asm_id = kWinAsmKind | 0x010000u;
    for (const auto& a : raw.program.assemblies) {
        if (edk::ids::AllType(a.id) == kWinAsmKind && a.id > max_asm_id) max_asm_id = a.id;
    }
    uint32_t max_handler_id = 0x04010000u;
    for (const auto& h : raw.program.handlers) {
        if (edk::ids::AllType(h.id) == edk::ids::kKindSubprogram && h.id > max_handler_id) max_handler_id = h.id;
    }

    const uint32_t serial_floor = next_project_serial(raw);
    const uint32_t form_id = edk::ids::SetLow24(
        edk::ids::kKindForm, std::max(edk::ids::Low24(max_form_id) + 1u, serial_floor));
    const uint32_t unit_id = edk::ids::SetLow24(
        edk::ids::kKindFormUnit, std::max(edk::ids::Low24(max_unit_id) + 1u, edk::ids::Low24(form_id) + 1u));
    const uint32_t asm_id = edk::ids::SetLow24(
        kWinAsmKind, std::max(edk::ids::Low24(max_asm_id) + 1u, edk::ids::Low24(unit_id) + 1u));
    const uint32_t init_id = edk::ids::SetLow24(
        edk::ids::kKindSubprogram, std::max(edk::ids::Low24(max_handler_id) + 1u, edk::ids::Low24(asm_id) + 1u));
    const uint32_t back_id = edk::ids::SetLow24(
        edk::ids::kKindSubprogram, edk::ids::Low24(init_id) + 1u);
    raw.program.allocatedId = std::max(edk::ids::Low24(raw.program.allocatedId), edk::ids::Low24(back_id) + 1u);

    eobjparse::sections::Form form;
    form.id = form_id;
    form.name = page_name;
    form.remark = "移动原生页面（@后端: mobile）";
    form.record.assemblyId = asm_id;

    eobjparse::sections::FormUnit root;
    root.id = unit_id;
    root.dataType = eobjparse::universal::kMobilePageDataType;
    root.name = page_name;
    root.left = 0;
    root.top = 0;
    root.width = 390;
    root.height = 844;
    root.parent = 0u;
    root.flags = 1u;
    root.tabIndex = -1;
    root.complete = true;
    form.units.push_back(std::move(root));
    out_form_idx = raw.resource.forms.size();
    raw.resource.forms.push_back(std::move(form));

    eobjparse::sections::Assembly a;
    a.id = asm_id;
    a.owner = form_id;
    a.name = page_name;
    a.members.push_back(init_id);
    a.members.push_back(back_id);
    out_asm_idx = raw.program.assemblies.size();
    raw.program.assemblies.push_back(std::move(a));

    auto make_h = [&](uint32_t id, const std::string& hname, const char* remark) {
        eobjparse::sections::Handler h;
        h.id = id;
        h.assembly = asm_id;
        h.name = hname;
        h.remark = remark;
        h.code.statements = make_empty_statement_bytes();
        (void)eobjparse::program::ReindexHandlerBlocks(h.code);
        return h;
    };
    raw.program.handlers.push_back(make_h(init_id, page_name + "_初始化", "页面进入时调用"));
    raw.program.handlers.push_back(make_h(back_id, page_name + "_主要操作", "页面自定义操作回调（返回上页可直接使用内置命令“返回上页”）"));

    doc.mobile_page_uis[page_name] = default_mobile_page_ui_ez(
        raw.systemInfo.target, raw.userInfo.programName, page_name, false);
    doc.dirty = true;
    out_page_name = page_name;
    return true;
}

bool scaffold_mobile_native_project_dir(eobjparse::sections::CompileTarget target,
                                        const std::string& project_name_utf8,
                                        const std::filesystem::path& project_dir,
                                        std::filesystem::path& out_manifest_path,
                                        std::string& out_error) {
    out_manifest_path.clear();
    out_error.clear();
    if (!eobjparse::sections::IsMobileNativeTarget(target)) {
        out_error = "指定的目标不是移动原生程序";
        return false;
    }

    const bool is_harmony = (target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    const std::string proj_name = trim_utf8(project_name_utf8).empty()
        ? std::string("新建程序") : trim_utf8(project_name_utf8);
    const std::string package_name = is_harmony
        ? "com.openeasy.mobile.harmonyapp" : "com.openeasy.mobile.androidapp";
    const std::string target_str = is_harmony ? "HarmonyApp" : "AndroidApp";

    auto escape_quoted = [](std::string_view s) {
        std::string out;
        out.reserve(s.size() + 8u);
        for (char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\r') out += "\\r";
            else if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else out.push_back(c);
        }
        return out;
    };
    const std::string escaped_name = escape_quoted(proj_name);

    const std::string eproj_content =
        "{\n"
        "  \"standard\": \"e26\",\n"
        "  \"name\": \"" + escaped_name + "\",\n"
        "  \"version\": \"1.0.0.0\",\n"
        "  \"target\": \"" + target_str + "\",\n"
        "  \"packageName\": \"" + package_name + "\",\n"
        "  \"sourceDir\": \"src\",\n"
        "  \"entry\": {\n"
        "    \"source\": \"src/主页面.win.ez\",\n"
        "    \"ui\": \"src/主页面.ui.ez\"\n"
        "  },\n"
        "  \"libraries\": [\n"
        "    { \"stem\": \"mobile_core\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"mobile_ui\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"mobile_stdlib\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"miniert\", \"minVersion\": \"0.1\" }\n"
        "  ]\n"
        "}\n";

    const std::string win_ez_content =
        ".版本 2\n"
        ".程序集 窗口程序集_主页面\n"
        ".移动程序 " + proj_name + ", " + package_name + "\n"
        ".引用支持库 移动核心\n"
        ".引用支持库 液态玻璃界面\n"
        ".引用支持库 移动标准库\n"
        ".引用支持库 MiniERT\n"
        "\n"
        "@状态 深色模式, 逻辑型, 假\n"
        "\n"
        ".子程序 初始化\n"
        "    ' 页面首次展示时执行初始化逻辑\n";

    const std::string ui_ez_content = default_mobile_page_ui_ez(target, proj_name, "主页面", true);

    const std::filesystem::path manifest_path =
        project_dir / utf8_to_fs_path(easy_lang::default_eproj_filename(proj_name));
    const std::filesystem::path win_ez_path = project_dir / utf8_to_fs_path("src/主页面.win.ez");
    const std::filesystem::path ui_ez_path = project_dir / utf8_to_fs_path("src/主页面.ui.ez");

    if (!write_bytes_atomic(manifest_path,
                            reinterpret_cast<const uint8_t*>(eproj_content.data()),
                            eproj_content.size(), out_error)) {
        return false;
    }
    if (!write_bytes_atomic(win_ez_path,
                            reinterpret_cast<const uint8_t*>(win_ez_content.data()),
                            win_ez_content.size(), out_error)) {
        return false;
    }
    if (!write_bytes_atomic(ui_ez_path,
                            reinterpret_cast<const uint8_t*>(ui_ez_content.data()),
                            ui_ez_content.size(), out_error)) {
        return false;
    }
    out_manifest_path = manifest_path;
    return true;
}

bool sync_form_units_to_project(IdeProjectDoc& doc,
                                size_t form_index,
                                const std::vector<FormUnitSnapshot>& units,
                                std::string& out_error) {
    if (!doc.loaded) {
        out_error = "当前没有已加载的工程";
        return false;
    }
    if (form_index >= doc.raw.resource.forms.size()) {
        out_error = "窗体索引越界";
        return false;
    }
    if (units.empty()) {
        out_error = "窗体组件快照为空";
        return false;
    }

    auto& form = doc.raw.resource.forms[form_index];
    std::unordered_map<uint32_t, eobjparse::sections::FormUnit> existing;
    existing.reserve(form.units.size());
    for (const auto& u : form.units) existing.emplace(u.id, u);

    std::vector<eobjparse::sections::FormUnit> updated;
    updated.reserve(units.size());

    uint32_t max_low24 = edk::ids::Low24(doc.raw.program.allocatedId);
    const uint32_t root_id = units.front().id ? units.front().id : 0x06010000u;

    for (size_t i = 0; i < units.size(); ++i) {
        const auto& snap = units[i];
        eobjparse::sections::FormUnit u;
        if (auto it = existing.find(snap.id); it != existing.end()) {
            u = it->second;
        } else {
            u.id = snap.id;
            u.flags = 1u;
            u.tabIndex = (i == 0) ? -1 : static_cast<int32_t>(i - 1);
        }
        u.id = (i == 0 && u.id == 0) ? root_id : snap.id;
        u.dataType = snap.data_type;
        u.name = snap.name;
        u.left = snap.left;
        u.top = snap.top;
        u.width = snap.width;
        u.height = snap.height;
        u.tag = snap.tag;
        if (snap.visible) u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Visible);
        else u.flags &= ~static_cast<uint32_t>(edk::form::UnitFlag::Visible);
        if (snap.disabled) u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
        else u.flags &= ~static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
        if (snap.locked) {
            u.flags |= 0x10u;
        } else {
            u.flags &= ~0x10u;
        }
        if (!snap.cursor_data.empty()) {
            u.cursorData.assign(snap.cursor_data.data(), snap.cursor_data.size());
        } else if (u.cursorData.empty()) {
            static constexpr uint8_t kZeroCursor[4] = {0, 0, 0, 0};
            u.cursorData.assign(kZeroCursor, 4u);
        }
        u.parent = (i == 0) ? 0u : (snap.parent_id ? snap.parent_id : root_id);
        u.childIds.clear();
        if (!snap.properties.empty()) {
            u.properties.assign(snap.properties.data(), snap.properties.size());
        }
        u.rawPayload.clear();
        u.complete = true;

        max_low24 = std::max(max_low24, edk::ids::Low24(u.id));
        updated.push_back(std::move(u));
    }

    std::unordered_map<uint32_t, size_t> id_to_idx;
    for (size_t i = 0; i < updated.size(); ++i) id_to_idx[updated[i].id] = i;

    // Normalize effective parent index and, if live Z-order ranks diverge from
    // array order (e.g. a newly added control was placed at HWND_TOP), reorder
    // units into top-to-bottom sibling order matching .e / ert runtime.
    std::vector<size_t> parent_idx(updated.size(), 0u);
    std::vector<std::vector<size_t>> children_by_parent(updated.size());
    for (size_t i = 1; i < updated.size(); ++i) {
        const uint32_t pid = updated[i].parent;
        if (auto it = id_to_idx.find(pid); it != id_to_idx.end() && it->second != i) {
            parent_idx[i] = it->second;
        } else {
            parent_idx[i] = 0u;
            updated[i].parent = updated[0].id;
        }
        children_by_parent[parent_idx[i]].push_back(i);
    }
    bool needs_zorder_reorder = false;
    for (const auto& kids : children_by_parent) {
        for (size_t k = 1; k < kids.size(); ++k) {
            const uint32_t z_prev = units[kids[k - 1]].z_order;
            const uint32_t z_curr = units[kids[k]].z_order;
            if (z_prev != 0xFFFFFFFFu && z_curr != 0xFFFFFFFFu && z_prev > z_curr) {
                needs_zorder_reorder = true;
                break;
            }
        }
        if (needs_zorder_reorder) break;
    }
    if (needs_zorder_reorder) {
        for (auto& kids : children_by_parent) {
            std::stable_sort(kids.begin(), kids.end(), [&](size_t a, size_t b) {
                const uint32_t za = units[a].z_order;
                const uint32_t zb = units[b].z_order;
                if (za != zb) return za < zb;
                return a < b;
            });
        }
        std::vector<size_t> new_order;
        new_order.reserve(updated.size());
        std::vector<bool> visited(updated.size(), false);
        auto dfs = [&](auto&& self, size_t idx) -> void {
            if (idx >= updated.size() || visited[idx]) return;
            visited[idx] = true;
            new_order.push_back(idx);
            for (size_t child : children_by_parent[idx]) {
                self(self, child);
            }
        };
        dfs(dfs, 0u);
        for (size_t i = 1; i < updated.size(); ++i) {
            if (!visited[i]) dfs(dfs, i);
        }
        std::vector<eobjparse::sections::FormUnit> reordered;
        reordered.reserve(updated.size());
        for (size_t idx : new_order) {
            reordered.push_back(std::move(updated[idx]));
        }
        updated = std::move(reordered);
        id_to_idx.clear();
        for (size_t i = 0; i < updated.size(); ++i) id_to_idx[updated[i].id] = i;
    }

    for (size_t i = 1; i < updated.size(); ++i) {
        const uint32_t pid = updated[i].parent;
        if (auto it = id_to_idx.find(pid); it != id_to_idx.end() && it->second != i) {
            updated[it->second].childIds.push_back(updated[i].id);
        } else {
            updated[0].childIds.push_back(updated[i].id);
            updated[i].parent = updated[0].id;
        }
    }

    // Preserve / apply 0 page-separator entries in childIds (e.g. 选择夹 / 高级选择夹).
    std::unordered_map<uint32_t, size_t> snap_idx_by_id;
    snap_idx_by_id.reserve(units.size());
    for (size_t k = 0; k < units.size(); ++k) {
        const uint32_t sid = (k == 0 && units[k].id == 0u) ? root_id : units[k].id;
        snap_idx_by_id.try_emplace(sid, k);
    }

    for (size_t i = 0; i < updated.size(); ++i) {
        if (auto sit = snap_idx_by_id.find(updated[i].id);
            sit != snap_idx_by_id.end() && units[sit->second].has_tab_child_ids) {
            const auto& src_children = units[sit->second].child_ids;
            std::unordered_set<uint32_t> remaining;
            remaining.reserve(updated[i].childIds.size());
            for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
                remaining.insert(updated[i].childIds[k]);
            }
            std::vector<uint32_t> rebuilt;
            rebuilt.reserve(src_children.size() + remaining.size());
            for (uint32_t cid : src_children) {
                if (cid == 0u) {
                    rebuilt.push_back(0u);
                } else if (remaining.erase(cid) > 0) {
                    rebuilt.push_back(cid);
                }
            }
            if (!remaining.empty()) {
                // Any untracked surviving child lands on page 0 (before the first 0 separator).
                auto ins = std::find(rebuilt.begin(), rebuilt.end(), 0u);
                for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
                    const uint32_t cid = updated[i].childIds[k];
                    if (remaining.erase(cid) > 0) {
                        ins = rebuilt.insert(ins, cid);
                        ++ins;
                    }
                }
            }
            updated[i].childIds.clear();
            for (uint32_t cid : rebuilt) {
                updated[i].childIds.push_back(cid);
            }
            continue;
        }

        auto old_it = existing.find(updated[i].id);
        if (old_it == existing.end()) continue;
        const auto& old_children = old_it->second.childIds;
        bool has_zero = false;
        for (size_t k = 0; k < old_children.size(); ++k) {
            if (old_children[k] == 0u) {
                has_zero = true;
                break;
            }
        }
        if (!has_zero) continue;

        std::unordered_set<uint32_t> remaining;
        remaining.reserve(updated[i].childIds.size());
        for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
            remaining.insert(updated[i].childIds[k]);
        }

        std::vector<uint32_t> rebuilt;
        rebuilt.reserve(old_children.size() + remaining.size());
        for (size_t k = 0; k < old_children.size(); ++k) {
            const uint32_t cid = old_children[k];
            if (cid == 0u) {
                rebuilt.push_back(0u);
            } else if (remaining.erase(cid) > 0) {
                rebuilt.push_back(cid);
            }
        }
        for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
            const uint32_t cid = updated[i].childIds[k];
            if (remaining.count(cid) > 0) {
                rebuilt.push_back(cid);
            }
        }
        updated[i].childIds.clear();
        for (uint32_t cid : rebuilt) {
            updated[i].childIds.push_back(cid);
        }
    }

    form.units = std::move(updated);
    form.rawUnitTable.clear();
    form.itemOrder.clear();
    doc.raw.resource.present = true;

    if (max_low24 >= edk::ids::Low24(doc.raw.program.allocatedId)) {
        doc.raw.program.allocatedId = max_low24 + 1u;
    }
    return true;
}

bool write_project_snapshot(const IdeProjectDoc& doc,
                            const std::string& out_path_utf8,
                            std::string& out_error) {
    if (!doc.loaded) {
        out_error = "工程尚未加载，无法写出快照";
        return false;
    }
    eobjparse::WriteProjectOptions opt;
    opt.zeroPointerSlots = true;
    opt.zeroRuntimeHandles = true;
    opt.targetCharset = eobjparse::text::Charset::Utf8;
    opt.rebuildVariableTables = true;
    opt.rebuildConstantValues = true;
    eobjparse::bytes payload;
    if (doc.raw.program.libraryRequirements.size() != doc.raw.program.libraries.size()) {
        eobjparse::Project copy = doc.raw;
        sync_library_requirements(copy);
        payload = eobjparse::WriteProjectBytes(copy, opt);
    } else {
        payload = eobjparse::WriteProjectBytes(doc.raw, opt);
    }
    if (payload.empty()) {
        out_error = "eobjparse::WriteProjectBytes 生成了空字节流";
        return false;
    }
    return write_bytes_atomic(utf8_to_fs_path(out_path_utf8),
                              payload.data(), payload.size(), out_error);
}

bool save_project_to_file(IdeProjectDoc& doc,
                          const std::string& path_utf8,
                          std::string& out_error,
                          const SaveProjectOptions& options,
                          SaveProjectStats* out_stats) {
    out_error.clear();
    if (out_stats) *out_stats = SaveProjectStats{};
    if (!doc.loaded) {
        out_error = "工程尚未加载，无法保存";
        return false;
    }
    if (path_utf8.empty()) {
        out_error = "保存路径为空";
        return false;
    }

    namespace fs = std::filesystem;
    const fs::path target = utf8_to_fs_path(path_utf8);
    const fs::path source = utf8_to_fs_path(doc.path_utf8);
    std::error_code file_error;
    const bool existed = fs::exists(target, file_error);
    if (file_error || (existed && !fs::is_regular_file(target, file_error))) {
        out_error = "无法访问目标工程文件：" + path_utf8;
        return false;
    }
    const bool same_file = !source.empty() &&
        (source == target || (existed && fs::equivalent(source, target, file_error)));
    const bool protect_original = !options.original_backup_suffix.empty();
    if (protect_original && doc.path_utf8 != path_utf8) {
        out_error = "保护性保存仅适用于当前工程原件。";
        return false;
    }
    // 原路径与其别名使用加载时的指纹。另存为时仅检查所选目标在本次保存期间是否变化。
    const std::string expected_hash = same_file ? doc.file_sha256 :
        (existed ? ec::platform::sha256_file_hex(path_utf8) : std::string{});
    if ((same_file && !existed) || (existed && expected_hash.empty())) {
        out_error = "工程文件已被删除或无法核对原件，请另存为新文件。";
        return false;
    }

    sync_library_requirements(doc.raw);

    const eobjparse::text::Charset target_charset =
        options.upgrade_to_utf8 ? eobjparse::text::Charset::Utf8 : doc.raw.Charset();
    eobjparse::WriteProjectOptions opt;
    opt.zeroPointerSlots = true;
    opt.zeroRuntimeHandles = true;
    opt.targetCharset = target_charset;
    opt.rebuildVariableTables = true;
    opt.rebuildConstantValues = true;

    eobjparse::bytes payload = eobjparse::WriteProjectBytes(doc.raw, opt);
    if (payload.empty()) {
        out_error = "eobjparse::WriteProjectBytes 生成了空字节流";
        return false;
    }

    const bool should_encrypt = !doc.source_password.empty();
    if (should_encrypt) {
        const std::span<const eobjparse::u8> plain_span(payload.data(), payload.size());
        if (doc.raw.protectedModule) {
            // 对齐 easycl/module_compile.cpp 与 eobjparse/loader.cpp：按目标工程字符集编码密码与提示
            const std::string encoded_pw =
                eobjparse::text::EncodeFromUtf8(doc.source_password, target_charset);
            const std::string encoded_hint =
                eobjparse::text::EncodeFromUtf8(doc.raw.modulePasswordHint, target_charset);
            const std::span<const eobjparse::u8> pw_span(
                reinterpret_cast<const eobjparse::u8*>(encoded_pw.data()), encoded_pw.size());
            const std::span<const eobjparse::u8> hint_span(
                reinterpret_cast<const eobjparse::u8*>(encoded_hint.data()), encoded_hint.size());
            auto enc = eobjparse::crypto::ProtectModule(plain_span, pw_span, hint_span);
            if (!enc) {
                out_error = "加密 .ec 模块失败：" + enc.error();
                return false;
            }
            payload = std::move(*enc);
        } else {
            // .e 源程序 WTLE 外壳（eobjparse/loader.cpp:22,62）：密钥按 GBK 字节编码
            const std::string encoded_pw =
                eobjparse::text::EncodeFromUtf8(doc.source_password, eobjparse::text::Charset::Gbk);
            const std::span<const eobjparse::u8> pw_span(
                reinterpret_cast<const eobjparse::u8*>(encoded_pw.data()), encoded_pw.size());
            payload = eobjparse::crypto::ProtectSource(plain_span, pw_span);
        }
    }

    fs::path tmp;
    if (!write_temp_file(target, payload.data(), payload.size(), tmp, out_error)) {
        return false;
    }

    if (options.verify_roundtrip) {
        const std::string verify_pw = should_encrypt ? doc.source_password : std::string{};
        if (!verify_written_project_file(tmp, doc.raw, verify_pw, !options.upgrade_to_utf8,
                                         out_stats, out_error)) {
            std::error_code rm_ec;
            fs::remove(tmp, rm_ec);
            return false;
        }
    } else if (out_stats) {
        out_stats->sections = doc.raw.sectionSlots.size();
        out_stats->assemblies = doc.raw.program.assemblies.size();
        out_stats->handlers = doc.raw.program.handlers.size();
        out_stats->forms = doc.raw.resource.forms.size();
        out_stats->units = total_form_units(doc.raw);
        out_stats->menus = total_form_menus(doc.raw);
    }

    const auto fail_save = [&](std::string message) {
        fs::remove(tmp, file_error);
        out_error = std::move(message);
        return false;
    };
    const auto target_unchanged = [&] {
        if (!existed) return !fs::exists(target, file_error) && !file_error;
        return ec::platform::sha256_file_hex(path_utf8) == expected_hash;
    };
    if (!target_unchanged()) {
        return fail_save("工程文件已在外部变更，请另存为新文件或重新打开。");
    }

    std::string bak_path;
    if (existed && (protect_original || options.create_backup)) {
        fs::path backup = target;
        if (protect_original) {
            backup += utf8_to_fs_path(options.original_backup_suffix);
            // 重试只允许复用内容一致、独立于源文件的旧备份。
            fs::copy_file(target, backup, fs::copy_options::none, file_error);
            if (fs::equivalent(target, backup, file_error) ||
                ec::platform::sha256_file_hex(fs_path_to_utf8(backup)) != expected_hash) {
                return fail_save("无法保留工程原件备份：" + fs_path_to_utf8(backup));
            }
        } else {
            backup.replace_extension(".bak");
            if (fs::equivalent(target, backup, file_error) ||
                (!source.empty() && fs::equivalent(source, backup, file_error))) {
                // 编辑 .bak 或从 .bak 另存为同名 .e 时，不能把备份写回原件。
                backup = target;
                backup += ".bak";
            }
            fs::path staged = tmp;
            staged += ".bak";
            if (!fs::copy_file(target, staged, fs::copy_options::none, file_error)) {
                return fail_save("无法创建工程备份：" + fs_path_to_utf8(backup));
            }
            if (ec::platform::sha256_file_hex(fs_path_to_utf8(staged)) != expected_hash) {
                fs::remove(staged, file_error);
                return fail_save("工程备份校验失败：" + fs_path_to_utf8(backup));
            }
            if (!commit_temp_to_target(staged, backup, out_error)) return fail_save(out_error);
        }
        bak_path = fs_path_to_utf8(backup);
        if (!target_unchanged()) {
            return fail_save("工程文件在备份期间已变更，请另存为新文件或重新打开。");
        }
    }
    if (!commit_temp_to_target(tmp, target, out_error)) return false;
    if (out_stats) {
        out_stats->backup_written = !bak_path.empty();
        out_stats->backup_path_utf8 = std::move(bak_path);
    }

    doc.raw.systemInfo.charset = target_charset;
    doc.raw.wasEncrypted = should_encrypt;
    doc.legacy_condition_remarks.clear();
    doc.project_format = ProjectFormat::BinaryE;
    doc.path_utf8 = path_utf8;
    doc.file_sha256 = ec::platform::sha256_hex(
        {reinterpret_cast<const char*>(payload.data()), payload.size()});
    doc.dirty = false;
    return true;
}

MigrationDiagnosticSummary parse_migration_diagnostic(std::string_view raw_output_utf8) {
    MigrationDiagnosticSummary out;

    auto read_str_field = [](yyjson_val* obj, const char* key) -> std::string {
        if (!obj) return {};
        yyjson_val* v = yyjson_obj_get(obj, key);
        if (!v || !yyjson_is_str(v)) return {};
        const char* s = yyjson_get_str(v);
        const size_t n = yyjson_get_len(v);
        return s ? std::string(s, n) : std::string{};
    };

    auto try_parse_json = [](std::string_view slice) -> yyjson_doc* {
        if (slice.empty()) return nullptr;
        return yyjson_read(slice.data(), slice.size(), YYJSON_READ_NOFLAG);
    };

    const std::string trimmed_all = trim_utf8(std::string(raw_output_utf8));
    yyjson_doc* jdoc = nullptr;
    if (!trimmed_all.empty()) {
        if (trimmed_all.front() == '{') {
            jdoc = try_parse_json(trimmed_all);
        }
        if (!jdoc) {
            // Try individual lines (stdout/stderr may contain non-JSON log lines before/after JSON)
            size_t pos = 0;
            while (pos < raw_output_utf8.size() && !jdoc) {
                const size_t nl = raw_output_utf8.find('\n', pos);
                const std::string_view line = (nl == std::string_view::npos)
                    ? raw_output_utf8.substr(pos)
                    : raw_output_utf8.substr(pos, nl - pos);
                const std::string tline = trim_utf8(std::string(line));
                if (!tline.empty() && tline.front() == '{' && tline.back() == '}') {
                    jdoc = try_parse_json(tline);
                }
                if (nl == std::string_view::npos) break;
                pos = nl + 1;
            }
        }
        if (!jdoc) {
            const size_t first_brace = raw_output_utf8.find('{');
            const size_t last_brace = raw_output_utf8.rfind('}');
            if (first_brace != std::string_view::npos &&
                last_brace != std::string_view::npos && last_brace > first_brace) {
                jdoc = try_parse_json(raw_output_utf8.substr(first_brace, last_brace - first_brace + 1));
            }
        }
    }

    if (jdoc) {
        yyjson_val* root = yyjson_doc_get_root(jdoc);
        if (yyjson_is_obj(root)) {
            out.parsed_json = true;
            out.status = read_str_field(root, "status");
            out.top_error = trim_utf8(read_str_field(root, "error"));
            if (yyjson_val* rv = yyjson_obj_get(root, "restored"); rv && yyjson_is_num(rv)) {
                out.restored = yyjson_get_uint(rv);
            }
            if (yyjson_val* pv = yyjson_obj_get(root, "pending"); pv && yyjson_is_num(pv)) {
                out.pending = yyjson_get_uint(pv);
            }
            if (yyjson_val* issues = yyjson_obj_get(root, "issues"); yyjson_is_arr(issues)) {
                size_t idx = 0, max = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach(issues, idx, max, item) {
                    if (!yyjson_is_obj(item)) continue;
                    MigrationDiagnosticIssue iss;
                    iss.severity = read_str_field(item, "severity");
                    iss.message = trim_utf8(read_str_field(item, "message"));
                    iss.handler = trim_utf8(read_str_field(item, "handler"));
                    if (yyjson_val* ov = yyjson_obj_get(item, "offset"); ov && yyjson_is_num(ov)) {
                        iss.offset = static_cast<uint32_t>(yyjson_get_uint(ov));
                        iss.has_offset = true;
                    }
                    if (iss.message.empty() && iss.handler.empty()) continue;

                    std::string prefix;
                    if (iss.severity == "error") prefix = "[错误] ";
                    else if (iss.severity == "repair") prefix = "[待修复] ";
                    else if (iss.severity == "warning") prefix = "[警告] ";
                    else if (!iss.severity.empty()) prefix = "[" + iss.severity + "] ";

                    std::string line = prefix;
                    const bool msg_has_handler = !iss.handler.empty() &&
                        iss.message.find(iss.handler) != std::string::npos;
                    if (!iss.handler.empty() && !msg_has_handler) {
                        line += iss.handler;
                        if (iss.has_offset) line += " (+" + std::to_string(iss.offset) + ")";
                        if (!iss.message.empty()) line += "：";
                    }
                    line += iss.message;
                    iss.display_line = std::move(line);
                    out.issues.push_back(std::move(iss));
                }
            }

            if (out.status == "repair") {
                out.summary_line = "工程转换生成待修复副本";
            } else if (out.status == "converted") {
                out.summary_line = "工程转换完成";
            } else {
                out.summary_line = "工程转换未完成，原文件未改动";
            }
            std::vector<std::string> parts;
            if (!out.status.empty()) parts.push_back("状态：" + out.status);
            if (out.restored > 0 || out.pending > 0) {
                parts.push_back("已还原 " + std::to_string(out.restored) + " 条");
                parts.push_back("待处理 " + std::to_string(out.pending) + " 条");
            }
            if (!out.issues.empty()) {
                parts.push_back("共 " + std::to_string(out.issues.size()) + " 项问题");
            }
            if (!parts.empty()) {
                out.summary_line += "（";
                for (size_t i = 0; i < parts.size(); ++i) {
                    if (i > 0) out.summary_line += "，";
                    out.summary_line += parts[i];
                }
                out.summary_line += "）。";
            } else {
                out.summary_line += "。";
            }
        }
        yyjson_doc_free(jdoc);
    }

    if (!out.parsed_json) {
        size_t pos = 0;
        while (pos < raw_output_utf8.size()) {
            const size_t nl = raw_output_utf8.find('\n', pos);
            const std::string_view line = (nl == std::string_view::npos)
                ? raw_output_utf8.substr(pos)
                : raw_output_utf8.substr(pos, nl - pos);
            const std::string t = trim_utf8(std::string(line));
            if (!t.empty()) out.plain_lines.push_back(t);
            if (nl == std::string_view::npos) break;
            pos = nl + 1;
        }
        if (out.plain_lines.empty()) {
            out.summary_line = "工程转换未完成，原文件未改动。";
        } else {
            out.summary_line = "工程转换未完成，原文件未改动：" + out.plain_lines.front();
        }
    }
    return out;
}

bool repair_and_save_source_statement_indices(IdeProjectDoc& doc,
                                              std::string& out_error,
                                              SaveProjectStats& out_stats) {
    if (doc.source_statement_issues.empty()) {
        out_error = "当前工程没有需要修复的语句索引。";
        return false;
    }

    auto repaired = doc;
    for (auto& handler : repaired.raw.program.handlers) {
        if (std::ranges::none_of(doc.source_statement_issues, [&](const auto& issue) {
                return issue.handlerId == handler.id;
            })) {
            continue;
        }
        if (!eobjparse::program::ReindexHandlerBlocks(handler.code)) {
            out_error = "无法恢复子程序「" + handler.name + "」的语句索引。";
            return false;
        }
        handler.code.offsets = eobjparse::program::DecodeStatementOffsets(
            {handler.code.statementOffsets.data(), handler.code.statementOffsets.size()});
    }
    const auto issues = eobjparse::sections::CheckSourceStatementIndices(repaired.raw.program);
    if (!issues.empty()) {
        out_error = issues.front().diagnostic.ToString();
        return false;
    }

    SaveProjectOptions options;
    options.upgrade_to_utf8 = false;
    options.original_backup_suffix = ".before-repair-" + doc.file_sha256.substr(0, 12) + ".bak";
    if (!save_project_to_file(repaired, doc.path_utf8, out_error, options, &out_stats))
        return false;

    repaired.source_statement_issues.clear();
    doc = std::move(repaired);
    return true;
}

} // namespace easycore_ide::core
