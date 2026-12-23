#include "eobjparse/sections/aux_info3.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<AuxInfo3, Diagnostic> ReadAuxInfo3(
    std::span<const u8> data, text::Charset charset) {
    AuxInfo3 out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    if (!r.Count(count) || count > r.Remaining() / 4u)
        return std::unexpected(MakeError("A3001", "辅助信息段3：关联外部文件数组条数读失败"));

    out.relatedExternalFiles.resize(count);
    for (auto& path : out.relatedExternalFiles) {
        if (!r.Text(path, charset))
            return std::unexpected(MakeError("A3002", "辅助信息段3：关联外部文件项越界"));
    }

    if (!r.Text(out.password, charset) || !r.Text(out.hint, charset))
        return std::unexpected(MakeError("A3003", "辅助信息段3：模块密码/提示读失败"));

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<AuxInfo3, Diagnostic> ReadAuxInfo3(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::AuxInfo3);
    if (!sec)
        return AuxInfo3{};
    return ReadAuxInfo3(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteAuxInfo3(const AuxInfo3& info, text::Charset charset) {
    ByteWriter w;
    w.StringArray(info.relatedExternalFiles, charset);
    w.Text(info.password, charset);
    w.Text(info.hint, charset);
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
