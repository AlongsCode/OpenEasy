#include "eobjparse/archive/loader.hpp"

#include <fstream>

#include "eobjparse/archive/reader.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/text.hpp"

namespace eobjparse::archive {

std::expected<LoadedArchive, Diagnostic> LoadArchiveBytes(
    std::span<const u8> raw, std::string_view passwordUtf8) {
    LoadedArchive out;
    if (crypto::IsProtectedSource(raw)) {
        out.wasEncrypted = true;
        const bool isModule = crypto::IsProtectedModule(raw);
        if (passwordUtf8.empty()) {
            return std::unexpected(MakeError(
                "A0012", isModule ? "该 .ec 已加密（WTLE 外壳），需要访问密码"
                                  : "该 .e 已加密（WTLE 外壳），需要访问密码"));
        }
        const std::string gbkPass = text::Utf8ToGbk(passwordUtf8);
        const std::span<const u8> pwBytes(
            reinterpret_cast<const u8*>(gbkPass.data()), gbkPass.size());

        if (isModule) {
            const auto hintRaw = crypto::ReadProtectedModuleHintRaw(raw);
            auto plain = crypto::UnlockProtectedModule(raw, pwBytes);
            bool usedUtf8Password = false;
            if (!plain && gbkPass != passwordUtf8) {
                const std::span<const u8> utf8Pw(
                    reinterpret_cast<const u8*>(passwordUtf8.data()), passwordUtf8.size());
                plain = crypto::UnlockProtectedModule(raw, utf8Pw);
                usedUtf8Password = plain.has_value();
            }
            if (!plain)
                return std::unexpected(MakeError("A0013", plain.error()));
            auto parsed = ReadArchive(*plain);
            if (!parsed)
                return std::unexpected(parsed.error());
            parsed->protectedModule = true;
            if (hintRaw) {
                text::Charset hintCs = usedUtf8Password ? text::Charset::Utf8 : text::Charset::Gbk;
                if (const auto* sys = parsed->Find(SectionKind::SystemInfo);
                    sys && sys->data.size() >= 12u) {
                    const auto csVal = static_cast<text::Charset>(
                        static_cast<u32>(sys->data[8]) |
                        (static_cast<u32>(sys->data[9]) << 8u) |
                        (static_cast<u32>(sys->data[10]) << 16u) |
                        (static_cast<u32>(sys->data[11]) << 24u));
                    if (csVal == text::Charset::Utf8 || csVal == text::Charset::Gbk ||
                        csVal == text::Charset::Big5 || csVal == text::Charset::Sjis) {
                        hintCs = csVal;
                    }
                }
                out.modulePasswordHint = text::DecodeToUtf8(*hintRaw, hintCs);
            }
            out.archive = std::move(*parsed);
            return out;
        }

        auto plain = crypto::UnlockProtectedSource(raw, pwBytes);
        if (!plain)
            return std::unexpected(MakeError("A0013", plain.error()));
        auto parsed = ReadArchive(*plain);
        if (!parsed)
            return std::unexpected(parsed.error());
        out.archive = std::move(*parsed);
        return out;
    }

    auto parsed = ReadArchive(raw);
    if (!parsed)
        return std::unexpected(parsed.error());
    out.archive = std::move(*parsed);
    return out;
}

std::expected<LoadedArchive, Diagnostic> LoadArchiveFile(
    const std::filesystem::path& path, std::string_view passwordUtf8) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        return std::unexpected(MakeError("A0008", "打不开文件"));
    const auto size = in.tellg();
    if (size <= 0)
        return std::unexpected(MakeError("A0009", "文件为空"));
    in.seekg(0, std::ios::beg);
    bytes raw(static_cast<std::size_t>(size), 0u);
    if (!in.read(reinterpret_cast<char*>(raw.mutable_data()), size))
        return std::unexpected(MakeError("A0010", "读取文件失败"));
    return LoadArchiveBytes(std::span<const u8>(raw.data(), raw.size()), passwordUtf8);
}

} // namespace eobjparse::archive
