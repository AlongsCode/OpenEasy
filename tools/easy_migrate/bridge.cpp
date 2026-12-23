#include "migration.hpp"
#include <edk/lib_package.hpp>
#include <algorithm>
#include <optional>

namespace migrate {
namespace {
using Summary = app::FneLibrarySummary;

Result validate(const Summary& info, const sec::LibraryDescriptor& ref,
                const sec::LibraryRequirement& minimum) {
    const std::string label = ref.file + " (" + ref.guid + ") ";
    if (!ids::same(ref.file, ref.guid, info.file_name, info.guid) &&
        (ids::shared_guid(info.guid) || ids::shared_guid(ref.guid) || !ids::matches(info.guid, ref.guid)))
        return std::unexpected(label + "GUID 不符，实际为 " + info.guid);
    if (info.cmd_count < 0 || info.type_count < 0 || info.const_count < 0 ||
        static_cast<u32>(info.cmd_count) < minimum.commands ||
        static_cast<u32>(info.type_count) < minimum.types ||
        static_cast<u32>(info.const_count) < minimum.constants)
        return std::unexpected(label + "未满足命令、类型或常量最低数量要求。");
    if (ref.major != 0 && (info.major_ver < static_cast<int>(ref.major) ||
        (info.major_ver == static_cast<int>(ref.major) && info.minor_ver < static_cast<int>(ref.minor))))
        return std::unexpected(label + "已安装版本过低。");
    return {};
}
} // namespace

Result read_environment(const Project& project, const fs::path& dir, bool legacy,
                        Environment& env, Report& report, app::EdkFneHost* live) {
    std::error_code ec;
    auto home = fs::canonical(dir, ec);
    if (ec || !fs::is_directory(home, ec))
        return std::unexpected("找不到指定的支持库目录：" + utf8(dir));
    const auto& p = project.program;
    if (p.libraries.size() > 0x1ffeu)
        return std::unexpected("工程依赖的库数量超出类型编号范围。");
    auto refs = p.libraries;
    std::vector<sec::LibraryRequirement> minimum = p.libraryRequirements;
    if (!legacy) {
        refs[0] = {};
        refs[0].file = "ert";
        refs[0].guid = edk::abi::kErtLibraryGuid;
        refs[0].major = 1;
        minimum[0] = {};
        // Older console programs and DLLs can call Windows commands without owning a form.
        const bool win = core::project_ui_kind(project.systemInfo.target) == edk::runtime::UiKind::Win32 ||
                         !project.resource.forms.empty();
        const bool hasWin = std::ranges::any_of(refs, [](const auto& d) {
            return ids::matches(d.guid, edk::abi::kWin32LibraryGuid);
        });
        if (win && !hasWin) {
            auto& win32 = refs.emplace_back();
            win32.file = "win32";
            win32.guid = edk::abi::kWin32LibraryGuid;
            minimum.emplace_back();
        }
    }
    app::EdkFneHost isolated;
    auto& host = live ? *live : isolated;
    std::string err;
    const std::string core_file = legacy ? "krnln.fne" : "ert.fne";
    const auto core_found = edk::pkg::find_fne_in_root(home, core_file, "win32");
    const auto path = core_found.empty() ? fs::path{} : fs::canonical(core_found, ec);
    if (core_found.empty() || ec || !path_is_within(home, path) || !ids::equal(core_file, utf8(path.filename())))
        return std::unexpected("指定目录缺少可用的 x86 核心库：" + utf8(home / core_file));
    if (!host.load_core_library(utf8(path), err))
        return std::unexpected("无法通过 x86 宿主加载 " + utf8(path) + "：" + err);
    for (size_t index = 0; index < refs.size(); ++index) {
        const auto& ref = refs[index];
        const auto slot = static_cast<u16>(index);
        const Summary* meta = &host.core();
        if (slot != 0) {
            // Never follow directory components from an archive. Only select from the trusted root.
            const auto file = ids::stem(ref.file);
            if (file.empty() || file.find_first_of(":*?\"<>|") != std::string_view::npos ||
                file.find('\0') != std::string_view::npos)
                return std::unexpected("支持库文件名无效：" + ref.file);
            // Win32 is appended. Existing extension slots, descriptors and minimum
            // requirements are already valid without opening any extension FNE.
            if (legacy || !ids::matches(ref.guid, edk::abi::kWin32LibraryGuid)) {
                env.libraries.push_back(ref);
                env.requirements.push_back(minimum[index]);
                continue;
            }
            if (!ids::equal(file, "win32"))
                return std::unexpected("Win32 支持库文件名与 GUID 不匹配。");
            const auto win32_found = edk::pkg::find_fne_in_root(home, "win32.fne", "win32");
            if (win32_found.empty())
                return std::unexpected("目录中缺少可用的 x86 支持库：win32.fne");
            const auto win32_abs = fs::canonical(win32_found, ec);
            if (ec || !path_is_within(home, win32_abs))
                return std::unexpected("库文件不在指定目录内：" + ref.file);
            auto find_win32_in_scanned = [&]() -> std::optional<size_t> {
                const auto& scanned = host.scanned_libraries();
                for (size_t i = 0; i < scanned.size(); ++i) {
                    const auto& entry = scanned[i];
                    if (entry.is_com || entry.loaded_slot == 0 || !ids::equal(file, ids::stem(entry.file_name)))
                        continue;
                    std::error_code entry_ec;
                    const auto entry_abs = fs::canonical(fs::u8path(entry.path_utf8), entry_ec);
                    if (!entry_ec && entry_abs == win32_abs) return i;
                }
                return std::nullopt;
            };
            host.scan_library_directory(utf8(home));
            auto position = find_win32_in_scanned();
            if (!position.has_value()) {
                host.scan_library_directory(utf8(win32_abs.parent_path()));
                position = find_win32_in_scanned();
            }
            if (!position.has_value())
                return std::unexpected("目录中缺少可用的 x86 支持库：win32.fne");
            if (!host.load_authorized_library_slot(*position, slot, sha256(win32_abs), err))
                return std::unexpected("无法加载 " + ref.file + "：" + err);
            meta = &host.scanned_libraries()[*position];
        }
        auto* item = report.append(report.loaded);
        report.put(item, "environment", legacy ? "legacy" : "target");
        report.put(item, "slot", slot);
        report.put(item, "file", meta->file_name);
        report.put(item, "guid", meta->guid);
        report.put(item, "major", meta->major_ver);
        report.put(item, "minor", meta->minor_ver);
        report.put(item, "commands", meta->cmd_count);
        report.put(item, "types", meta->type_count);
        report.put(item, "constants", meta->const_count);
        report.put(item, "sha256", meta->sha256);
        if (auto valid = validate(*meta, ref, minimum[index]); !valid) return valid;
        if (meta->sha256.empty() || !host.populate_library_metadata(slot, env.sdk, project.Charset()))
            return std::unexpected("读取真实库元数据失败：" + ref.file);
        sec::LibraryDescriptor d{};
        d.file = std::string(ids::stem(meta->file_name));
        d.guid = meta->guid;
        d.major = meta->major_ver;
        d.minor = meta->minor_ver;
        d.name = meta->name;
        if (legacy || slot != 0) d.extra = ref.extra;
        d.wellFormed = true;
        d.raw = sec::FormatLibraryDescriptor(d);
        env.libraries.push_back(std::move(d));
        env.requirements.push_back({static_cast<u32>(meta->cmd_count),
            static_cast<u32>(meta->type_count), static_cast<u32>(meta->const_count)});
    }
    return {};
}
} // namespace migrate
