#include "eobjparse/sections/program.hpp"
#include "eobjparse/program/statement.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace eobjparse::sections {

namespace {

constexpr std::size_t kVarEntryHeaderBytes = 8u;

bool ReadNestedBlob(ByteReader& reader, u32& count, bytes& payload) {
    return reader.U32(count) && reader.Blob(payload);
}

std::vector<u32> ReadIdList(std::span<const u8> blob) {
    std::vector<u32> ids;
    ids.reserve(blob.size() / 4u);
    for (std::size_t at = 0; at + 4u <= blob.size(); at += 4u)
        ids.push_back(ReadU32At(blob, at));
    return ids;
}

bytes EncodeIdList(const std::vector<u32>& ids) {
    ByteWriter w;
    for (const u32 id : ids)
        w.U32(id);
    return std::move(w.buffer);
}

std::string DecodeSliceZ(std::span<const u8> view, std::size_t start, std::size_t limit,
                         text::Charset charset, std::size_t& afterNul) {
    std::size_t end = start;
    while (end < limit && view[end] != 0)
        ++end;
    afterNul = (end < limit) ? (end + 1u) : limit;
    return text::DecodeToUtf8(
        std::string_view(reinterpret_cast<const char*>(view.data() + start), end - start),
        charset);
}

} // namespace

LibraryDescriptor ParseLibraryDescriptor(std::string raw) {
    LibraryDescriptor desc;
    desc.raw = raw;
    if (const auto nul = raw.find('\0'); nul != std::string::npos)
        raw.resize(nul);
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t sep = raw.find('\r', start);
        if (sep == std::string::npos) {
            fields.push_back(raw.substr(start));
            break;
        }
        fields.push_back(raw.substr(start, sep - start));
        start = sep + 1u;
    }
    if (fields.size() > 0) desc.file = fields[0];
    if (fields.size() > 1) desc.guid = fields[1];
    if (fields.size() > 2) desc.major = static_cast<u32>(std::strtoul(fields[2].c_str(), nullptr, 10));
    if (fields.size() > 3) desc.minor = static_cast<u32>(std::strtoul(fields[3].c_str(), nullptr, 10));
    if (fields.size() > 4) desc.name = fields[4];
    if (fields.size() > 5) {
        std::string extra = fields[5];
        for (std::size_t i = 6; i < fields.size(); ++i) {
            extra += '\r';
            extra += fields[i];
        }
        desc.extra = std::move(extra);
    }
    desc.wellFormed = fields.size() >= 5u;
    return desc;
}

std::string FormatLibraryDescriptor(const LibraryDescriptor& desc) {
    if (!desc.raw.empty())
        return desc.raw;
    std::string out = desc.file + '\r' + desc.guid + '\r' +
                      std::to_string(desc.major) + '\r' +
                      std::to_string(desc.minor) + '\r' + desc.name;
    if (!desc.extra.empty()) {
        out += '\r';
        out += desc.extra;
    }
    return out;
}

std::vector<LibraryRequirement> ParseLibraryRequirements(
    std::span<const u8> commandCounts, std::span<const u8> typeCounts,
    std::span<const u8> constantCounts, std::size_t libraryCount, bool* validOut) {
    const bool ok =
        commandCounts.size() == libraryCount * 4u &&
        typeCounts.size() == libraryCount * 2u &&
        constantCounts.size() == libraryCount * 2u;
    if (validOut)
        *validOut = ok;
    std::vector<LibraryRequirement> result;
    result.reserve(libraryCount);
    for (std::size_t i = 0; i < libraryCount; ++i) {
        LibraryRequirement req;
        if ((i + 1u) * 4u <= commandCounts.size())
            req.commands = ReadU32At(commandCounts, i * 4u);
        if ((i + 1u) * 2u <= typeCounts.size())
            req.types = ReadU16At(typeCounts, i * 2u);
        if ((i + 1u) * 2u <= constantCounts.size())
            req.constants = ReadU16At(constantCounts, i * 2u);
        result.push_back(req);
    }
    return result;
}

LibraryRequirementBlobs EncodeLibraryRequirements(
    const std::vector<LibraryRequirement>& requirements) {
    LibraryRequirementBlobs blobs;
    ByteWriter cmdWriter, typeWriter, constWriter;
    for (const auto& req : requirements) {
        cmdWriter.U32(req.commands);
        typeWriter.U16(static_cast<u16>(req.types));
        constWriter.U16(static_cast<u16>(req.constants));
    }
    blobs.commandCounts = std::move(cmdWriter.buffer);
    blobs.typeCounts = std::move(typeWriter.buffer);
    blobs.constantCounts = std::move(constWriter.buffer);
    return blobs;
}

std::vector<Variable> DecodeVariables(u32 count, std::span<const u8> block,
                                      text::Charset charset) {
    std::vector<Variable> out;
    if (count == 0 || count > block.size() / kVarEntryHeaderBytes)
        return out;
    const std::size_t headerBytes = static_cast<std::size_t>(count) * kVarEntryHeaderBytes;
    out.reserve(count);
    for (u32 index = 0; index < count; ++index) {
        const u32 id = ReadU32At(block, static_cast<std::size_t>(index) * 4u);
        const u32 offset = ReadU32At(block, (static_cast<std::size_t>(count) + index) * 4u);
        if (offset > block.size() - headerBytes)
            continue;
        const std::size_t record = headerBytes + offset;
        if (block.size() - record < 4u)
            continue;
        const u32 recordSize = ReadU32At(block, record);
        const std::size_t bodyStart = record + 4u;
        std::size_t effectiveSize = recordSize;
        if (recordSize > block.size() - bodyStart) {
            // 部分旧版 e.exe 会在变量表头写入含 4 字节前缀的总长，或原位编辑后残留脏长度；
            // 若字段结构在 block 边界内完整有效（type/flags/dim/bounds + NUL 结尾名称与可选备注），按实际结构回退解码。
            if (block.size() - bodyStart < 7u)
                continue;
            const u8 dim = block[bodyStart + 6u];
            const std::size_t specSize =
                dim <= 200u ? (1u + 4u * static_cast<std::size_t>(dim)) : 5u;
            const std::size_t nameStart = bodyStart + 6u + specSize;
            if (nameStart >= block.size())
                continue;
            std::size_t scan = nameStart;
            while (scan < block.size() && block[scan] != 0)
                ++scan;
            if (scan >= block.size())
                continue;
            std::size_t afterName = scan + 1u;
            std::size_t bodyEndFallback = afterName;
            if (afterName < block.size()) {
                std::size_t rscan = afterName;
                while (rscan < block.size() && block[rscan] != 0)
                    ++rscan;
                if (rscan < block.size())
                    bodyEndFallback = rscan + 1u;
            }
            effectiveSize = bodyEndFallback - bodyStart;
        }

        Variable var;
        var.id = id;
        var.recordBytes = static_cast<u32>(effectiveSize);
        var.rawBody.assign(block.data() + bodyStart, effectiveSize);
        if (effectiveSize < 9u) {
            out.push_back(std::move(var));
            continue;
        }
        const std::size_t bodyEnd = bodyStart + effectiveSize;
        var.type = ReadU32At(block, bodyStart);
        var.flags = ReadU16At(block, bodyStart + 4u);
        var.dimensions = block[bodyStart + 6u];
        var.suspiciousRecord =
            var.type != 0 && (var.type & 0xF0000000u) == 0 &&
            (var.dimensions > 8u || effectiveSize > 512u);

        const std::size_t specSize =
            var.dimensions <= 200u ? (1u + 4u * static_cast<std::size_t>(var.dimensions)) : 5u;
        if (6u + specSize >= effectiveSize) {
            out.push_back(std::move(var));
            continue;
        }
        if (var.dimensions <= 200u) {
            var.arrayBounds.reserve(var.dimensions);
            for (std::size_t d = 0; d < var.dimensions; ++d)
                var.arrayBounds.push_back(ReadU32At(block, bodyStart + 7u + 4u * d));
        } else {
            var.rawDimensionSpec = ReadU32At(block, bodyStart + 7u);
        }

        const std::size_t nameStart = bodyStart + 6u + specSize;
        std::size_t remarkStart = bodyEnd;
        var.name = DecodeSliceZ(block, nameStart, bodyEnd, charset, remarkStart);
        if (remarkStart < bodyEnd) {
            var.hadRemarkField = true;
            std::size_t afterRemark = bodyEnd;
            var.remark = DecodeSliceZ(block, remarkStart, bodyEnd, charset, afterRemark);
        } else {
            var.hadRemarkField = false;
        }
        var.decoded = true;
        out.push_back(std::move(var));
    }
    return out;
}

bytes EncodeVariables(const std::vector<Variable>& variables,
                      text::Charset charset, bool preserveRawBodies) {
    std::vector<RecordEntry> entries;
    entries.reserve(variables.size());
    for (const auto& var : variables) {
        RecordEntry entry;
        entry.id = var.id;
        if ((preserveRawBodies || !var.decoded) && !var.rawBody.empty()) {
            entry.body = var.rawBody;
        } else {
            ByteWriter w;
            w.U32(var.type);
            w.U16(var.flags);
            if (var.dimensions <= 200u) {
                const u8 dims = !var.arrayBounds.empty()
                    ? static_cast<u8>(var.arrayBounds.size())
                    : var.dimensions;
                w.U8(dims);
                for (std::size_t d = 0; d < dims; ++d)
                    w.U32(d < var.arrayBounds.size() ? var.arrayBounds[d] : 0u);
            } else {
                w.U8(var.dimensions);
                w.U32(var.rawDimensionSpec);
            }
            w.ZeroTerminatedText(var.name, charset);
            if (var.hadRemarkField || !var.remark.empty())
                w.ZeroTerminatedText(var.remark, charset);
            entry.body = std::move(w.buffer);
        }
        entries.push_back(std::move(entry));
    }
    return WriteRecordTable(entries);
}

std::vector<SourceStatementIssue> CheckSourceStatementIndices(const Program& source) {
    std::vector<SourceStatementIssue> issues;
    for (const auto& handler : source.handlers) {
        if (edk::ids::ScopeOf(handler.assembly) == edk::ids::kScopeModuleImport)
            continue;
        const auto missing = program::FindUnindexedStatements(handler.code);
        if (missing.empty())
            continue;
        std::string offsets;
        for (const u32 offset : missing) {
            if (!offsets.empty()) offsets += "、";
            offsets += std::to_string(offset);
        }
        const auto name = handler.name.empty() ? std::to_string(handler.id) : handler.name;
        issues.push_back({handler.id, missing.front(),
            MakeError("P0022", "子程序「" + name + "」的行索引缺少语句（字节偏移 " +
                      offsets + "），源码可能被篡改。")});
    }
    return issues;
}

std::expected<Handler, Diagnostic> ReadHandlerBody(
    ByteReader& reader, u32 id, u32 pointerSlot, text::Charset charset) {
    Handler h;
    h.id = id;
    h.pointerSlot = pointerSlot;
    if (!reader.U32(h.assembly) || !reader.U32(h.flags) || !reader.U32(h.resultType) ||
        !reader.Text(h.name, charset) || !reader.Text(h.remark, charset)) {
        return std::unexpected(MakeError("P0021", "子程序记录：头部字段读失败"));
    }
    if (!ReadNestedBlob(reader, h.localCount, h.localsRaw) ||
        !ReadNestedBlob(reader, h.argumentCount, h.argumentsRaw)) {
        return std::unexpected(MakeError("P0021", "子程序记录：局部变量/参数集合读失败"));
    }
    auto& c = h.code;
    if (!reader.Blob(c.statementOffsets) || !reader.Blob(c.blocks) ||
        !reader.Blob(c.callReferences) || !reader.Blob(c.variableReferences) ||
        !reader.Blob(c.constantReferences) || !reader.Blob(c.statements)) {
        return std::unexpected(MakeError("P0021", "子程序记录：六块代码流读失败"));
    }
    c.offsets.reserve(c.statementOffsets.size() / sizeof(u32));
    for (std::size_t at = 0; at + sizeof(u32) <= c.statementOffsets.size(); at += sizeof(u32))
        c.offsets.push_back(ReadU32At(c.statementOffsets, at));
    h.localVariables = DecodeVariables(
        h.localCount, std::span<const u8>(h.localsRaw.data(), h.localsRaw.size()), charset);
    h.argumentVariables = DecodeVariables(
        h.argumentCount, std::span<const u8>(h.argumentsRaw.data(), h.argumentsRaw.size()), charset);
    return h;
}

// Parsed tables retain their exact original bytes until a semantic field changes.
static void WriteVariables(ByteWriter& out, u32 count, const bytes& raw,
                           const std::vector<Variable>& vars, text::Charset charset, bool rebuild) {
    if (!rebuild && !raw.empty()) {
        const auto original = DecodeVariables(count,{raw.data(),raw.size()},charset);
        const auto same = [](const Variable& a, const Variable& b) {
            return a.id == b.id && a.decoded == b.decoded && a.type == b.type && a.flags == b.flags &&
                a.dimensions == b.dimensions && a.arrayBounds == b.arrayBounds &&
                a.rawDimensionSpec == b.rawDimensionSpec && a.name == b.name &&
                a.remark == b.remark && a.hadRemarkField == b.hadRemarkField;
        };
        if (std::equal(vars.begin(),vars.end(),original.begin(),original.end(),same)) {
            out.U32(count);
            out.Blob(raw);
            return;
        }
        // A change to one record must preserve its opaque siblings, including unknown suffixes.
        auto records = vars;
        std::unordered_map<u32,const Variable*> byId;
        for (const auto& v : original) byId.emplace(v.id,&v);
        for (auto& v : records) {
            const auto it = byId.find(v.id);
            if (it != byId.end() && same(v,*it->second)) v.rawBody = it->second->rawBody;
            else if (v.decoded) v.rawBody = {};
        }
        out.U32(static_cast<u32>(records.size()));
        out.Blob(EncodeVariables(records,charset,true));
        return;
    }
    out.U32(static_cast<u32>(vars.size()));
    out.Blob(EncodeVariables(vars,charset,false));
}

void WriteHandlerBody(ByteWriter& writer, const Handler& handler,
                      text::Charset charset, bool rebuildVariableTables) {
    writer.U32(handler.assembly);
    writer.U32(handler.flags);
    writer.U32(handler.resultType);
    writer.Text(handler.name, charset);
    writer.Text(handler.remark, charset);

    WriteVariables(writer, handler.localCount, handler.localsRaw, handler.localVariables, charset, rebuildVariableTables);

    WriteVariables(writer, handler.argumentCount, handler.argumentsRaw, handler.argumentVariables, charset, rebuildVariableTables);

    writer.Blob(handler.code.statementOffsets);
    writer.Blob(handler.code.blocks);
    writer.Blob(handler.code.callReferences);
    writer.Blob(handler.code.variableReferences);
    writer.Blob(handler.code.constantReferences);
    writer.Blob(handler.code.statements);
}

std::expected<Program, Diagnostic> ReadProgram(
    std::span<const u8> data, text::Charset charset,
    std::span<const u8> auxInfo2, bool protectedLayout) {
    if (data.size() < 8u)
        return std::unexpected(MakeError("P0002", "程序段太短"));

    Program prog;
    prog.protectedLayout = protectedLayout;
    ByteReader cursor(data);

    if (!cursor.U32(prog.allocatedId) || !cursor.U32(prog.magic))
        return std::unexpected(MakeError("P0003", "程序段：头部字段读失败"));
    if (prog.magic != kProgramMagic)
        return std::unexpected(MakeError("P0004", "程序段的魔数不是 3F EF 0B 03"));

    if (!cursor.Blob(prog.libMinCmdCountsRaw))
        return std::unexpected(MakeError("P0005", "程序段：命令库需求向量读失败"));
    if (protectedLayout) {
        if (!cursor.U32(prog.protectedDecoyAllocId) ||
            !cursor.U32(prog.protectedDecoyMainMethod) ||
            !cursor.Blob(prog.libMinTypeCountsRaw) ||
            !cursor.U32(prog.flags) || !cursor.U32(prog.mainMethod)) {
            return std::unexpected(MakeError("P0005", "程序段：加密模块头部读失败"));
        }
    } else {
        if (!cursor.Blob(prog.libMinTypeCountsRaw) || !cursor.Blob(prog.libMinConstCountsRaw))
            return std::unexpected(MakeError("P0005", "程序段：三个库需求向量读失败"));
    }

    u32 libraryCount = 0;
    if (!cursor.Count(libraryCount))
        return std::unexpected(MakeError("P0006", "程序段：引用库数量读失败"));
    prog.libraries.reserve(libraryCount);
    for (u32 i = 0; i < libraryCount; ++i) {
        std::string descriptor;
        if (!cursor.Text(descriptor, charset))
            return std::unexpected(MakeError("P0006", "程序段：引用库描述符读失败"));
        prog.libraries.push_back(ParseLibraryDescriptor(std::move(descriptor)));
    }

    if (protectedLayout) {
        if (!cursor.Blob(prog.libMinConstCountsRaw))
            return std::unexpected(MakeError("P0005", "程序段：加密模块常量库需求向量读失败"));
    } else {
        if (!cursor.U32(prog.flags) || !cursor.U32(prog.mainMethod))
            return std::unexpected(MakeError("P0007", "程序段：flag/mainMethod 读失败"));
    }

    prog.libraryRequirements = ParseLibraryRequirements(
        std::span<const u8>(prog.libMinCmdCountsRaw.data(), prog.libMinCmdCountsRaw.size()),
        std::span<const u8>(prog.libMinTypeCountsRaw.data(), prog.libMinTypeCountsRaw.size()),
        std::span<const u8>(prog.libMinConstCountsRaw.data(), prog.libMinConstCountsRaw.size()),
        libraryCount, &prog.libraryRequirementsValid);

    if ((prog.flags & 1u) != 0) {
        if (!cursor.Bytes(prog.programGuid.data(), prog.programGuid.size()))
            return std::unexpected(MakeError("P0007", "程序段：16 字节工程 GUID 读失败"));
        prog.hasProgramGuid = true;
    }

    if (!cursor.Blob(prog.programIcon))
        return std::unexpected(MakeError("P0008", "程序段：图标块读失败"));
    if (!cursor.Text(prog.debugCommand, charset))
        return std::unexpected(MakeError("P0008", "程序段：调试命令行读失败"));

    auto readAssemblies = [&]() -> std::optional<Diagnostic> {
        auto frame = ReadPointerFrame(cursor, "程序段表 A（程序集）");
        if (!frame) return frame.error();
        prog.assemblies.reserve(frame->size());
        for (const auto& entry : *frame) {
            Assembly a;
            a.id = entry.id;
            a.pointerSlot = entry.pointerSlot;
            if (!cursor.U32(a.owner) || !cursor.U32(a.baseClass) ||
                !cursor.Text(a.name, charset) || !cursor.Text(a.remark, charset) ||
                !cursor.Blob(a.memberIdsRaw) || !ReadNestedBlob(cursor, a.variableCount, a.variablesRaw)) {
                return MakeError("P0011", "程序段：表 A 元素读失败");
            }
            a.members = ReadIdList(std::span<const u8>(a.memberIdsRaw.data(), a.memberIdsRaw.size()));
            a.variableList = DecodeVariables(
                a.variableCount, std::span<const u8>(a.variablesRaw.data(), a.variablesRaw.size()), charset);
            prog.assemblies.push_back(std::move(a));
        }
        return std::nullopt;
    };

    auto readHandlers = [&]() -> std::optional<Diagnostic> {
        auto frame = ReadPointerFrame(cursor, "程序段表 B（子程序）");
        if (!frame) return frame.error();
        prog.handlers.reserve(frame->size());
        for (const auto& entry : *frame) {
            auto h = ReadHandlerBody(cursor, entry.id, entry.pointerSlot, charset);
            if (!h) return h.error();
            prog.handlers.push_back(std::move(*h));
        }
        return std::nullopt;
    };

    auto readGlobals = [&]() -> std::optional<Diagnostic> {
        if (!ReadNestedBlob(cursor, prog.storedGlobalVariableCount, prog.globalVariablesRaw))
            return MakeError("P0030", "程序段：表 C（全局变量）读失败");
        prog.globals = DecodeVariables(
            prog.storedGlobalVariableCount,
            std::span<const u8>(prog.globalVariablesRaw.data(), prog.globalVariablesRaw.size()),
            charset);
        return std::nullopt;
    };

    auto readDataTypes = [&]() -> std::optional<Diagnostic> {
        auto frame = ReadPointerFrame(cursor, "程序段表 D（数据类型）");
        if (!frame) return frame.error();
        prog.dataTypes.reserve(frame->size());
        for (const auto& entry : *frame) {
            DataType dt;
            dt.id = entry.id;
            dt.pointerSlot = entry.pointerSlot;
            if (!cursor.U32(dt.flags) || !cursor.Text(dt.name, charset) ||
                !cursor.Text(dt.remark, charset) ||
                !ReadNestedBlob(cursor, dt.memberCount, dt.membersRaw)) {
                return MakeError("P0041", "程序段：表 D 元素读失败");
            }
            dt.memberList = DecodeVariables(
                dt.memberCount, std::span<const u8>(dt.membersRaw.data(), dt.membersRaw.size()), charset);
            prog.dataTypes.push_back(std::move(dt));
        }
        return std::nullopt;
    };

    auto readDllCommands = [&]() -> std::optional<Diagnostic> {
        auto frame = ReadPointerFrame(cursor, "程序段表 E（Dll 命令）");
        if (!frame) return frame.error();
        prog.dllCommands.reserve(frame->size());
        for (const auto& entry : *frame) {
            DllCommand cmd;
            cmd.id = entry.id;
            cmd.pointerSlot = entry.pointerSlot;
            if (!cursor.U32(cmd.flags) || !cursor.U32(cmd.returnType) ||
                !cursor.Text(cmd.name, charset) || !cursor.Text(cmd.remark, charset) ||
                !cursor.Text(cmd.library, charset) || !cursor.Text(cmd.api, charset) ||
                !ReadNestedBlob(cursor, cmd.parameterCount, cmd.parametersRaw)) {
                return MakeError("P0051", "程序段：表 E 元素读失败");
            }
            cmd.parameterList = DecodeVariables(
                cmd.parameterCount, std::span<const u8>(cmd.parametersRaw.data(), cmd.parametersRaw.size()),
                charset);
            prog.dllCommands.push_back(std::move(cmd));
        }
        return std::nullopt;
    };

    if (protectedLayout) {
        if (!cursor.Bytes(prog.protectedDecoyPrefix.data(), prog.protectedDecoyPrefix.size()))
            return std::unexpected(MakeError("P0010", "程序段：加密模块头部保留字段读失败"));
        if (auto err = readHandlers())    return std::unexpected(*err);
        if (auto err = readDllCommands()) return std::unexpected(*err);
        if (auto err = readGlobals())     return std::unexpected(*err);
        if (auto err = readAssemblies())  return std::unexpected(*err);
        if (auto err = readDataTypes())   return std::unexpected(*err);
    } else {
        if (auto err = readAssemblies())  return std::unexpected(*err);
        if (auto err = readHandlers())    return std::unexpected(*err);
        if (auto err = readGlobals())     return std::unexpected(*err);
        if (auto err = readDataTypes())   return std::unexpected(*err);
        if (auto err = readDllCommands()) return std::unexpected(*err);
    }

    if (!cursor.Bytes(prog.reservedTail.data(), prog.reservedTail.size()))
        return std::unexpected(MakeError("P0060", "程序段：40 字节尾部读失败"));
    if (!cursor.AtEnd())
        return std::unexpected(MakeError("P0061", "程序段：读完五张表后还有剩余字节"));

    if (!auxInfo2.empty()) {
        ByteReader vis(auxInfo2);
        std::unordered_map<u32, u32> flags;
        u32 cid = 0, val = 0;
        while (vis.U32(cid) && vis.U32(val))
            flags[cid] = val;
        for (auto& a : prog.assemblies) {
            if (const auto it = flags.find(a.id); it != flags.end())
                a.classFlags = it->second;
        }
    }
    return prog;
}

std::expected<Program, Diagnostic> ReadProgram(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::Program);
    if (!sec)
        return std::unexpected(MakeError("P0001", "归档里没有程序段"));
    const auto* aux2 = archive.Find(archive::SectionKind::AuxInfo2);
    const std::span<const u8> vis = aux2
        ? std::span<const u8>(aux2->data.data(), aux2->data.size())
        : std::span<const u8>{};
    return ReadProgram(std::span<const u8>(sec->data.data(), sec->data.size()),
                       charset, vis, archive.protectedModule);
}

bytes WriteProgram(const Program& prog, text::Charset charset,
                   const WriteProgramOptions& options) {
    ByteWriter w;
    const LibraryRequirementBlobs reqBlobs = options.rebuildRequirementBlobs
        ? EncodeLibraryRequirements(prog.libraryRequirements)
        : LibraryRequirementBlobs{
              prog.libMinCmdCountsRaw, prog.libMinTypeCountsRaw, prog.libMinConstCountsRaw};

    const u32 outFlags = prog.hasProgramGuid ? (prog.flags | 1u) : (prog.flags & ~1u);
    const bool prot = options.protectedLayout;

    w.U32(prog.allocatedId);
    w.U32(prog.magic);
    w.Blob(reqBlobs.commandCounts);
    if (prot) {
        w.U32(prog.protectedLayout ? prog.protectedDecoyAllocId : prog.allocatedId);
        w.U32(prog.protectedLayout ? prog.protectedDecoyMainMethod : prog.mainMethod);
        w.Blob(reqBlobs.typeCounts);
        w.U32(outFlags);
        w.U32(prog.mainMethod);
    } else {
        w.Blob(reqBlobs.typeCounts);
        w.Blob(reqBlobs.constantCounts);
    }

    w.Count(prog.libraries.size());
    for (const auto& lib : prog.libraries)
        w.Text(FormatLibraryDescriptor(lib), charset);

    if (prot) {
        w.Blob(reqBlobs.constantCounts);
    } else {
        w.U32(outFlags);
        w.U32(prog.mainMethod);
    }

    if (prog.hasProgramGuid)
        w.Raw(prog.programGuid.data(), prog.programGuid.size());
    w.Blob(prog.programIcon);
    w.Text(prog.debugCommand, charset);

    auto makeFrame = [&](const auto& items) {
        std::vector<PointerFrameEntry> entries;
        entries.reserve(items.size());
        for (const auto& item : items)
            entries.push_back({item.id, options.zeroPointerSlots ? 0u : item.pointerSlot});
        WritePointerFrame(w, entries);
    };

    auto writeAssemblies = [&]() {
        makeFrame(prog.assemblies);
        for (const auto& a : prog.assemblies) {
            w.U32(a.owner);
            w.U32(a.baseClass);
            w.Text(a.name, charset);
            w.Text(a.remark, charset);
            if (!options.rebuildVariableTables && !a.memberIdsRaw.empty() &&
                ReadIdList({a.memberIdsRaw.data(),a.memberIdsRaw.size()}) == a.members) {
                w.Blob(a.memberIdsRaw);
            } else {
                w.Blob(EncodeIdList(a.members));
            }
            WriteVariables(w, a.variableCount, a.variablesRaw, a.variableList, charset, options.rebuildVariableTables);
        }
    };

    auto writeHandlers = [&]() {
        makeFrame(prog.handlers);
        for (const auto& h : prog.handlers)
            WriteHandlerBody(w, h, charset, options.rebuildVariableTables);
    };

    auto writeGlobals = [&]() {
        WriteVariables(w, prog.storedGlobalVariableCount, prog.globalVariablesRaw, prog.globals, charset, options.rebuildVariableTables);
    };

    auto writeDataTypes = [&]() {
        makeFrame(prog.dataTypes);
        for (const auto& dt : prog.dataTypes) {
            w.U32(dt.flags);
            w.Text(dt.name, charset);
            w.Text(dt.remark, charset);
            WriteVariables(w, dt.memberCount, dt.membersRaw, dt.memberList, charset, options.rebuildVariableTables);
        }
    };

    auto writeDllCommands = [&]() {
        makeFrame(prog.dllCommands);
        for (const auto& cmd : prog.dllCommands) {
            w.U32(cmd.flags);
            w.U32(cmd.returnType);
            w.Text(cmd.name, charset);
            w.Text(cmd.remark, charset);
            w.Text(cmd.library, charset);
            w.Text(cmd.api, charset);
            WriteVariables(w, cmd.parameterCount, cmd.parametersRaw, cmd.parameterList, charset, options.rebuildVariableTables);
        }
    };

    if (prot) {
        if (prog.protectedLayout)
            w.Raw(prog.protectedDecoyPrefix.data(), prog.protectedDecoyPrefix.size());
        else
            w.Raw(prog.reservedTail.data(), 12u);
        writeHandlers();
        writeDllCommands();
        writeGlobals();
        writeAssemblies();
        writeDataTypes();
    } else {
        writeAssemblies();
        writeHandlers();
        writeGlobals();
        writeDataTypes();
        writeDllCommands();
    }

    w.Raw(prog.reservedTail.data(), prog.reservedTail.size());
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
