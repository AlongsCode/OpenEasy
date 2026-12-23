#include "eobjparse/sections/edit_filter.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<EditFilter, Diagnostic> ReadEditFilter(
    std::span<const u8> data, text::Charset charset) {
    EditFilter out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    if (!r.U32(count) || count > 4096u)
        return std::unexpected(MakeError("F0001", "程序树分组段：分组数量不合法"));

    out.groups.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        FolderGroup g;
        u32 memberBytes = 0;
        if (!r.U32(g.flags0) || !r.U32(g.index) || !r.U32(g.parentIndex) ||
            !r.Text(g.name, charset) || !r.U32(memberBytes) ||
            memberBytes % 4u != 0 || memberBytes > r.Remaining()) {
            return std::unexpected(MakeError(
                "F0002", "程序树分组段：第 " + std::to_string(i + 1) + " 组记录读失败"));
        }
        const u32 memberCount = memberBytes / 4u;
        g.memberIds.resize(memberCount);
        for (auto& mid : g.memberIds) {
            if (!r.U32(mid))
                return std::unexpected(MakeError("F0002", "程序树分组段：成员 ID 越界"));
        }
        out.groups.push_back(std::move(g));
    }

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<EditFilter, Diagnostic> ReadEditFilter(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::EditFilter);
    if (!sec)
        return EditFilter{};
    return ReadEditFilter(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteEditFilter(const EditFilter& filter, text::Charset charset) {
    ByteWriter w;
    w.U32(static_cast<u32>(filter.groups.size()));
    for (const auto& g : filter.groups) {
        w.U32(g.flags0);
        w.U32(g.index);
        w.U32(g.parentIndex);
        w.Text(g.name, charset);
        ByteWriter members;
        for (const u32 mid : g.memberIds)
            members.U32(mid);
        w.Blob(members.buffer);
    }
    if (!filter.extraTrailing.empty())
        w.Raw(filter.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
