#include "eobjparse/sections/aux_info1.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::expected<AuxInfo1, Diagnostic> ReadAuxInfo1(std::span<const u8> data) {
    AuxInfo1 info;
    info.present = true;
    ByteReader r(data);
    info.bindings.reserve(data.size() / 16u);
    while (r.Remaining() >= 16u) {
        EventBindingRecord rec;
        (void)r.U32(rec.formId);
        (void)r.U32(rec.unitId);
        (void)r.I32(rec.eventIndex);
        (void)r.U32(rec.handlerId);
        info.bindings.push_back(rec);
    }
    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        info.extraTrailing.assign(rest.data(), rest.size());
    }
    return info;
}

std::expected<AuxInfo1, Diagnostic> ReadAuxInfo1(const archive::Archive& archive) {
    const auto* sec = archive.Find(archive::SectionKind::AuxInfo1);
    if (!sec)
        return AuxInfo1{};
    return ReadAuxInfo1(std::span<const u8>(sec->data.data(), sec->data.size()));
}

bytes WriteAuxInfo1(const AuxInfo1& info) {
    ByteWriter w;
    for (const auto& rec : info.bindings) {
        w.U32(rec.formId);
        w.U32(rec.unitId);
        w.I32(rec.eventIndex);
        w.U32(rec.handlerId);
    }
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
