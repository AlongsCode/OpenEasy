#include "eobjparse/sections/initial_modules.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<InitialModules, Diagnostic> ReadInitialModules(
    std::span<const u8> data, text::Charset charset) {
    InitialModules out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    if (!r.Count(count) || count > r.Remaining() / 4u)
        return std::unexpected(MakeError("I0001", "初始模块段：模块名条数不合法"));

    out.names.resize(count);
    for (auto& name : out.names) {
        if (!r.Text(name, charset))
            return std::unexpected(MakeError("I0001", "初始模块段：模块名读失败"));
    }

    if (!r.Blob(out.rawHandlerIds))
        return std::unexpected(MakeError("I0001", "初始模块段：初始化子程序 ID 表读失败"));

    if (out.rawHandlerIds.size() % 4u == 0) {
        const std::span<const u8> sv(out.rawHandlerIds.data(), out.rawHandlerIds.size());
        out.handlerIds.reserve(sv.size() / 4u);
        for (std::size_t i = 0; i + 4u <= sv.size(); i += 4u)
            out.handlerIds.push_back(ReadU32At(sv, i));
    }

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<InitialModules, Diagnostic> ReadInitialModules(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::InitialModule);
    if (!sec)
        return InitialModules{};
    return ReadInitialModules(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteInitialModules(const InitialModules& modules, text::Charset charset) {
    ByteWriter w;
    w.StringArray(modules.names, charset);
    if (!modules.handlerIds.empty() || modules.rawHandlerIds.empty()) {
        ByteWriter ids;
        for (const u32 id : modules.handlerIds)
            ids.U32(id);
        w.Blob(ids.buffer);
    } else {
        w.Blob(modules.rawHandlerIds);
    }
    if (!modules.extraTrailing.empty())
        w.Raw(modules.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
