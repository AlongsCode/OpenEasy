#include "eobjparse/sections/package_info.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::size_t PackageInfo::NonEmptyCount() const noexcept {
    std::size_t total = 0;
    for (const auto& name : packageNames)
        if (!name.empty())
            ++total;
    return total;
}

std::expected<PackageInfo, Diagnostic> ReadPackageInfo(
    std::span<const u8> data, std::size_t handlerCount, text::Charset charset) {
    PackageInfo out;
    out.present = true;
    out.packageNames.assign(handlerCount, {});

    ByteReader r(data);
    for (std::size_t i = 0; i < handlerCount; ++i) {
        if (!r.Text(out.packageNames[i], charset)) {
            return std::unexpected(MakeError(
                "K0001", "易包信息段：第 " + std::to_string(i + 1) + " 个子程序的易包名读失败"));
        }
    }
    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<PackageInfo, Diagnostic> ReadPackageInfo(
    const archive::Archive& archive, std::size_t handlerCount, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::PackageInfo1);
    if (!sec) {
        PackageInfo empty;
        empty.packageNames.assign(handlerCount, {});
        return empty;
    }
    return ReadPackageInfo(
        std::span<const u8>(sec->data.data(), sec->data.size()), handlerCount, charset);
}

bytes WritePackageInfo(const PackageInfo& info, text::Charset charset) {
    ByteWriter w;
    for (const auto& name : info.packageNames)
        w.Text(name, charset);
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
