#include "eobjparse/sections/lost_program.hpp"

#include <algorithm>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

namespace {

constexpr std::size_t kSavedNameEntryBytes = 12u; // u32 id + u32 哈希键 + u32 偏移

} // namespace

void LostProgram::SetSavedName(u32 id, std::string name, text::Charset keyCharset) {
    const u32 key = text::ComputeSavedNameKey(name, keyCharset);
    for (auto& entry : savedNames) {
        if (entry.id == id) {
            entry.key = key;
            entry.name = std::move(name);
            return;
        }
    }
    savedNames.push_back({id, key, std::move(name)});
}

const SavedNameEntry* LostProgram::FindSavedName(u32 id) const noexcept {
    for (const auto& entry : savedNames)
        if (entry.id == id)
            return &entry;
    return nullptr;
}

std::expected<LostProgram, Diagnostic> ReadLostProgram(
    std::span<const u8> data, text::Charset charset) {
    LostProgram out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    u32 tableBytes = 0;
    if (!r.Text(out.header, charset) || !r.U32(count) || !r.U32(tableBytes))
        return std::unexpected(MakeError("N0001", "可丢失程序段：头部读取失败"));
    if (tableBytes > r.Remaining() || count > tableBytes / kSavedNameEntryBytes)
        return std::unexpected(MakeError("N0002", "可丢失程序段：名字表越界"));

    const std::span<const u8> block = r.Rest().subspan(0, tableBytes);
    const std::size_t base = static_cast<std::size_t>(count) * kSavedNameEntryBytes;
    out.savedNames.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        SavedNameEntry entry;
        entry.id = ReadU32At(block, static_cast<std::size_t>(i) * 4u);
        entry.key = ReadU32At(block, (static_cast<std::size_t>(count) + i) * 4u);
        const u32 offset = ReadU32At(block, (static_cast<std::size_t>(count) * 2u + i) * 4u);
        if (base + offset >= tableBytes)
            return std::unexpected(MakeError("N0002", "可丢失程序段：名字偏移越界"));
        const std::size_t nameAt = base + offset;
        const std::size_t avail = tableBytes - nameAt;
        std::size_t used = 0;
        while (used < avail && block[nameAt + used] != 0)
            ++used;
        if (used >= avail)
            return std::unexpected(MakeError("N0002", "可丢失程序段：名字缺少零结尾"));
        entry.name = text::DecodeToUtf8(
            std::string_view(reinterpret_cast<const char*>(block.data() + nameAt), used), charset);
        out.savedNames.push_back(std::move(entry));
    }
    if (!r.Skip(tableBytes))
        return std::unexpected(MakeError("N0002", "可丢失程序段：跳过名字表失败"));

    if (!r.AtEnd()) {
        out.hasClipboardTail = true;
        if (!r.U32(out.clipboardVariableCount) || !r.Blob(out.clipboardVariablesRaw))
            return std::unexpected(MakeError("N0003", "可丢失程序段：剪贴板变量表读失败"));
        out.clipboardVariables = DecodeVariables(
            out.clipboardVariableCount,
            std::span<const u8>(out.clipboardVariablesRaw.data(), out.clipboardVariablesRaw.size()),
            charset);

        if (!r.U32(out.legacyEmptyCollectionCount) || !r.Blob(out.legacyEmptyCollectionRaw))
            return std::unexpected(MakeError("N0003", "可丢失程序段：遗留空集合读失败"));

        i32 lastFragment = -1;
        if (!r.I32(lastFragment) || lastFragment < -1 || lastFragment > 65535)
            return std::unexpected(MakeError("N0004", "可丢失程序段：剪贴板子程序尾索引不合法"));

        out.clipboardHandlers.reserve(static_cast<std::size_t>(lastFragment + 1));
        for (i32 i = 0; i <= lastFragment; ++i) {
            auto h = ReadHandlerBody(r, 0u, 0u, charset);
            if (!h)
                return std::unexpected(h.error());
            out.clipboardHandlers.push_back(std::move(*h));
        }
        if (!r.AtEnd())
            return std::unexpected(MakeError("N0005", "可丢失程序段：剪贴板尾部仍有未解析字节"));
    }
    return out;
}

std::expected<LostProgram, Diagnostic> ReadLostProgram(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::LostProgram);
    if (!sec)
        return LostProgram{};
    return ReadLostProgram(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteLostProgram(const LostProgram& lost, text::Charset charset,
                       bool rebuildVariableTables) {
    ByteWriter w;
    w.Text(lost.header, charset);
    w.U32(static_cast<u32>(lost.savedNames.size()));

    ByteWriter table;
    for (const auto& entry : lost.savedNames)
        table.U32(entry.id);
    for (const auto& entry : lost.savedNames)
        table.U32(entry.key);

    std::vector<std::string> encoded;
    encoded.reserve(lost.savedNames.size());
    u32 offset = 0;
    for (const auto& entry : lost.savedNames) {
        encoded.push_back(text::EncodeFromUtf8(entry.name, charset));
        table.U32(offset);
        offset += static_cast<u32>(encoded.back().size() + 1u);
    }
    for (const auto& s : encoded)
        table.ZeroTerminatedRaw(s);
    w.Blob(table.buffer);

    if (lost.hasClipboardTail) {
        if (!rebuildVariableTables && !lost.clipboardVariablesRaw.empty()) {
            w.U32(lost.clipboardVariableCount);
            w.Blob(lost.clipboardVariablesRaw);
        } else if (!rebuildVariableTables && lost.clipboardVariableCount == 0 &&
                   lost.clipboardVariables.empty()) {
            w.U32(0u);
            w.Blob(lost.clipboardVariablesRaw);
        } else {
            const bytes vars = EncodeVariables(lost.clipboardVariables, charset, false);
            w.U32(static_cast<u32>(lost.clipboardVariables.size()));
            w.Blob(vars);
        }

        w.U32(lost.legacyEmptyCollectionCount);
        w.Blob(lost.legacyEmptyCollectionRaw);

        const i32 lastFragment = static_cast<i32>(lost.clipboardHandlers.size()) - 1;
        w.I32(lastFragment);
        for (const auto& h : lost.clipboardHandlers)
            WriteHandlerBody(w, h, charset, rebuildVariableTables);
    }
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
