#include "eobjparse/sections/resource.hpp"

#include <cstring>

namespace eobjparse::sections {

namespace {

std::string Where(std::string_view what, std::size_t index) {
    return std::string(what) + " 第 " + std::to_string(index + 1) + " 项";
}

FormUnit ParseUnit(u32 id, std::span<const u8> body, text::Charset charset,
                   std::string_view where, std::vector<Diagnostic>& warnings) {
    FormUnit unit;
    unit.id = id;
    unit.rawPayload.assign(body.data(), body.size());

    ByteReader r(body);
    if (!r.U32(unit.dataType) || !r.U32(unit.cloneSourceUnitId) ||
        !r.Bytes(unit.reservedPrefix.data(), unit.reservedPrefix.size()) ||
        !r.ZeroTerminatedText(unit.name, charset)) {
        warnings.push_back(MakeError("X0110", std::string(where) + "：组件身份字段读失败（保留原字节）"));
        return unit;
    }
    unit.remarkOffset = r.Position();
    if (!r.ZeroTerminatedText(unit.remark, charset)) {
        warnings.push_back(MakeError("X0110", std::string(where) + "：组件备注读失败（保留原字节）"));
        return unit;
    }

    unit.windowOffset = r.Position();
    u32 childCount = 0;
    if (!r.U32(unit.runtimeWindowSlot) ||
        !r.I32(unit.left) || !r.I32(unit.top) || !r.I32(unit.width) || !r.I32(unit.height) ||
        !r.U32(unit.runtimeCursorSlot) || !r.U32(unit.parent) ||
        !r.U32(childCount) || childCount > r.Remaining() / 4u) {
        warnings.push_back(MakeError("X0111", std::string(where) + "：组件几何/父子关系读失败"));
        return unit;
    }
    unit.childIds.resize(childCount);
    for (auto& cid : unit.childIds) {
        if (!r.U32(cid)) {
            warnings.push_back(MakeError("X0111", std::string(where) + "：子组件 ID 读失败"));
            return unit;
        }
    }

    if (!r.Blob(unit.cursorData)) {
        warnings.push_back(MakeError("X0111", std::string(where) + "：光标数据读失败"));
        return unit;
    }
    if (!r.ZeroTerminatedText(unit.tag, charset) ||
        !r.U32(unit.reservedTagWord) || !r.U32(unit.flags) || !r.I32(unit.tabIndex)) {
        warnings.push_back(MakeError("X0111", std::string(where) + "：组件标志读失败"));
        return unit;
    }
    unit.eventsOffset = r.Position();
    u32 eventCount = 0;
    if (!r.U32(eventCount) || eventCount > r.Remaining() / 8u) {
        warnings.push_back(MakeError("X0111", std::string(where) + "：组件事件表读失败"));
        return unit;
    }
    unit.events.resize(eventCount);
    for (auto& ev : unit.events) {
        if (!r.I32(ev.eventIndex) || !r.U32(ev.handlerId)) {
            warnings.push_back(MakeError("X0111", std::string(where) + "：事件条目读失败"));
            return unit;
        }
    }
    unit.eventsEnd = r.Position();
    if (!r.Bytes(unit.reservedTail.data(), unit.reservedTail.size())) {
        warnings.push_back(MakeError("X0111", std::string(where) + "：组件 20 字节保留尾读失败"));
        return unit;
    }
    const auto rest = r.Rest();
    unit.properties.assign(rest.data(), rest.size());
    unit.complete = true;
    return unit;
}

FormMenu ParseMenu(u32 id, std::span<const u8> body, text::Charset charset,
                   std::string_view where, std::vector<Diagnostic>& warnings) {
    FormMenu menu;
    menu.id = id;
    menu.rawPayload.assign(body.data(), body.size());

    ByteReader r(body);
    if (!r.U32(menu.dataType) || !r.U32(menu.cloneSourceUnitId) ||
        !r.Bytes(menu.reservedPrefix.data(), menu.reservedPrefix.size()) ||
        !r.ZeroTerminatedText(menu.name, charset) ||
        !r.ZeroTerminatedText(menu.remark, charset) ||
        !r.U32(menu.hotKey) || !r.I32(menu.level) || !r.U32(menu.flags) ||
        !r.ZeroTerminatedText(menu.caption, charset)) {
        warnings.push_back(MakeError("X0112", std::string(where) + "：菜单记录主体读失败（保留原字节）"));
        return menu;
    }

    menu.tailLength = r.Remaining();
    if (menu.tailLength < 4u) {
        warnings.push_back(MakeError("X0112", std::string(where) + "：菜单尾部不足 4 字节（保留原字节）"));
        return menu;
    }
    if (!r.U32(menu.clickEventHandler))
        return menu;
    if (r.Remaining() >= 4u)
        (void)r.U32(menu.runtimeSubMenuHandle);
    if (r.Remaining() >= 4u)
        (void)r.U32(menu.runtimePopupMenuHandle);
    if (r.Remaining() >= menu.reservedTail.size()) {
        (void)r.Bytes(menu.reservedTail.data(), menu.reservedTail.size());
        if (!r.AtEnd()) {
            const auto extra = r.Rest();
            menu.extraTail.assign(extra.data(), extra.size());
        }
    } else if (!r.AtEnd()) {
        const auto rem = r.Rest();
        menu.extraTail.assign(rem.data(), rem.size());
    }
    menu.complete = true;
    return menu;
}

std::expected<Form, Diagnostic> ParseForm(u32 id, u32 pointerSlot, ByteReader& reader,
                                          text::Charset charset,
                                          std::vector<Diagnostic>& warnings,
                                          std::size_t formIndex) {
    Form form;
    form.id = id;
    form.pointerSlot = pointerSlot;
    u32 unitCount = 0;
    u32 blockBytes = 0;
    if (!reader.U32(form.record.legacyUninitializedWord0) ||
        !reader.U32(form.record.assemblyId) ||
        !reader.Text(form.name, charset) || !reader.Text(form.remark, charset) ||
        !reader.U32(unitCount) || !reader.U32(blockBytes)) {
        return std::unexpected(MakeError("X0020", Where("窗口记录", formIndex) + "：字段读失败"));
    }
    if (blockBytes > reader.Remaining()) {
        return std::unexpected(MakeError("X0020", Where("窗口记录", formIndex) + "：组件表超出段长"));
    }

    const std::span<const u8> block = reader.Rest().subspan(0, blockBytes);
    form.rawUnitTable.assign(block.data(), block.size());
    bool inclusiveUnitLengths = false;
    auto table = ReadRecordTable(block, unitCount, "窗口组件表", &inclusiveUnitLengths);
    if (!table)
        return std::unexpected(table.error());
    if (inclusiveUnitLengths) {
        form.rawUnitTable = WriteRecordTable(*table);
        warnings.push_back(MakeError(
            "W0103",
            Where("窗口记录", formIndex) +
                "：窗口组件表记录长度含 4 字节头（疑似反编译后重编译或经第三方工具重打包），已按易语言兼容模式解析"));
    }

    form.itemOrder.reserve(table->size());
    for (std::size_t i = 0; i < table->size(); ++i) {
        const auto& entry = (*table)[i];
        const std::span<const u8> body(entry.body.data(), entry.body.size());
        if (edk::ids::IsMenuItemId(entry.id)) {
            form.itemOrder.push_back({true, form.menus.size()});
            form.menus.push_back(ParseMenu(entry.id, body, charset, Where("菜单记录", i), warnings));
        } else {
            form.itemOrder.push_back({false, form.units.size()});
            form.units.push_back(ParseUnit(entry.id, body, charset, Where("组件记录", i), warnings));
        }
    }

    if (!reader.Skip(blockBytes))
        return std::unexpected(MakeError("X0021", Where("窗口记录", formIndex) + "：组件表越界"));
    return form;
}

} // namespace

ConstantValue DecodeConstantValue(edk::ids::ResourceKind kind,
                                  std::span<const u8> raw,
                                  text::Charset charset) {
    ConstantValue val;
    if (kind != edk::ids::ResourceKind::Constant) {
        val.kind = ConstantValue::Kind::Binary;
        // 原版 .e/.ec 中图片 (0x28) 与声音 (0x38) 载荷采用 [u32 payload_len][payload_bytes] 封装；
        // 兼容历史上未写长度前缀的草稿文件：仅当首 4 字节恰好等于剩余字节数时剥离前缀。
        if (raw.size() >= 4u && ReadU32At(raw, 0u) == raw.size() - 4u) {
            val.binary.assign(raw.data() + 4u, raw.size() - 4u);
        } else {
            val.binary.assign(raw.data(), raw.size());
        }
        return val;
    }
    if (raw.empty()) {
        val.kind = ConstantValue::Kind::Raw;
        return val;
    }
    const u8 tag = raw[0];
    if (tag == 0x16u && raw.size() == 1u) {
        val.kind = ConstantValue::Kind::Empty;
        return val;
    }
    if (tag == 0x17u && raw.size() == 9u) {
        val.kind = ConstantValue::Kind::Number;
        std::memcpy(&val.number, raw.data() + 1u, 8u);
        return val;
    }
    if (tag == 0x18u && raw.size() == 3u) {
        val.kind = ConstantValue::Kind::Boolean;
        std::memcpy(&val.booleanRaw, raw.data() + 1u, 2u);
        return val;
    }
    if (tag == 0x19u && raw.size() == 9u) {
        val.kind = ConstantValue::Kind::DateTime;
        std::memcpy(&val.dateTime, raw.data() + 1u, 8u);
        return val;
    }
    if (tag == 0x24u && raw.size() == 9u) {
        val.kind = ConstantValue::Kind::UInt64;
        std::memcpy(&val.uint64Value, raw.data() + 1u, 8u);
        return val;
    }
    if (tag == 0x1Au && raw.size() >= 5u) {
        const u32 len = ReadU32At(raw, 1u);
        if (5u + static_cast<std::size_t>(len) == raw.size()) {
            val.kind = ConstantValue::Kind::Text;
            if (len == 0) {
                val.textLengthZero = true;
                val.textHasNul = false;
            } else {
                const bool endsWithNul = (raw[5u + len - 1u] == 0u);
                val.textHasNul = endsWithNul;
                const std::size_t textBytes = endsWithNul ? (len - 1u) : len;
                val.text = text::DecodeToUtf8(
                    std::string_view(reinterpret_cast<const char*>(raw.data() + 5u), textBytes),
                    charset);
            }
            return val;
        }
    }
    val.kind = ConstantValue::Kind::Raw;
    val.binary.assign(raw.data(), raw.size());
    return val;
}

bytes EncodeConstantValue(const ConstantValue& value, text::Charset charset) {
    ByteWriter w;
    switch (value.kind) {
        case ConstantValue::Kind::Empty:
            w.U8(0x16u);
            break;
        case ConstantValue::Kind::Number:
            w.U8(0x17u);
            w.Raw(&value.number, 8u);
            break;
        case ConstantValue::Kind::Boolean:
            w.U8(0x18u);
            w.Raw(&value.booleanRaw, 2u);
            break;
        case ConstantValue::Kind::DateTime:
            w.U8(0x19u);
            w.Raw(&value.dateTime, 8u);
            break;
        case ConstantValue::Kind::UInt64:
            w.U8(0x24u);
            w.Raw(&value.uint64Value, 8u);
            break;
        case ConstantValue::Kind::Text: {
            w.U8(0x1Au);
            if (value.textLengthZero && value.text.empty()) {
                w.U32(0u);
            } else {
                const std::string encoded = text::EncodeFromUtf8(value.text, charset);
                const u32 totalLen = static_cast<u32>(encoded.size() + (value.textHasNul ? 1u : 0u));
                w.U32(totalLen);
                if (!encoded.empty())
                    w.Raw(encoded.data(), encoded.size());
                if (value.textHasNul)
                    w.U8(0u);
            }
            break;
        }
        case ConstantValue::Kind::Binary:
            // 0x28 图片 / 0x38 声音在 .e/.ec 归档中以 [u32 payload_len][payload_bytes] 编码。
            w.Blob(value.binary);
            break;
        case ConstantValue::Kind::Raw:
            w.Raw(value.binary);
            break;
    }
    return std::move(w.buffer);
}

bytes WriteFormUnit(const FormUnit& unit, text::Charset charset, bool zeroRuntimeHandles) {
    if (!unit.complete && !unit.rawPayload.empty())
        return unit.rawPayload;

    ByteWriter w;
    w.U32(unit.dataType);
    w.U32(zeroRuntimeHandles ? 0u : unit.cloneSourceUnitId);
    w.Raw(unit.reservedPrefix.data(), unit.reservedPrefix.size());
    w.ZeroTerminatedText(unit.name, charset);
    w.ZeroTerminatedText(unit.remark, charset);
    w.U32(zeroRuntimeHandles ? 0u : unit.runtimeWindowSlot);
    w.I32(unit.left);
    w.I32(unit.top);
    w.I32(unit.width);
    w.I32(unit.height);
    w.U32(zeroRuntimeHandles ? 0u : unit.runtimeCursorSlot);
    w.U32(unit.parent);
    w.U32(static_cast<u32>(unit.childIds.size()));
    for (const u32 cid : unit.childIds)
        w.U32(cid);
    w.Blob(unit.cursorData);
    w.ZeroTerminatedText(unit.tag, charset);
    w.U32(unit.reservedTagWord);
    w.U32(unit.flags);
    w.I32(unit.tabIndex);
    w.U32(static_cast<u32>(unit.events.size()));
    for (const auto& ev : unit.events) {
        w.I32(ev.eventIndex);
        w.U32(ev.handlerId);
    }
    w.Raw(unit.reservedTail.data(), unit.reservedTail.size());
    w.Raw(unit.properties);
    return std::move(w.buffer);
}

bytes WriteFormMenu(const FormMenu& menu, text::Charset charset, bool zeroRuntimeHandles) {
    if (!menu.complete && !menu.rawPayload.empty())
        return menu.rawPayload;

    ByteWriter w;
    w.U32(menu.dataType);
    w.U32(zeroRuntimeHandles ? 0u : menu.cloneSourceUnitId);
    w.Raw(menu.reservedPrefix.data(), menu.reservedPrefix.size());
    w.ZeroTerminatedText(menu.name, charset);
    w.ZeroTerminatedText(menu.remark, charset);
    w.U32(menu.hotKey);
    w.I32(menu.level);
    w.U32(menu.flags);
    w.ZeroTerminatedText(menu.caption, charset);

    if (menu.tailLength == edk::form::kMenuTailSize && menu.extraTail.empty()) {
        w.U32(menu.clickEventHandler);
        w.U32(zeroRuntimeHandles ? 0u : menu.runtimeSubMenuHandle);
        w.U32(zeroRuntimeHandles ? 0u : menu.runtimePopupMenuHandle);
        w.Raw(menu.reservedTail.data(), menu.reservedTail.size());
    } else {
        w.U32(menu.clickEventHandler);
        if (menu.tailLength >= 8u)
            w.U32(zeroRuntimeHandles ? 0u : menu.runtimeSubMenuHandle);
        if (menu.tailLength >= 12u)
            w.U32(zeroRuntimeHandles ? 0u : menu.runtimePopupMenuHandle);
        if (menu.tailLength >= edk::form::kMenuTailSize)
            w.Raw(menu.reservedTail.data(), menu.reservedTail.size());
        if (!menu.extraTail.empty())
            w.Raw(menu.extraTail);
    }
    return std::move(w.buffer);
}

std::size_t ProgramResource::TotalUnits() const noexcept {
    std::size_t n = 0;
    for (const auto& f : forms)
        n += f.units.size();
    return n;
}

std::size_t ProgramResource::TotalMenus() const noexcept {
    std::size_t n = 0;
    for (const auto& f : forms)
        n += f.menus.size();
    return n;
}

std::expected<ProgramResource, Diagnostic> ReadProgramResource(
    std::span<const u8> data, text::Charset charset) {
    ProgramResource res;
    res.present = true;

    ByteReader reader(data);
    auto formFrame = ReadPointerFrame(reader, "程序资源段窗口描述符表");
    if (!formFrame)
        return std::unexpected(formFrame.error());

    res.forms.reserve(formFrame->size());
    for (std::size_t i = 0; i < formFrame->size(); ++i) {
        const auto& desc = (*formFrame)[i];
        auto form = ParseForm(desc.id, desc.pointerSlot, reader, charset, res.warnings, i);
        if (!form)
            return std::unexpected(form.error());
        res.forms.push_back(std::move(*form));
    }

    // 资源常量集合：[u32 count][u32 blockBytes][RecordTable]
    const std::span<const u8> constFrameStart = reader.Rest();
    u32 constCount = 0;
    u32 constBytes = 0;
    if (!reader.U32(constCount) || !reader.U32(constBytes) || constBytes > reader.Remaining()) {
        return std::unexpected(MakeError("X0030", "资源常量集合：表头不合法"));
    }
    res.rawConstantCollection.assign(constFrameStart.data(), 8u + static_cast<std::size_t>(constBytes));
    const std::span<const u8> constBlock = reader.Rest().subspan(0, constBytes);
    bool inclusiveConstLengths = false;
    auto constTable = ReadRecordTable(constBlock, constCount, "资源常量集合", &inclusiveConstLengths);
    if (!constTable)
        return std::unexpected(constTable.error());
    if (inclusiveConstLengths) {
        const bytes normalizedBlock = WriteRecordTable(*constTable);
        ByteWriter normalizedFrame;
        normalizedFrame.U32(static_cast<u32>(constTable->size()));
        normalizedFrame.Blob(normalizedBlock);
        res.rawConstantCollection = std::move(normalizedFrame.buffer);
        res.warnings.push_back(MakeError(
            "W0103",
            "资源常量集合：记录长度含 4 字节头（疑似反编译后重编译或经第三方工具重打包），已按易语言兼容模式解析"));
    }

    res.constants.reserve(constTable->size());
    for (std::size_t i = 0; i < constTable->size(); ++i) {
        const auto& entry = (*constTable)[i];
        const std::span<const u8> body(entry.body.data(), entry.body.size());
        ResourceConstant c;
        c.id = entry.id;
        c.kind = edk::ids::ResourceKindOf(entry.id);
        c.rawBody.assign(body.data(), body.size());

        ByteReader pr(body);
        if (!pr.U16(c.type) || !pr.ZeroTerminatedText(c.name, charset) ||
            !pr.ZeroTerminatedText(c.remark, charset)) {
            res.warnings.push_back(MakeError("X0031", Where("资源常量", i) + "：记录体读失败（保留原字节）"));
            res.constants.push_back(std::move(c));
            continue;
        }
        c.hidden = (c.type & kConstantHiddenFlag) != 0;
        const auto valSpan = pr.Rest();
        c.rawValue.assign(valSpan.data(), valSpan.size());
        c.decodedValue = DecodeConstantValue(c.kind, valSpan, charset);
        c.complete = true;
        res.constants.push_back(std::move(c));
    }
    if (!reader.Skip(constBytes))
        return std::unexpected(MakeError("X0032", "资源常量集合：越界"));

    // 第 3 个空 CCollection 指针帧（对应 e.exe:0x45D2D7 -> 0x4F4B30）。
    const std::span<const u8> tempFrameStart = reader.Rest();
    auto tempFrame = ReadPointerFrame(reader, "程序资源段尾部临时集合");
    if (!tempFrame)
        return std::unexpected(tempFrame.error());
    res.legacyTemporaryFrame = std::move(*tempFrame);
    if (tempFrameStart.size() >= 4u) {
        const u32 tempBytes = ReadU32At(tempFrameStart, 0u);
        if (tempBytes > 0u && 4u + static_cast<std::size_t>(tempBytes) <= tempFrameStart.size())
            res.rawTemporaryFrame.assign(tempFrameStart.data() + 4u, tempBytes);
    }

    if (!reader.AtEnd())
        return std::unexpected(MakeError("X0041", "程序资源段：读完还有剩余字节"));
    return res;
}

std::expected<ProgramResource, Diagnostic> ReadProgramResource(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::ProgramResource);
    if (!sec)
        return ProgramResource{}; // 无窗口的控制台程序或模块
    return ReadProgramResource(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteConstantCollection(const std::vector<ResourceConstant>& constants,
                              text::Charset charset,
                              bool rebuildConstantValues) {
    std::vector<RecordEntry> constEntries;
    constEntries.reserve(constants.size());
    for (const auto& c : constants) {
        RecordEntry entry;
        entry.id = c.id;
        if (!c.complete && !c.rawBody.empty()) {
            entry.body = c.rawBody;
        } else {
            ByteWriter cw;
            cw.U16(c.type);
            cw.ZeroTerminatedText(c.name, charset);
            cw.ZeroTerminatedText(c.remark, charset);
            if (!rebuildConstantValues && !c.rawValue.empty()) {
                cw.Raw(c.rawValue);
            } else {
                const bytes encoded = EncodeConstantValue(c.decodedValue, charset);
                cw.Raw(encoded);
            }
            entry.body = std::move(cw.buffer);
        }
        constEntries.push_back(std::move(entry));
    }
    const bytes constBlock = WriteRecordTable(constEntries);
    ByteWriter w;
    w.U32(static_cast<u32>(constEntries.size()));
    w.Blob(constBlock);
    return std::move(w.buffer);
}

bytes WriteProgramResource(const ProgramResource& resource,
                           text::Charset charset,
                           const WriteResourceOptions& options) {
    ByteWriter w;

    std::vector<PointerFrameEntry> formFrame;
    formFrame.reserve(resource.forms.size());
    for (const auto& f : resource.forms)
        formFrame.push_back({f.id, options.zeroPointerSlots ? 0u : f.pointerSlot});
    WritePointerFrame(w, formFrame);

    for (const auto& form : resource.forms) {
        w.U32(form.record.legacyUninitializedWord0);
        w.U32(form.record.assemblyId);
        w.Text(form.name, charset);
        w.Text(form.remark, charset);

        std::vector<RecordEntry> entries;
        if (!form.itemOrder.empty() &&
            form.itemOrder.size() == form.units.size() + form.menus.size()) {
            entries.reserve(form.itemOrder.size());
            for (const auto& ref : form.itemOrder) {
                if (ref.isMenu && ref.index < form.menus.size()) {
                    const auto& m = form.menus[ref.index];
                    entries.push_back({m.id, WriteFormMenu(m, charset, options.zeroRuntimeHandles)});
                } else if (!ref.isMenu && ref.index < form.units.size()) {
                    const auto& u = form.units[ref.index];
                    entries.push_back({u.id, WriteFormUnit(u, charset, options.zeroRuntimeHandles)});
                }
            }
        } else {
            entries.reserve(form.units.size() + form.menus.size());
            for (const auto& u : form.units)
                entries.push_back({u.id, WriteFormUnit(u, charset, options.zeroRuntimeHandles)});
            for (const auto& m : form.menus)
                entries.push_back({m.id, WriteFormMenu(m, charset, options.zeroRuntimeHandles)});
        }

        const bytes unitTable = WriteRecordTable(entries);
        w.U32(static_cast<u32>(entries.size()));
        w.Blob(unitTable);
    }

    // 资源常量集合
    const bytes constCollection = WriteConstantCollection(
        resource.constants, charset, options.rebuildConstantValues);
    w.Raw(constCollection);

    // 第 3 个空 CCollection 指针帧
    WritePointerFrame(w, resource.legacyTemporaryFrame);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
