#include "eobjparse/sections/extended_attributes.hpp"

#include <algorithm>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::string NormalizeAttributeName(std::string_view rawUtf8) {
    std::size_t begin = 0;
    std::size_t end = rawUtf8.size();
    while (begin < end && static_cast<u8>(rawUtf8[begin]) <= 0x20u)
        ++begin;
    while (end > begin && static_cast<u8>(rawUtf8[end - 1u]) <= 0x20u)
        --end;
    if (begin < end && rawUtf8[begin] == '@') {
        ++begin;
        while (begin < end && static_cast<u8>(rawUtf8[begin]) <= 0x20u)
            ++begin;
    }
    return std::string(rawUtf8.substr(begin, end - begin));
}

std::vector<const ExtendedAttribute*> ExtendedAttributes::FindForTarget(
    u32 targetId, u32 ownerId) const {
    std::vector<const ExtendedAttribute*> out;
    for (const auto& entry : entries) {
        if (entry.targetId == targetId && entry.ownerId == ownerId)
            out.push_back(&entry);
    }
    return out;
}

const ExtendedAttribute* ExtendedAttributes::FindFirst(
    u32 targetId, u32 ownerId, std::string_view attrNameUtf8) const noexcept {
    for (const auto& entry : entries) {
        if (entry.targetId == targetId && entry.ownerId == ownerId && entry.name == attrNameUtf8)
            return &entry;
    }
    return nullptr;
}

void ExtendedAttributes::RemoveForTarget(u32 targetId, u32 ownerId) {
    std::erase_if(entries, [&](const ExtendedAttribute& e) {
        return e.targetId == targetId && e.ownerId == ownerId;
    });
    if (entries.empty())
        present = false;
}

void ExtendedAttributes::RemoveForOwner(u32 ownerId) {
    std::erase_if(entries, [&](const ExtendedAttribute& e) {
        return e.ownerId == ownerId;
    });
    if (entries.empty())
        present = false;
}

void ExtendedAttributes::Add(ExtendedAttribute entry) {
    entry.name = NormalizeAttributeName(entry.name);
    if (entry.name.empty())
        return;
    entries.push_back(std::move(entry));
    present = true;
}

std::expected<ExtendedAttributes, Diagnostic> ReadExtendedAttributes(std::span<const u8> data) {
    ExtendedAttributes out;
    out.present = true;

    ByteReader r(data);
    u32 magic = 0;
    if (!r.U32(magic))
        return std::unexpected(MakeError("X0001", "扩展属性段：读取魔数失败"));
    if (magic != kExtendedAttributesMagic)
        return std::unexpected(MakeError("X0002", "扩展属性段：段体魔数不匹配"));

    if (!r.U16(out.version) || !r.U16(out.flags))
        return std::unexpected(MakeError("X0003", "扩展属性段：读取版本头失败"));
    if (out.version == 0 || out.version > kExtendedAttributesVersion) {
        return std::unexpected(MakeError(
            "X0004", "扩展属性段：不支持的版本号 " + std::to_string(out.version)));
    }

    u32 count = 0;
    if (!r.U32(count))
        return std::unexpected(MakeError("X0005", "扩展属性段：读取条目数量失败"));

    // 每条至少包含 12 字节定长头 + 8 字节两串长度前缀 = 20 字节。
    if (count > r.Remaining() / 20u)
        return std::unexpected(MakeError("X0006", "扩展属性段：条目数量超出段体长度"));

    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        ExtendedAttribute item;
        u8 rawKind = 0;
        if (!r.U32(item.targetId) || !r.U32(item.ownerId) ||
            !r.U8(rawKind) || !r.U8(item.flags) || !r.U16(item.reserved) ||
            !r.RawString(item.name) || !r.RawString(item.value)) {
            return std::unexpected(MakeError(
                "X0007", "扩展属性段：第 " + std::to_string(i + 1) + " 条属性记录越界"));
        }
        item.targetKind = static_cast<AttrTargetKind>(rawKind);
        out.entries.push_back(std::move(item));
    }

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<ExtendedAttributes, Diagnostic> ReadExtendedAttributes(
    const archive::Archive& archive) {
    const auto* sec = archive.Find(archive::SectionKind::ExtendedAttributes);
    if (!sec)
        return ExtendedAttributes{};
    return ReadExtendedAttributes(std::span<const u8>(sec->data.data(), sec->data.size()));
}

bytes WriteExtendedAttributes(const ExtendedAttributes& attrs) {
    ByteWriter w;
    w.U32(kExtendedAttributesMagic);
    w.U16(attrs.version == 0 ? kExtendedAttributesVersion : attrs.version);
    w.U16(attrs.flags);
    w.U32(static_cast<u32>(attrs.entries.size()));
    for (const auto& item : attrs.entries) {
        w.U32(item.targetId);
        w.U32(item.ownerId);
        w.U8(static_cast<u8>(item.targetKind));
        w.U8(item.flags);
        w.U16(item.reserved);
        w.RawString(item.name);
        w.RawString(item.value);
    }
    if (!attrs.extraTrailing.empty())
        w.Raw(attrs.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
