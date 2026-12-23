#include "eobjparse/sections/aux_info2.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<AuxInfo2, Diagnostic> ReadAuxInfo2(std::span<const u8> data) {
    AuxInfo2 info;
    info.present = true;
    ByteReader r(data);
    info.records.reserve(data.size() / 8u);
    while (r.Remaining() >= 8u) {
        ClassPublicityRecord rec;
        (void)r.U32(rec.classId);
        (void)r.U32(rec.flags);
        info.records.push_back(rec);
    }
    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        info.extraTrailing.assign(rest.data(), rest.size());
    }
    return info;
}

std::expected<AuxInfo2, Diagnostic> ReadAuxInfo2(const archive::Archive& archive) {
    const auto* sec = archive.Find(archive::SectionKind::AuxInfo2);
    if (!sec)
        return AuxInfo2{};
    return ReadAuxInfo2(std::span<const u8>(sec->data.data(), sec->data.size()));
}

bytes WriteAuxInfo2(const AuxInfo2& info) {
    ByteWriter w;
    for (const auto& rec : info.records) {
        w.U32(rec.classId);
        w.U32(rec.flags);
    }
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
