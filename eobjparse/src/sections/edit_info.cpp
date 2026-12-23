#include "eobjparse/sections/edit_info.hpp"

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

namespace {

bool ReadTabRef(ByteReader& r, DocumentTabRef& out) {
    u32 len = 0;
    if (!r.U32(len) || len < 1u || len > 0x100000u || len > r.Remaining())
        return false;
    u8 kindRaw = 0;
    if (!r.U8(kindRaw))
        return false;
    out.kind = static_cast<DocumentPageKind>(kindRaw);

    if (PageKindHasObjectId(out.kind) && len >= 5u) {
        out.hasId = true;
        if (!r.U32(out.id))
            return false;
        const std::size_t stateBytes = static_cast<std::size_t>(len) - 5u;
        if (!r.Bytes(out.rawState, stateBytes))
            return false;
    } else {
        out.hasId = false;
        out.id = 0;
        const std::size_t stateBytes = static_cast<std::size_t>(len) - 1u;
        if (!r.Bytes(out.rawState, stateBytes))
            return false;
    }

    const std::span<const u8> sv(out.rawState.data(), out.rawState.size());
    if (out.kind == DocumentPageKind::Code && out.hasId && sv.size() >= 7u) {
        ByteReader sr(sv);
        u16 selRaw = 0;
        u32 rawLineOffset = 0;
        u8 col = 0;
        if (sr.U16(selRaw) && sr.U32(rawLineOffset) && sr.U8(col)) {
            const bool hasSel = (rawLineOffset & kEditInfoHasCaretSelectionBit) != 0u;
            const std::size_t baseBytes = hasSel ? 15u : 7u;
            if (sv.size() >= baseBytes && (sv.size() - baseBytes) % 12u == 0u) {
                CodePageViewState cs;
                cs.locationSelector = static_cast<i16>(selRaw);
                cs.lineOffset = rawLineOffset & ~kEditInfoHasCaretSelectionBit;
                cs.hasCaretSelection = hasSel;
                cs.cursorCol = col;
                bool ok = true;
                if (hasSel)
                    ok = sr.U32(cs.selectionAnchor) && sr.U32(cs.caretFocus);
                const std::size_t rangeCount = (sv.size() - baseBytes) / 12u;
                cs.selectedRowRanges.reserve(rangeCount);
                for (std::size_t i = 0; ok && i < rangeCount; ++i) {
                    u16 sSel = 0, eSel = 0;
                    u32 sOff = 0, eOff = 0;
                    if (!sr.U16(sSel) || !sr.U32(sOff) || !sr.U16(eSel) || !sr.U32(eOff)) {
                        ok = false;
                        break;
                    }
                    cs.selectedRowRanges.push_back(CodeSelectedRowRange{
                        CodeRowLocation{static_cast<i16>(sSel), sOff},
                        CodeRowLocation{static_cast<i16>(eSel), eOff},
                    });
                }
                if (ok)
                    out.codeState = std::move(cs);
            }
        }
    } else if (out.kind == DocumentPageKind::Form && out.hasId && (sv.size() % 4u == 0u)) {
        const std::size_t selCount = sv.size() / 4u;
        out.selectedFormUnitIds.reserve(selCount);
        for (std::size_t i = 0; i < selCount; ++i)
            out.selectedFormUnitIds.push_back(ReadU32At(sv, i * 4u));
    } else if (PageKindIsTable(out.kind) && sv.size() >= 5u) {
        ByteReader sr(sv);
        u32 rawRow = 0;
        u8 col = 0;
        if (sr.U32(rawRow) && sr.U8(col)) {
            const bool hasSel = (rawRow & kEditInfoHasCaretSelectionBit) != 0u;
            const std::size_t baseBytes = hasSel ? 13u : 5u;
            if (sv.size() >= baseBytes && (sv.size() - baseBytes) % 8u == 0u) {
                TablePageViewState ts;
                ts.cursorRow = rawRow & ~kEditInfoHasCaretSelectionBit;
                ts.hasCaretSelection = hasSel;
                ts.cursorCol = col;
                bool ok = true;
                if (hasSel)
                    ok = sr.U32(ts.selectionAnchor) && sr.U32(ts.caretFocus);
                const std::size_t rangeCount = (sv.size() - baseBytes) / 8u;
                ts.selectedRowRanges.reserve(rangeCount);
                for (std::size_t i = 0; ok && i < rangeCount; ++i) {
                    i32 startRow = 0, endRow = 0;
                    if (!sr.I32(startRow) || !sr.I32(endRow)) {
                        ok = false;
                        break;
                    }
                    ts.selectedRowRanges.push_back(TableSelectedRowRange{startRow, endRow});
                }
                if (ok)
                    out.tableState = std::move(ts);
            }
        }
    }
    return true;
}

void WriteTabRef(ByteWriter& w, const DocumentTabRef& tab, bool rebuildFromStructured) {
    bytes stateBytes;
    const bool useRaw = !rebuildFromStructured && !tab.rawState.empty();
    if (useRaw) {
        stateBytes = tab.rawState;
    } else if (tab.kind == DocumentPageKind::Code && tab.codeState) {
        const auto& cs = *tab.codeState;
        ByteWriter sw;
        sw.U16(static_cast<u16>(cs.locationSelector));
        const u32 rawLineOffset = (cs.lineOffset & ~kEditInfoHasCaretSelectionBit) |
                                  (cs.hasCaretSelection ? kEditInfoHasCaretSelectionBit : 0u);
        sw.U32(rawLineOffset);
        sw.U8(cs.cursorCol);
        if (cs.hasCaretSelection) {
            sw.U32(cs.selectionAnchor);
            sw.U32(cs.caretFocus);
        }
        for (const auto& range : cs.selectedRowRanges) {
            sw.U16(static_cast<u16>(range.start.locationSelector));
            sw.U32(range.start.lineOffset);
            sw.U16(static_cast<u16>(range.end.locationSelector));
            sw.U32(range.end.lineOffset);
        }
        stateBytes = std::move(sw.buffer);
    } else if (PageKindIsTable(tab.kind) && tab.tableState) {
        const auto& ts = *tab.tableState;
        ByteWriter sw;
        const u32 rawRow = (ts.cursorRow & ~kEditInfoHasCaretSelectionBit) |
                           (ts.hasCaretSelection ? kEditInfoHasCaretSelectionBit : 0u);
        sw.U32(rawRow);
        sw.U8(ts.cursorCol);
        if (ts.hasCaretSelection) {
            sw.U32(ts.selectionAnchor);
            sw.U32(ts.caretFocus);
        }
        for (const auto& range : ts.selectedRowRanges) {
            sw.I32(range.startRow);
            sw.I32(range.endRow);
        }
        stateBytes = std::move(sw.buffer);
    } else if (tab.kind == DocumentPageKind::Form && !tab.selectedFormUnitIds.empty()) {
        ByteWriter sw;
        for (const u32 unitId : tab.selectedFormUnitIds)
            sw.U32(unitId);
        stateBytes = std::move(sw.buffer);
    } else if (!tab.rawState.empty()) {
        // 即使要求结构化重建，但该记录本身无结构化解码时仍安全回退到 rawState。
        stateBytes = tab.rawState;
    }

    const bool writeId = PageKindHasObjectId(tab.kind) &&
                         (tab.hasId || tab.rawState.empty() || tab.id != 0u ||
                          tab.codeState.has_value() || !tab.selectedFormUnitIds.empty());
    if (!writeId) {
        w.U32(static_cast<u32>(1u + stateBytes.size()));
        w.U8(static_cast<u8>(tab.kind));
        if (!stateBytes.empty())
            w.Raw(stateBytes);
        return;
    }

    w.U32(static_cast<u32>(5u + stateBytes.size()));
    w.U8(static_cast<u8>(tab.kind));
    w.U32(tab.id);
    if (!stateBytes.empty())
        w.Raw(stateBytes);
}

} // namespace

std::expected<EditInfo, Diagnostic> ReadEditInfo(
    std::span<const u8> data, bool isLegacySection06) {
    EditInfo info;
    info.present = true;
    info.isLegacySection06 = isLegacySection06;
    if (data.empty())
        return info;

    ByteReader r(data);
    u32 count = 0;
    if (!r.U32(count) || count > 4096u)
        return std::unexpected(MakeError("E0001", "编辑信息段：文档数量不合法"));

    info.documents.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        DocumentTabRef tab;
        if (!ReadTabRef(r, tab))
            return std::unexpected(MakeError("E0002", "编辑信息段：文档记录读取失败"));
        info.documents.push_back(std::move(tab));
    }

    if (!r.AtEnd()) {
        const std::size_t savedPos = r.Position();
        DocumentTabRef active;
        if (ReadTabRef(r, active)) {
            info.activeDocument = std::move(active);
        } else {
            const std::span<const u8> rem = data.subspan(savedPos);
            info.extraTrailing.assign(rem.data(), rem.size());
            return info;
        }
    }
    if (!r.AtEnd()) {
        const auto rem = r.Rest();
        info.extraTrailing.assign(rem.data(), rem.size());
    }
    return info;
}

std::expected<EditInfo, Diagnostic> ReadEditInfo(const archive::Archive& archive) {
    if (const auto* sec2 = archive.Find(archive::SectionKind::EditInfo2))
        return ReadEditInfo(std::span<const u8>(sec2->data.data(), sec2->data.size()), false);
    if (const auto* sec1 = archive.Find(archive::SectionKind::EditInfo))
        return ReadEditInfo(std::span<const u8>(sec1->data.data(), sec1->data.size()), true);
    return EditInfo{};
}

bytes WriteEditInfo(const EditInfo& info, const WriteEditInfoOptions& options) {
    ByteWriter w;
    if (info.documents.empty() && !info.activeDocument && !info.extraTrailing.empty()) {
        w.Raw(info.extraTrailing);
        return std::move(w.buffer);
    }
    w.U32(static_cast<u32>(info.documents.size()));
    for (const auto& doc : info.documents)
        WriteTabRef(w, doc, options.rebuildFromStructured);
    if (info.activeDocument)
        WriteTabRef(w, *info.activeDocument, options.rebuildFromStructured);
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
