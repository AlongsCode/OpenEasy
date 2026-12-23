#include <eobjparse/library_identity.hpp>
#include "easyc/project/support_library.hpp"
#include "easyc/project/core_identity.hpp"
#include <edk/ert_compat.hpp>
#include <edk/lib_package.hpp>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

#include "easyc/util/text.hpp"
#include "easyc/util/library_text.hpp"

namespace easyc::project
{

    namespace
    {

        // UTF-8 → 文件系统原生路径（Windows 上必须走宽字符，否则中文工程目录会错）。
        std::filesystem::path NativePath(const std::string &utf8)
        {
#if defined(_WIN32)
            return std::filesystem::path(easyc::text::Utf8ToWide(utf8));
#else
            return std::filesystem::path(utf8);
#endif
        }

        char LowerAscii(char value)
        {
            return (value >= 'A' && value <= 'Z') ? static_cast<char>(value - 'A' + 'a') : value;
        }

        bool EqualsNoCase(std::string_view left, std::string_view right)
        {
            if (left.size() != right.size())
                return false;
            for (std::size_t index = 0; index < left.size(); ++index)
                if (LowerAscii(left[index]) != LowerAscii(right[index]))
                    return false;
            return true;
        }

        bool EndsWithNoCase(std::string_view text, std::string_view suffix)
        {
            return text.size() >= suffix.size() &&
                   EqualsNoCase(text.substr(text.size() - suffix.size()), suffix);
        }

        // 最后一个目录分隔符之后的部分（原版 ECodeLibraryFileName）。
        std::string FileNameOf(std::string_view text)
        {
            const std::size_t separator = text.find_last_of("\\/");
            return std::string(separator == std::string_view::npos ? text : text.substr(separator + 1));
        }

        std::string WithoutExtension(std::string file)
        {
            const std::size_t dot = file.find_last_of('.');
            return dot == std::string::npos ? file : file.substr(0, dot);
        }

        // 目录原样拼接（原版 4602E0 不补分隔符），这里只保证非空目录以分隔符结尾。
        std::string DirectoryPrefix(std::string_view directory)
        {
            if (directory.empty())
                return {};
            std::string prefix(directory);
            const char last = prefix.back();
            if (last != '\\' && last != '/')
                prefix.push_back(
#if defined(_WIN32)
                    '\\'
#else
                    '/'
#endif
                );
            return prefix;
        }

        bool IsPackageLibsDirHint(const std::string &directory)
        {
            if (directory.empty())
                return false;
            const std::filesystem::path dir = NativePath(directory).lexically_normal();
            const std::filesystem::path clean = dir.has_filename() ? dir : dir.parent_path();
            if (edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(clean.filename()), edk::pkg::kLibsDirName))
                return true;
            return edk::pkg::is_package_libs_root(clean);
        }

        bool IsRegularFile(const std::string &path)
        {
            std::error_code error;
            return std::filesystem::is_regular_file(NativePath(path), error);
        }

        bool IsCoreLibrary(const InstalledLibraryInfo &info)
        {
            return EqualsNoCase(info.guid, kCoreLibraryGuid) ||
                   EqualsNoCase(info.guid, edk::abi::kErtLibraryGuid);
        }

        std::string FormatVersion(i32 major, i32 minor)
        {
            return std::to_string(major) + "." + std::to_string(minor);
        }

        std::string CountsText(const InstalledLibraryInfo &info)
        {
            return std::to_string(info.commandCount) + "/" + std::to_string(info.dataTypeCount) + "/" +
                   std::to_string(info.constantCount);
        }

        std::string RequirementText(const program::LibraryRequirement &requirement)
        {
            return std::to_string(requirement.commands) + "/" + std::to_string(requirement.types) + "/" +
                   std::to_string(requirement.constants);
        }

        // 加载后逐项校验（原版 ECodeValidateLoadedLibrary）。
        [[nodiscard]] std::pair<SupportLibraryState, std::string> ValidateInstalled(
            const program::LibraryDescriptor &descriptor, const InstalledLibraryInfo &installed,
            const InstalledLibraryInfo *core)
        {
            if (!edk::abi::is_supported_lib_format_ver(installed.formatVersion) || !installed.notifyPresent ||
                installed.major <= 0 || installed.guid.empty() || installed.name.empty())
            {
                return {SupportLibraryState::HeaderInvalid,
                        "库头无效（格式号 " + std::to_string(installed.formatVersion) +
                            "，需要 " + std::to_string(edk::abi::legacy_lib_format_ver) + " 或 " +
                            std::to_string(edk::abi::lib_format_ver) + "；或通知函数/版本/GUID/名字不完整）"};
            }
            if (IsCoreDescriptor(descriptor) || IsCoreLibrary(installed))
            {
                auto issue = CheckCoreIdentity(descriptor, installed.guid, installed.major, installed.minor);
                if (!issue.empty())
                    return {IsErt(descriptor) && EqualsNoCase(installed.guid, edk::abi::kErtLibraryGuid)
                                ? SupportLibraryState::CoreVersionInvalid : SupportLibraryState::GuidMismatch,
                            std::move(issue)};
            }
            else if (!descriptor.guid.empty() && !eobjparse::library_identity::same(
                    descriptor.file, descriptor.guid, installed.path.empty() ? descriptor.file : installed.path, installed.guid))
            {
                return {SupportLibraryState::GuidMismatch,
                        "GUID 不一致（工程记录 " + descriptor.guid + "，已安装 " + installed.guid + "）"};
            }
            if (!text::IsSupportedLibraryLanguage(installed.language))
            {
                return {SupportLibraryState::LanguageInvalid,
                        "库语言不受支持（" + std::to_string(installed.language) + "）"};
            }
            if (installed.commandCount < 0 || installed.dataTypeCount < 0 || installed.constantCount < 0)
            {
                return {SupportLibraryState::HeaderInvalid, "库容量字段非法（" + CountsText(installed) + "）"};
            }
            if (edk::abi::HasFlag(installed.state, edk::abi::LibState::NoEditInfo))
            {
                return {SupportLibraryState::SystemInvalid,
                        "库状态不允许当前系统（state=0x" + std::to_string(installed.state) + "）"};
            }
            if (CompareLibraryVersion(edk::abi::kOpenEasySystemMajorVer, edk::abi::kOpenEasySystemMinorVer,
                                      installed.requiredSystemMajor,
                                      installed.requiredSystemMinor) == VersionCompare::Less)
            {
                return {SupportLibraryState::SystemInvalid,
                        "库要求易语言系统 " +
                            FormatVersion(installed.requiredSystemMajor, installed.requiredSystemMinor) +
                            " 以上（按 " +
                            FormatVersion(edk::abi::kOpenEasySystemMajorVer, edk::abi::kOpenEasySystemMinorVer) +
                            " 检查）"};
            }
            if (!IsCoreLibrary(installed))
            {
                if (core == nullptr)
                {
                    return {SupportLibraryState::CoreVersionInvalid,
                            "库要求系统核心支持库 " +
                                FormatVersion(installed.requiredCoreMajor, installed.requiredCoreMinor) +
                                "，但没有加载到核心库"};
                }
                if (EqualsNoCase(core->guid, edk::abi::kErtLibraryGuid) &&
                    edk::runtime::ert_compatible_extension(installed.guid, installed.major, installed.minor,
                                            installed.requiredCoreMajor, installed.requiredCoreMinor))
                    return {SupportLibraryState::Loaded, {}};
                if (CompareLibraryVersion(core->major, core->minor, installed.requiredCoreMajor,
                                          installed.requiredCoreMinor) == VersionCompare::Less)
                {
                    return {SupportLibraryState::CoreVersionInvalid,
                            "库要求系统核心支持库 " +
                                FormatVersion(installed.requiredCoreMajor, installed.requiredCoreMinor) +
                                " 以上，已安装 " + FormatVersion(core->major, core->minor)};
                }
            }
            return {SupportLibraryState::Loaded, std::string()};
        }

    } // namespace

    VersionCompare CompareLibraryVersion(i32 actualMajor, i32 actualMinor, i32 requiredMajor,
                                         i32 requiredMinor)
    {
        if (actualMajor == requiredMajor && actualMinor == requiredMinor)
            return VersionCompare::Equal;
        if (actualMajor > requiredMajor || (actualMajor == requiredMajor && actualMinor > requiredMinor))
            return VersionCompare::Greater;
        return VersionCompare::Less;
    }

    std::string_view SupportLibraryStateName(SupportLibraryState state)
    {
        switch (state)
        {
        case SupportLibraryState::NotProbed:
            return "未加载";
        case SupportLibraryState::Loaded:
            return "已加载";
        case SupportLibraryState::DescriptorInvalid:
            return "描述符无效";
        case SupportLibraryState::FileMissing:
            return "文件缺失";
        case SupportLibraryState::LoadFailed:
            return "加载失败";
        case SupportLibraryState::HeaderInvalid:
            return "库头无效";
        case SupportLibraryState::GuidMismatch:
            return "GUID 不一致";
        case SupportLibraryState::LanguageInvalid:
            return "语言不受支持";
        case SupportLibraryState::SystemInvalid:
            return "系统版本不兼容";
        case SupportLibraryState::CoreVersionInvalid:
            return "核心库版本不兼容";
        case SupportLibraryState::TooOld:
            return "版本过旧";
        case SupportLibraryState::UnsupportedFormat:
            return "暂不检查";
        }
        return "未知";
    }

    std::size_t SupportLibraryReport::Loaded() const
    {
        return static_cast<std::size_t>(std::count_if(
            libraries.begin(), libraries.end(), [](const SupportLibraryStatus &status)
            { return status.state == SupportLibraryState::Loaded; }));
    }

    std::size_t SupportLibraryReport::MissingFiles() const
    {
        return static_cast<std::size_t>(std::count_if(
            libraries.begin(), libraries.end(), [](const SupportLibraryStatus &status)
            { return status.state == SupportLibraryState::FileMissing; }));
    }

    std::size_t SupportLibraryReport::Failed() const
    {
        return static_cast<std::size_t>(std::count_if(
            libraries.begin(), libraries.end(), [](const SupportLibraryStatus &status)
            { return status.state != SupportLibraryState::Loaded &&
                     status.state != SupportLibraryState::FileMissing &&
                     status.state != SupportLibraryState::NotProbed; }));
    }

    std::vector<std::size_t> SupportLibraryReport::Problems() const
    {
        std::vector<std::size_t> result;
        for (std::size_t index = 0; index < libraries.size(); ++index)
            if (libraries[index].state != SupportLibraryState::Loaded)
                result.push_back(index);
        return result;
    }

    std::string SupportLibraryFileName(const program::LibraryDescriptor &descriptor)
    {
        std::string file = FileNameOf(descriptor.file);
        if (file.empty())
            return {};
        if (!SupportLibraryUsesComWrapper(descriptor) && file.front() != '@')
            file = WithoutExtension(file);
        return file;
    }

    bool SupportLibraryUsesComWrapper(const program::LibraryDescriptor &descriptor)
    {
        const std::string file = FileNameOf(descriptor.file);
        return EndsWithNoCase(file, ".npk") || EndsWithNoCase(file, ".opk");
    }

    std::vector<std::string> SupportLibraryCandidates(const program::LibraryDescriptor &descriptor,
                                                      const std::string &libraryDirectory,
                                                      const std::string &projectDirectory)
    {
        std::vector<std::string> candidates;
        if (SupportLibraryUsesComWrapper(descriptor))
            return candidates;
        if (IsCoreDescriptor(descriptor)) {
            if (IsErt(descriptor) && !libraryDirectory.empty() &&
                EqualsNoCase(SupportLibraryFileName(descriptor), "ert")) {
                if (IsPackageLibsDirHint(libraryDirectory)) {
                    const auto canonical =
                        NativePath(libraryDirectory) / "ert" / "native" / "win32" / "ert.fne";
                    candidates.push_back(edk::pkg::path_to_utf8(canonical.lexically_normal()));
                }
                candidates.push_back(DirectoryPrefix(libraryDirectory) + "ert.fne");
            }
            return candidates;
        }
        const std::string file = SupportLibraryFileName(descriptor);
        if (file.empty())
            return candidates;
        if (!libraryDirectory.empty() && IsPackageLibsDirHint(libraryDirectory)) {
            const auto pkgNative =
                NativePath(libraryDirectory) / NativePath(file) / "native" / "win32";
            candidates.push_back(edk::pkg::path_to_utf8((pkgNative / NativePath(file + ".fnl")).lexically_normal()));
            candidates.push_back(edk::pkg::path_to_utf8((pkgNative / NativePath(file + ".fne")).lexically_normal()));
        }
        const std::string prefixes[2] = {DirectoryPrefix(libraryDirectory),
                                         DirectoryPrefix(projectDirectory)};
        for (const auto &prefix : prefixes)
        {
            if (prefix.empty())
                continue;
            candidates.push_back(prefix + file + ".fnl");
            candidates.push_back(prefix + file + ".fne");
        }
        return candidates;
    }

    std::string ValidateInstalledLibrary(const program::LibraryDescriptor &descriptor,
                                         const InstalledLibraryInfo &installed,
                                         const InstalledLibraryInfo *core)
    {
        return ValidateInstalled(descriptor, installed, core).second;
    }

    bool LibraryRequirementSatisfied(const InstalledLibraryInfo &installed,
                                     const program::LibraryRequirement &requirement,
                                     std::string &detail)
    {
        if (installed.commandCount >= static_cast<i32>(requirement.commands) &&
            installed.dataTypeCount >= static_cast<i32>(requirement.types) &&
            installed.constantCount >= static_cast<i32>(requirement.constants))
        {
            detail.clear();
            return true;
        }
        detail = "本工程需要 命令/类型/常量 = " + RequirementText(requirement) + "，已安装 " +
                 CountsText(installed);
        return false;
    }

    SupportLibraryReport InspectSupportLibraries(const program::ProgramModel &model,
                                                 const std::string &libraryDirectory,
                                                 const std::string &projectDirectory,
                                                 const SupportLibraryProbe &probe)
    {
        SupportLibraryReport report;
        report.requirementsKnown = model.libraryRequirementsValid;
        report.libraryDirectory = libraryDirectory;
        report.libraries.reserve(model.libraries.size());
        const auto runtimeError = RuntimeError(model);

        for (std::size_t index = 0; index < model.libraries.size(); ++index)
        {
            const auto &descriptor = model.libraries[index];
            SupportLibraryStatus status;
            status.index = index;
            status.fileName = SupportLibraryFileName(descriptor);
            if (model.libraryRequirementsValid && index < model.libraryRequirements.size())
                status.requirement = model.libraryRequirements[index];

            if (!runtimeError.empty()) {
                status.state = SupportLibraryState::DescriptorInvalid;
                status.detail = runtimeError;
                report.libraries.push_back(std::move(status));
                continue;
            }
            if (status.fileName.empty())
            {
                status.state = SupportLibraryState::DescriptorInvalid;
                status.detail = "库描述符里没有文件名";
                report.libraries.push_back(std::move(status));
                continue;
            }
            if (SupportLibraryUsesComWrapper(descriptor))
            {
                status.state = SupportLibraryState::UnsupportedFormat;
                status.detail = "COM/NPK 包装库（.npk/.opk）的依赖暂不检查";
                report.libraries.push_back(std::move(status));
                continue;
            }
            status.candidates =
                SupportLibraryCandidates(descriptor, libraryDirectory, projectDirectory);
            if (IsCoreDescriptor(descriptor)) {
                if (IsErt(descriptor) && !libraryDirectory.empty() &&
                    EqualsNoCase(status.fileName, "ert")) {
                    if (const auto hit = edk::pkg::find_fne_in_root(NativePath(libraryDirectory), "ert.fne", "win32");
                        !hit.empty()) {
                        status.resolvedPath = edk::pkg::path_to_utf8(hit);
                    }
                }
            } else {
                if (!libraryDirectory.empty()) {
                    if (const auto hit = edk::pkg::find_fne_in_root(NativePath(libraryDirectory), status.fileName, "win32");
                        !hit.empty()) {
                        status.resolvedPath = edk::pkg::path_to_utf8(hit);
                    }
                }
                if (status.resolvedPath.empty() && !projectDirectory.empty()) {
                    const auto proj = NativePath(projectDirectory);
                    auto hit = edk::pkg::find_fne_in_root(proj, status.fileName, "win32");
                    if (hit.empty())
                        hit = edk::pkg::find_fne_in_root(proj / "libs", status.fileName, "win32");
                    if (!hit.empty())
                        status.resolvedPath = edk::pkg::path_to_utf8(hit);
                }
            }
            if (status.resolvedPath.empty()) {
                for (const auto &candidate : status.candidates)
                {
                    if (IsRegularFile(candidate))
                    {
                        status.resolvedPath = candidate;
                        break;
                    }
                }
            }
            if (status.resolvedPath.empty())
            {
                status.state = SupportLibraryState::FileMissing;
                status.detail = "候选文件都不存在";
            }
            report.libraries.push_back(std::move(status));
        }

        const auto probeOne = [&](SupportLibraryStatus &status)
        {
            if (status.resolvedPath.empty() ||
                status.state == SupportLibraryState::DescriptorInvalid ||
                status.state == SupportLibraryState::UnsupportedFormat)
                return;
            if (!probe)
            {
                status.state = SupportLibraryState::NotProbed;
                status.detail = "没有 .fne 加载通道（需要 32 位 sdkprobe 助手）";
                return;
            }
            std::string error;
            std::optional<InstalledLibraryInfo> info = probe(status.resolvedPath, error);
            report.probed = true;
            if (!info)
            {
                status.state = SupportLibraryState::LoadFailed;
                status.detail = error.empty() ? "加载失败" : error;
                return;
            }
            status.installed = std::move(*info);
        };

        // 核心运行时固定在槽位 0。其余声明按此版本检查。
        for (auto& status : report.libraries) probeOne(status);
        const auto* core = !report.libraries.empty() && !report.libraries.front().installed.guid.empty()
            ? &report.libraries.front().installed : nullptr;

        for (std::size_t index = 0; index < report.libraries.size(); ++index)
        {
            SupportLibraryStatus &status = report.libraries[index];
            if (status.installed.guid.empty())
                continue; // 没加载成功，状态已经确定
            auto [state, detail] = ValidateInstalled(model.libraries[index], status.installed, core);
            if (state != SupportLibraryState::Loaded)
            {
                status.state = state;
                status.detail = std::move(detail);
                continue;
            }
            std::string requirementDetail;
            if (report.requirementsKnown &&
                !LibraryRequirementSatisfied(status.installed, status.requirement, requirementDetail))
            {
                status.state = SupportLibraryState::TooOld;
                status.detail = std::move(requirementDetail);
                continue;
            }
            status.state = SupportLibraryState::Loaded;
            status.detail.clear();
        }

        if (!probe)
        {
            for (const auto &status : report.libraries)
            {
                if (status.state == SupportLibraryState::NotProbed)
                {
                    report.probeError = status.detail;
                    break;
                }
            }
        }
        return report;
    }

} // namespace easyc::project
