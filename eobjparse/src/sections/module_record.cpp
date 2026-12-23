#include "eobjparse/sections/module_record.hpp"

#include <algorithm>
#include <chrono>
#include <system_error>

#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

namespace {

constexpr u32 kMaxModuleTableBytes = 0x10000u;
constexpr u32 kMaxModuleIdSpan     = 0x10000u;
constexpr std::size_t kModuleRecord2MinBytes = 8u;

} // namespace

std::optional<FileStamp> ReadFileStamp(const std::filesystem::path& path) {
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(path, ec);
    if (ec)
        return std::nullopt;
    const auto ftime = std::filesystem::last_write_time(path, ec);
    if (ec)
        return std::nullopt;

    FileStamp stamp;
    stamp.fileSizeLow = static_cast<u32>(fsize & 0xFFFFFFFFull);

    // 将跨平台 C++20 file_clock 时间点转换为 Windows FILETIME（自 1601-01-01 UTC 起的 100ns 计数）。
    using HundredNs = std::chrono::duration<std::int64_t, std::ratio<1, 10000000>>;
#if defined(_LIBCPP_VERSION)
    const auto sysTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
#else
    const auto sysTime = std::chrono::clock_cast<std::chrono::system_clock>(ftime);
#endif
    const std::int64_t unixTicks =
        std::chrono::duration_cast<HundredNs>(sysTime.time_since_epoch()).count();
    constexpr std::int64_t kEpochDiff1601To1970 = 116444736000000000LL;
    const u64 filetime = static_cast<u64>(unixTicks + kEpochDiff1601To1970);
    stamp.lastWriteTimeLow = static_cast<u32>(filetime & 0xFFFFFFFFull);
    stamp.lastWriteTimeHigh = static_cast<u32>((filetime >> 32) & 0xFFFFFFFFull);
    return stamp;
}

std::expected<ModuleRecords, Diagnostic> ReadModuleRecords(
    std::span<const u8> data, text::Charset charset) {
    ModuleRecords out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    if (!r.U32(count))
        return std::unexpected(MakeError("M0001", "易模块记录段：模块数量读失败"));

    out.modules.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        ModuleRecord rec;
        if (!r.U32(rec.version) || rec.version > 2u)
            return std::unexpected(MakeError("M0001", "易模块记录段：版本号不合法"));
        if (!r.U32(rec.fileSizeLow) || !r.U32(rec.lastWriteTimeLow) || !r.U32(rec.lastWriteTimeHigh))
            return std::unexpected(MakeError("M0001", "易模块记录段：文件时间戳/大小读失败"));
        if (rec.version >= 2u && !r.U32(rec.flags))
            return std::unexpected(MakeError("M0001", "易模块记录段：标志读失败"));
        if (!r.Text(rec.name, charset) || !r.Text(rec.path, charset))
            return std::unexpected(MakeError("M0001", "易模块记录段：名字/路径读失败"));

        u32 tableBytes = 0;
        if (!r.U32(tableBytes) || tableBytes % 4u != 0 || tableBytes > kMaxModuleTableBytes)
            return std::unexpected(MakeError("M0001", "易模块记录段：ID 表长度不合法"));
        bytes idStarts;
        if (!r.Bytes(idStarts, tableBytes))
            return std::unexpected(MakeError("M0001", "易模块记录段：ID 表越界"));

        u32 countBytes = 0;
        if (!r.U32(countBytes) || countBytes != tableBytes)
            return std::unexpected(MakeError("M0001", "易模块记录段：计数表长度不一致"));
        bytes idCounts;
        if (!r.Bytes(idCounts, tableBytes))
            return std::unexpected(MakeError("M0001", "易模块记录段：计数表越界"));

        rec.hidden = (rec.flags & 1u) != 0;
        const std::span<const u8> svIds(idStarts.data(), idStarts.size());
        const std::span<const u8> svCnt(idCounts.data(), idCounts.size());
        rec.rawRanges.reserve(tableBytes / 4u);
        for (std::size_t at = 0; at + 4u <= tableBytes; at += 4u) {
            const u32 id = ReadU32At(svIds, at);
            const u32 n = ReadU32At(svCnt, at);
            rec.rawRanges.push_back({id, n});
            if (n != 0 && n <= kMaxModuleIdSpan) {
                rec.ranges.push_back({id, n});
                rec.idSpan += n;
                const u32 high = edk::ids::Low24(id) + n - 1u;
                if (high > out.spanHighWater)
                    out.spanHighWater = high;
            }
        }
        out.modules.push_back(std::move(rec));
    }

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<ModuleRecords, Diagnostic> ReadModuleRecords(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::ModuleRecord);
    if (!sec)
        return ModuleRecords{};
    return ReadModuleRecords(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

std::expected<ModuleRecords, Diagnostic> ReadProjectModules(
    const archive::Archive& archive, text::Charset charset, const Program& program) {
    auto records = ReadModuleRecords(archive, charset);
    if (!records)
        return records;

    constexpr std::string_view kNamePrefix = "_模块_";
    constexpr std::string_view kPathPrefix = "** 不要更改此处 ";
    for (const auto& assembly : program.assemblies) {
        const std::string_view name(assembly.name.c_str());
        if (!name.starts_with(kNamePrefix) || ModuleCoversId(*records, assembly.id))
            continue;
        const std::string_view remark(assembly.remark.c_str());
        if (!remark.starts_with(kPathPrefix) || remark.size() == kPathPrefix.size()) {
            return std::unexpected(MakeError(
                "M0001", "旧式易模块程序集“" + std::string(name) + "”缺少模块路径。"));
        }
        ModuleRecord rec;
        rec.name = std::string(name.substr(kNamePrefix.size()));
        rec.path = std::string(remark.substr(kPathPrefix.size()));
        rec.legacy = true;
        rec.ranges.push_back({assembly.id, 1u});
        for (const u32 hid : assembly.members) {
            if (program.FindHandler(hid) &&
                !std::ranges::any_of(rec.ranges, [hid](const auto& r) { return r.id == hid; })) {
                rec.ranges.push_back({hid, 1u});
            }
        }
        rec.rawRanges = rec.ranges;
        rec.idSpan = rec.ranges.size();
        for (const auto& r : rec.ranges)
            records->spanHighWater = std::max(records->spanHighWater, edk::ids::Low24(r.id));
        records->modules.push_back(std::move(rec));
    }
    return records;
}

bool ModuleCoversId(const ModuleRecords& records, u32 id) noexcept {
    const u32 low = edk::ids::Low24(id);
    for (const auto& mod : records.modules) {
        for (const auto& r : mod.ranges) {
            const u32 start = edk::ids::Low24(r.id);
            if (low >= start && low - start < r.count)
                return true;
        }
    }
    return false;
}

bytes WriteModuleRecords(const ModuleRecords& records, text::Charset charset) {
    ByteWriter w;
    std::vector<const ModuleRecord*> persisted;
    persisted.reserve(records.modules.size());
    for (const auto& mod : records.modules) {
        if (!mod.legacy)
            persisted.push_back(&mod);
    }

    w.U32(static_cast<u32>(persisted.size()));
    for (const auto* mod : persisted) {
        w.U32(mod->version);
        w.U32(mod->fileSizeLow);
        w.U32(mod->lastWriteTimeLow);
        w.U32(mod->lastWriteTimeHigh);
        if (mod->version >= 2u) {
            const u32 outFlags = mod->hidden ? (mod->flags | 1u) : (mod->flags & ~1u);
            w.U32(outFlags);
        }
        w.Text(mod->name, charset);
        w.Text(mod->path, charset);

        const auto& rangesToWrite = !mod->rawRanges.empty() ? mod->rawRanges : mod->ranges;
        ByteWriter starts, counts;
        for (const auto& r : rangesToWrite) {
            starts.U32(r.id);
            counts.U32(r.count);
        }
        w.Blob(starts.buffer);
        w.Blob(counts.buffer);
    }
    if (!records.extraTrailing.empty())
        w.Raw(records.extraTrailing);
    return std::move(w.buffer);
}

std::expected<ModuleRecords2, Diagnostic> ReadModuleRecords2(
    std::span<const u8> data, u32 primaryCount, text::Charset charset) {
    ModuleRecords2 out;
    out.present = true;

    ByteReader r(data);
    u32 count = 0;
    if (!r.U32(count))
        return std::unexpected(MakeError("M0002", "易模块记录段2：记录数读失败"));
    if (count > r.Remaining() / kModuleRecord2MinBytes)
        return std::unexpected(MakeError("M0002", "易模块记录段2：记录数超出段长"));

    out.records.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const std::string where = "易模块记录段2：第 " + std::to_string(i + 1) + " 条";
        ModuleRecord2 rec;
        if (!r.U32(rec.hasCredentialRecord))
            return std::unexpected(MakeError("M0002", where + " 标志读失败"));
        if (rec.hasCredentialRecord != 0) {
            if (!r.Bytes(rec.credential.streamState.data(), rec.credential.streamState.size()) ||
                !r.Bytes(rec.credential.verifyText.data(), rec.credential.verifyText.size())) {
                return std::unexpected(MakeError("M0003", where + " 的 291 字节凭据体越界"));
            }
        }
        if (!r.Text(rec.deadTrailingString, charset))
            return std::unexpected(MakeError("M0004", where + " 的尾串越界"));
        out.records.push_back(std::move(rec));
    }

    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    out.countMatchesPrimary = (static_cast<u32>(out.records.size()) == primaryCount);
    return out;
}

std::expected<ModuleRecords2, Diagnostic> ReadModuleRecords2(
    const archive::Archive& archive, u32 primaryCount, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::ModuleRecord2);
    if (!sec)
        return ModuleRecords2{};
    return ReadModuleRecords2(
        std::span<const u8>(sec->data.data(), sec->data.size()), primaryCount, charset);
}

void SyncModuleRecords2(ModuleRecords2& records2, std::size_t primaryCount) {
    if (records2.records.size() > primaryCount) {
        records2.records.resize(primaryCount);
    } else {
        while (records2.records.size() < primaryCount)
            records2.records.push_back(ModuleRecord2{});
    }
    records2.present = true;
    records2.countMatchesPrimary = true;
}

bytes WriteModuleRecords2(const ModuleRecords2& records2, text::Charset charset) {
    ByteWriter w;
    w.U32(static_cast<u32>(records2.records.size()));
    for (const auto& rec : records2.records) {
        w.U32(rec.hasCredentialRecord);
        if (rec.hasCredentialRecord != 0) {
            w.Raw(rec.credential.streamState.data(), rec.credential.streamState.size());
            w.Raw(rec.credential.verifyText.data(), rec.credential.verifyText.size());
        }
        w.Text(rec.deadTrailingString, charset);
    }
    if (!records2.extraTrailing.empty())
        w.Raw(records2.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
