#include "packaging/pe_resources.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "easyc/util/reader.hpp"
#include "resource_ids.h"

namespace easyc::codegen {
namespace {

using Bytes = std::span<const u8>;
constexpr u16 kLanguage = 0x0804u;
constexpr u16 kRtIcon = 3u;
constexpr u16 kRtGroupIcon = 14u;
constexpr u16 kRtVersion = 16u;
constexpr u16 kRtManifest = 24u;

class Buffer {
public:
    void AppendByte(u8 v) { data_.push_back(v); }
    void AppendWord(u16 v) { data_.append(&v, sizeof(v)); }
    void AppendDword(u32 v) { data_.append(&v, sizeof(v)); }
    void Append(const Buffer& other) {
        if (!other.data_.empty())
            data_.append(other.data_.data(), other.data_.size());
    }
    void Append(edk::bytes::view view) {
        if (!view.empty())
            data_.append(view.data(), view.size());
    }
    void Append(std::span<const u8> span) {
        if (!span.empty())
            data_.append(span.data(), span.size());
    }
    void Append(const void* ptr, std::size_t len) {
        if (len > 0)
            data_.append(ptr, len);
    }
    void Align(std::size_t boundary) {
        while (data_.size() % boundary != 0)
            data_.push_back(0);
    }
    void PatchWord(std::size_t offset, u16 v) {
        std::memcpy(data_.mutable_data() + offset, &v, sizeof(v));
    }
    void PatchDword(std::size_t offset, u32 v) {
        std::memcpy(data_.mutable_data() + offset, &v, sizeof(v));
    }
    [[nodiscard]] bool Empty() const { return data_.empty(); }
    [[nodiscard]] std::size_t Size() const { return data_.size(); }
    [[nodiscard]] const edk::bytes& Bytes() const { return data_; }

private:
    edk::bytes data_;
};

struct ResourceRecord {
    u16 type = 0;
    u16 id = 0;
    Bytes data;
};

struct ParsedIcons {
    Buffer group;
    std::vector<Bytes> images;
};

edk::bytes::view View(Bytes bytes) {
    return {bytes.data(), bytes.size()};
}

edk::bytes ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>((std::numeric_limits<u32>::max)()))
        return {};
    edk::bytes bytes;
    bytes.resize(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.mutable_data()), static_cast<std::streamsize>(bytes.size())))
        return {};
    return bytes;
}

void AppendText(Buffer& buffer, std::wstring_view text) {
    for (wchar_t letter : text)
        buffer.AppendWord(static_cast<u16>(letter));
    buffer.AppendWord(0);
}

Buffer VersionBlock(std::wstring_view key, const Buffer& value, u16 length, u16 type,
                    const Buffer& children = {}) {
    Buffer block;
    block.AppendWord(0);
    block.AppendWord(length);
    block.AppendWord(type);
    AppendText(block, key);
    block.Align(4);
    block.Append(value);
    block.Align(4);
    block.Append(children);
    block.PatchWord(0, static_cast<u16>(block.Size()));
    return block;
}

bool ParseIconBundle(Bytes ico, ParsedIcons& out) {
    if (ico.size() < 6 || ReadU16At(View(ico), 0) != 0 || ReadU16At(View(ico), 2) != 1)
        return false;
    const u16 count = ReadU16At(View(ico), 4);
    if (count == 0 || count > (ico.size() - 6) / 16)
        return false;
    out.group.Append(ico.first(6));
    out.images.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const auto entry = ico.subspan(6 + i * 16, 16);
        const auto size = ReadU32At(View(entry), 8);
        const auto offset = ReadU32At(View(entry), 12);
        if (size == 0 || offset > ico.size() || size > ico.size() - offset)
            return false;
        const auto image = ico.subspan(offset, size);
        const u32 headerSize = image.size() >= 4 ? ReadU32At(View(image), 0) : 0;
        // 原版从 DIB 头取色平面和位深，PNG 图标则沿用 ICO 目录。
        const bool dib = headerSize >= 40 && headerSize <= image.size();
        out.group.Append(entry.first(4));
        out.group.Append(dib ? image.subspan(12, 4) : entry.subspan(4, 4));
        out.group.AppendDword(size);
        out.group.AppendWord(static_cast<u16>(i + 1));
        out.images.push_back(image);
    }
    return true;
}

// ---- Win32 PE 资源更新平台薄层（隔离全部 Win32 API 依赖） ----
namespace platform_pe {

Bytes LoadDefaultResource(int id) {
#if defined(_WIN32)
    const HRSRC resource = ::FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (!resource)
        return {};
    const auto data = static_cast<const u8*>(::LockResource(::LoadResource(nullptr, resource)));
    return data ? Bytes(data, ::SizeofResource(nullptr, resource)) : Bytes{};
#else
    (void)id;
    return {};
#endif
}

std::wstring LoadDefaultText(int id) {
#if defined(_WIN32)
    const wchar_t* text = nullptr;
    const int length = ::LoadStringW(nullptr, id, reinterpret_cast<LPWSTR>(&text), 0);
    return length > 0 ? std::wstring(text, static_cast<std::size_t>(length)) : std::wstring{};
#else
    (void)id;
    return {};
#endif
}

std::expected<void, Diagnostic> WriteAndCommitImageWithResources(
    const std::filesystem::path& output,
    Bytes image,
    const std::vector<ResourceRecord>& records,
    const wchar_t* tempPrefix,
    bool useWriteFailureCode) {
    const auto fail = [](std::string message) {
        return std::unexpected(MakeError("E0012", std::move(message)));
    };
    const auto ioFail = [&](std::string fallbackMsg) {
        return useWriteFailureCode
            ? std::unexpected(MakeError("10018", "写出编译后的文件失败"))
            : fail(std::move(fallbackMsg));
    };
#if !defined(_WIN32)
    (void)output;
    (void)image;
    (void)records;
    (void)tempPrefix;
    (void)ioFail;
    return fail("当前宿主平台暂不支持更新 Win32 PE 资源");
#else
    std::error_code error;
    const auto absolute = std::filesystem::absolute(output, error);
    wchar_t temporary[MAX_PATH]{};
    if (error || !::GetTempFileNameW(absolute.parent_path().c_str(), tempPrefix, 0, temporary))
        return ioFail("无法创建临时文件");
    struct RemoveTemporary {
        const wchar_t* path;
        ~RemoveTemporary() { ::DeleteFileW(path); }
    } cleanup{temporary};

    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    file.close();
    if (!file)
        return ioFail("写入 PE 失败");

    const HANDLE update = ::BeginUpdateResourceW(temporary, FALSE);
    if (!update)
        return fail("无法打开 PE 资源");

    bool ok = true;
    for (const auto& rec : records) {
        if (!::UpdateResourceW(update, MAKEINTRESOURCEW(rec.type), MAKEINTRESOURCEW(rec.id),
                               static_cast<WORD>(kLanguage),
                               const_cast<u8*>(rec.data.data()),
                               static_cast<DWORD>(rec.data.size()))) {
            ok = false;
            break;
        }
    }
    if (!::EndUpdateResourceW(update, !ok) || !ok)
        return fail("写入 PE 资源失败");

    // 使用同目录临时文件，资源全部写完后才发布，且不覆盖已有产物。
    if (!::MoveFileW(temporary, absolute.c_str()))
        return ioFail("无法发布 EXE");
    return {};
#endif
}

}  // namespace platform_pe

Buffer MakeVersion(const eobjparse::sections::UserInfo& user) {
    const std::wstring defaultName = platform_pe::LoadDefaultText(ID_DEFAULT_PROGRAM_NAME);
    const std::wstring defaultCopyright = platform_pe::LoadDefaultText(ID_DEFAULT_COPYRIGHT);
    const std::wstring defaultComments = platform_pe::LoadDefaultText(ID_DEFAULT_COMMENTS);
    if (defaultName.empty() || defaultCopyright.empty() || defaultComments.empty())
        return {};
    const std::wstring version = std::to_wstring(user.major) + L"." + std::to_wstring(user.minor) +
                                 L"." + std::to_wstring(user.build) + L"." + std::to_wstring(user.revision);
    const auto programName = text::Utf8ToWide(user.programName);
    auto description = text::Utf8ToWide(user.programDescription);
    std::wstring comments;
    constexpr std::wstring_view separator = L"\r\n@备注:\r\n";
    if (const auto split = description.find(separator); split != std::wstring::npos) {
        comments = description.substr(split + separator.size());
        description.resize(split);
    }
    const auto author = text::Utf8ToWide(user.author);
    auto copyright = text::Utf8ToWide(user.copyright);
    if (copyright.empty())
        copyright = author.empty() ? defaultCopyright : author + L" 版权所有";
    const std::array<std::pair<std::wstring_view, std::wstring>, 7> strings{{
        {L"FileVersion", version},
        {L"FileDescription", description.empty() ? (programName.empty() ? defaultName : programName) : description},
        {L"ProductName", programName.empty() ? defaultName : programName},
        {L"ProductVersion", version},
        {L"CompanyName", author},
        {L"LegalCopyright", copyright},
        {L"Comments", comments.empty() ? defaultComments : comments},
    }};
    Buffer entries;
    for (const auto& [key, value] : strings) {
        if (value.empty())
            continue;
        if (value.size() > 32700 || entries.Size() + value.size() * 2 > 64500)
            return {};
        Buffer encoded;
        AppendText(encoded, value);
        entries.Append(VersionBlock(key, encoded, static_cast<u16>(value.size() + 1), 1));
    }
    Buffer children = VersionBlock(L"StringFileInfo", {}, 0, 0, VersionBlock(L"080404B0", {}, 0, 0, entries));
    Buffer translation;
    translation.AppendWord(kLanguage);
    translation.AppendWord(1200);
    children.Append(VersionBlock(L"VarFileInfo", {}, 0, 0, VersionBlock(L"Translation", translation, 4, 0)));
    Buffer fixed;
    const u32 high = (user.major << 16) | user.minor;
    const u32 low = (user.build << 16) | user.revision;
    for (u32 value : {0xfeef04bdu, 0u, high, low, high, low, 0u, 0u, 4u, 1u, 0u, 0u, 0u})
        fixed.AppendDword(value);
    return VersionBlock(L"VS_VERSION_INFO", fixed, 52, 0, children);
}

}  // namespace

std::expected<void, Diagnostic> WriteWindowsExecutable(
    const std::filesystem::path& output, const edk::bytes& image,
    const edk::bytes& projectIcon, const eobjparse::sections::UserInfo* user,
    const std::filesystem::path& icon, const std::filesystem::path& manifest, bool omitManifest) {
    const auto fail = [](std::string message) { return std::unexpected(MakeError("E0012", std::move(message))); };
    const auto iconFile = icon.empty() ? edk::bytes{} : ReadFileBytes(icon);
    const auto manifestFile = manifest.empty() ? edk::bytes{} : ReadFileBytes(manifest);
    const auto ico = icon.empty() && projectIcon.empty() ? platform_pe::LoadDefaultResource(ID_DEFAULT_ICON) :
                     icon.empty() ? Bytes(projectIcon.data(), projectIcon.size()) :
                                    Bytes(iconFile.data(), iconFile.size());
    const auto xml = manifest.empty() ? platform_pe::LoadDefaultResource(ID_DEFAULT_MANIFEST) :
                                        Bytes(manifestFile.data(), manifestFile.size());
    if (ico.empty() || (!omitManifest && xml.empty()))
        return fail("无法读取编译图标或清单");

    ParsedIcons parsedIcons;
    if (!ParseIconBundle(ico, parsedIcons))
        return fail("图标数据格式无效");

    eobjparse::sections::UserInfo defaults;
    if (!user) {
        const auto numbers = View(platform_pe::LoadDefaultResource(ID_DEFAULT_VERSION));
        if (numbers.size() != 16)
            return fail("无法读取默认版本号");
        defaults.major = ReadU32At(numbers, 0);
        defaults.minor = ReadU32At(numbers, 4);
        defaults.build = ReadU32At(numbers, 8);
        defaults.revision = ReadU32At(numbers, 12);
        user = &defaults;
    }
    Buffer version;
    if (user->writeVersionInApp) {
        if (user->major > 65535 || user->minor > 65535 || user->build > 65535 || user->revision > 65535)
            return fail("版本号超出 16 位范围");
        version = MakeVersion(*user);
        if (version.Empty())
            return fail("无法生成版本资源");
    }

    std::vector<ResourceRecord> records;
    records.reserve(parsedIcons.images.size() + 3u);
    for (std::size_t i = 0; i < parsedIcons.images.size(); ++i)
        records.push_back({kRtIcon, static_cast<u16>(i + 1u), parsedIcons.images[i]});
    records.push_back({kRtGroupIcon, 129u, {parsedIcons.group.Bytes().data(), parsedIcons.group.Size()}});
    if (!omitManifest)
        records.push_back({kRtManifest, 1u, xml});
    if (!version.Empty())
        records.push_back({kRtVersion, 1u, {version.Bytes().data(), version.Size()}});

    return platform_pe::WriteAndCommitImageWithResources(
        output, {image.data(), image.size()}, records, L"etc", /*useWriteFailureCode=*/true);
}

std::expected<void, Diagnostic> PublishNativeImage(const std::filesystem::path& output, Bytes image,
                                                   const eobjparse::sections::UserInfo& user) {
    const auto fail = [](std::string message) { return std::unexpected(MakeError("E0012", std::move(message))); };
    if (std::max({user.major, user.minor, user.build, user.revision}) > 65535)
        return fail("版本号超出 16 位范围");
    const auto version = MakeVersion(user);
    if (version.Empty())
        return fail("无法生成版本资源");
    std::vector<ResourceRecord> records;
    records.push_back({kRtVersion, 1u, {version.Bytes().data(), version.Size()}});
    return platform_pe::WriteAndCommitImageWithResources(
        output, image, records, L"ecl", /*useWriteFailureCode=*/false);
}

}  // namespace easyc::codegen
