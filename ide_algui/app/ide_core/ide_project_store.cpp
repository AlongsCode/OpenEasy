#include "ide_project_store_internal.hpp"

#include "../platform/ec_platform_cpp.h"
#include "edk/ids.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <random>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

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
    const size_t exp_u = store_detail::total_form_units(expected);
    const size_t got_u = store_detail::total_form_units(got);
    const size_t exp_m = store_detail::total_form_menus(expected);
    const size_t got_m = store_detail::total_form_menus(got);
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

namespace store_detail {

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

} // namespace store_detail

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
    return store_detail::write_bytes_atomic(path, reinterpret_cast<const uint8_t*>(text.data()), text.size(), error);
}

std::string fs_path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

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
    if (doc.source_statement_issues.empty() && !store_detail::upgrade_designer_forms(doc.raw, out_error)) return false;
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
    return store_detail::write_bytes_atomic(utf8_to_fs_path(out_path_utf8),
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
        out_stats->units = store_detail::total_form_units(doc.raw);
        out_stats->menus = store_detail::total_form_menus(doc.raw);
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

} // namespace easycore_ide::core
