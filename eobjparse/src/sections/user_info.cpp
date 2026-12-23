#include "eobjparse/sections/user_info.hpp"

#include <algorithm>
#include <cstring>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<UserInfo, Diagnostic> ReadUserInfo(std::span<const u8> data,
                                                 text::Charset charset) {
    ByteReader r(data);
    UserInfo info;
    if (!r.Text(info.programName, charset) || !r.Text(info.programDescription, charset) ||
        !r.Text(info.author, charset) || !r.Text(info.postalCode, charset) ||
        !r.Text(info.address, charset) || !r.Text(info.phone, charset) ||
        !r.Text(info.fax, charset) || !r.Text(info.email, charset) ||
        !r.Text(info.homepage, charset) || !r.Text(info.copyright, charset)) {
        return std::unexpected(MakeError("U0002", "用户信息段：十个字符串读取失败"));
    }

    if (r.Remaining() < kUserInfoFixedTailBytes) {
        return std::unexpected(MakeError("U0003", "用户信息段：尾部定长区截断"));
    }

    if (!r.U32(info.major) || !r.U32(info.minor) || !r.U32(info.build) ||
        !r.U32(info.revision) || !r.U32(info.omitVersion) ||
        !r.Bytes(info.rawCompilerPlugin.data(), info.rawCompilerPlugin.size()) ||
        !r.U32(info.exportPublicClassMethodsRaw) || !r.U32(info.reservedTail)) {
        return std::unexpected(MakeError("U0003", "用户信息段：版本号与标志读取失败"));
    }

    info.writeVersionInApp = (info.omitVersion == 0);
    info.useRawCompilerPlugin = true;
    const auto nulIt = std::find(info.rawCompilerPlugin.begin(), info.rawCompilerPlugin.end(), 0u);
    const std::size_t pluginLen = static_cast<std::size_t>(nulIt - info.rawCompilerPlugin.begin());
    info.compilerPlugin = text::DecodeToUtf8(
        std::string_view(reinterpret_cast<const char*>(info.rawCompilerPlugin.data()), pluginLen),
        charset);
    info.exportPublicClassMethods = (info.exportPublicClassMethodsRaw != 0);

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        info.extraTrailing.assign(rest.data(), rest.size());
    }
    return info;
}

std::expected<UserInfo, Diagnostic> ReadUserInfo(const archive::Archive& archive,
                                                 text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::UserInfo);
    if (!sec)
        return std::unexpected(MakeError("U0001", "归档里没有用户信息段"));
    return ReadUserInfo(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteUserInfo(const UserInfo& info, text::Charset charset, bool stripAuthorForModule) {
    ByteWriter w;
    w.Text(info.programName, charset);
    w.Text(info.programDescription, charset);
    if (stripAuthorForModule) {
        for (int i = 0; i < 8; ++i)
            w.Text({}, charset);
    } else {
        w.Text(info.author, charset);
        w.Text(info.postalCode, charset);
        w.Text(info.address, charset);
        w.Text(info.phone, charset);
        w.Text(info.fax, charset);
        w.Text(info.email, charset);
        w.Text(info.homepage, charset);
        w.Text(info.copyright, charset);
    }

    w.U32(info.major);
    w.U32(info.minor);
    w.U32(info.build);
    w.U32(info.revision);
    const u32 omitVal = info.writeVersionInApp ? 0u : (info.omitVersion != 0 ? info.omitVersion : 1u);
    w.U32(omitVal);

    std::array<u8, kUserInfoCompilerPluginBytes> pluginBytes{};
    if (info.useRawCompilerPlugin) {
        // 检查 compilerPlugin 是否仍与原始前缀匹配；若调用方修改了 compilerPlugin，则重新编码。
        const auto nulIt = std::find(info.rawCompilerPlugin.begin(), info.rawCompilerPlugin.end(), 0u);
        const std::size_t rawLen = static_cast<std::size_t>(nulIt - info.rawCompilerPlugin.begin());
        const std::string decodedRaw = text::DecodeToUtf8(
            std::string_view(reinterpret_cast<const char*>(info.rawCompilerPlugin.data()), rawLen),
            charset);
        if (decodedRaw == info.compilerPlugin) {
            pluginBytes = info.rawCompilerPlugin;
        } else {
            const std::string encoded = text::EncodeFromUtf8(info.compilerPlugin, charset);
            const std::size_t copyLen = std::min(encoded.size(), pluginBytes.size());
            std::memcpy(pluginBytes.data(), encoded.data(), copyLen);
        }
    } else {
        const std::string encoded = text::EncodeFromUtf8(info.compilerPlugin, charset);
        const std::size_t copyLen = std::min(encoded.size(), pluginBytes.size());
        std::memcpy(pluginBytes.data(), encoded.data(), copyLen);
    }
    w.Raw(pluginBytes.data(), pluginBytes.size());

    const u32 exportVal = info.exportPublicClassMethods
        ? (info.exportPublicClassMethodsRaw != 0 ? info.exportPublicClassMethodsRaw : 1u)
        : 0u;
    w.U32(exportVal);
    w.U32(info.reservedTail);
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
