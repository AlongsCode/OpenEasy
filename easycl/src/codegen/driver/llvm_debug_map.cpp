#include "driver/llvm_debug_map.hpp"
#include "edk/dynamic_runtime_abi.h"
#include "edk/source_debug.hpp"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace easyc::codegen {
namespace {

template <class T>
bool readAt(std::span<const u8> data, size_t offset, T &out) {
    if (offset > data.size() || sizeof(T) > data.size() - offset)
        return false;
    std::memcpy(&out, data.data() + offset, sizeof(T));
    return true;
}

std::string_view readCString(std::span<const u8> data, size_t offset) {
    if (offset >= data.size())
        return {};
    const auto *begin = reinterpret_cast<const char *>(data.data() + offset);
    const size_t maxLen = data.size() - offset;
    const auto *end = static_cast<const char *>(std::memchr(begin, '\0', maxLen));
    return end ? std::string_view(begin, static_cast<size_t>(end - begin))
               : std::string_view(begin, maxLen);
}

bool parseHexU32(std::string_view text, u32 &out) {
    if (text.empty())
        return false;
    const auto *first = text.data();
    const auto *last = first + text.size();
    const auto [ptr, ec] = std::from_chars(first, last, out, 16);
    return ec == std::errc{} && ptr == last;
}

bool parseDecU32(std::string_view text, u32 &out) {
    if (text.empty())
        return false;
    const auto *first = text.data();
    const auto *last = first + text.size();
    const auto [ptr, ec] = std::from_chars(first, last, out, 10);
    return ec == std::errc{} && ptr == last;
}

struct CodeViewInfo {
    std::map<u32, u32> handlerSizes;
    std::vector<EncodedProgram::DebugVariableMeta> locals;
};

struct PendingLocal {
    u32 handler = 0;
    u32 id = 0;
    u32 width = 4;
    bool indirect = false;
};

// Parse "evar_<handlerHex>_<varHex>_<widthDec>[_i]" emitted by EmitLlvmProgram.
std::optional<PendingLocal> parseEncodedLocalName(std::string_view name) {
    constexpr std::string_view prefix = "evar_";
    if (!name.starts_with(prefix))
        return std::nullopt;
    name.remove_prefix(prefix.size());
    const size_t p1 = name.find('_');
    if (p1 == std::string_view::npos) return std::nullopt;
    const size_t p2 = name.find('_', p1 + 1);
    if (p2 == std::string_view::npos) return std::nullopt;
    std::string_view tail = name.substr(p2 + 1);
    PendingLocal loc{};
    if (tail.ends_with("_i")) {
        loc.indirect = true;
        tail.remove_suffix(2);
    }
    if (!parseHexU32(name.substr(0, p1), loc.handler) ||
        !parseHexU32(name.substr(p1 + 1, p2 - p1 - 1), loc.id) ||
        !parseDecU32(tail, loc.width))
        return std::nullopt;
    return loc;
}

CodeViewInfo parseCoffCodeView(std::span<const u8> obj) {
    CodeViewInfo info;
    u16 machine = 0, sectionCount = 0, optSize = 0;
    if (!readAt(obj, 0, machine) || !readAt(obj, 2, sectionCount) || !readAt(obj, 16, optSize))
        throw std::runtime_error("LLVM debug: invalid COFF object header");
    const size_t tableOffset = 20u + optSize;
    for (u16 s = 0; s < sectionCount; ++s) {
        const size_t sh = tableOffset + static_cast<size_t>(s) * 40u;
        if (sh + 40u > obj.size())
            break;
        if (std::memcmp(obj.data() + sh, ".debug$S", 8) != 0)
            continue;
        u32 rawSize = 0, rawPtr = 0;
        if (!readAt(obj, sh + 16, rawSize) || !readAt(obj, sh + 20, rawPtr))
            continue;
        if (rawPtr > obj.size() || rawSize > obj.size() - rawPtr || rawSize < 4)
            continue;
        const auto sec = obj.subspan(rawPtr, rawSize);
        u32 cvMagic = 0;
        if (!readAt(sec, 0, cvMagic) || cvMagic != 4u)
            continue;

        size_t pos = 4;
        while (pos + 8 <= sec.size()) {
            u32 subType = 0, subSize = 0;
            readAt(sec, pos, subType);
            readAt(sec, pos + 4, subSize);
            pos += 8;
            if (subSize > sec.size() - pos)
                break;
            if (subType == 0xF1u) { // DEBUG_S_SYMBOLS
                const auto syms = sec.subspan(pos, subSize);
                size_t cur = 0;
                std::optional<PendingLocal> pending;
                while (cur + 4 <= syms.size()) {
                    u16 recLen = 0, recKind = 0;
                    readAt(syms, cur, recLen);
                    readAt(syms, cur + 2, recKind);
                    if (recLen < 2 || cur + 2u + recLen > syms.size())
                        break;
                    const auto payload = syms.subspan(cur + 4, recLen - 2u);
                    cur += 2u + recLen;

                    if (recKind == 0x1147u || recKind == 0x1146u || recKind == 0x1110u || recKind == 0x110Fu) {
                        // S_GPROC32_ID / S_LPROC32_ID / S_GPROC32 / S_LPROC32
                        pending.reset();
                        u32 codeSize = 0;
                        if (readAt(payload, 12, codeSize)) {
                            const auto procName = readCString(payload, 35);
                            constexpr std::string_view prefix = "easy_method_";
                            u32 handlerId = 0;
                            if (procName.starts_with(prefix) &&
                                parseHexU32(procName.substr(prefix.size()), handlerId)) {
                                info.handlerSizes[handlerId] = codeSize;
                            }
                        }
                    } else if (recKind == 0x113Eu) { // S_LOCAL
                        pending = parseEncodedLocalName(readCString(payload, 6));
                    } else if ((recKind == 0x1142u || recKind == 0x1144u) && pending) {
                        // S_DEFRANGE_FRAMEPOINTER_REL / S_DEFRANGE_FRAMEPOINTER_REL_FULL_SCOPE
                        i32 fpOffset = 0;
                        if (readAt(payload, 0, fpOffset)) {
                            // group: 2=(bp-off direct), 4=(bp+off direct), 5=(bp-off indirect), 6=(bp+off indirect)
                            const u32 group = pending->indirect
                                ? (fpOffset < 0 ? 5u : 6u)
                                : (fpOffset < 0 ? 2u : 4u);
                            const u32 absOffset = fpOffset < 0
                                ? static_cast<u32>(-static_cast<i64>(fpOffset))
                                : static_cast<u32>(fpOffset);
                            info.locals.push_back({pending->handler, pending->id, absOffset, pending->width, group});
                        }
                        pending.reset();
                    } else if (recKind == 0x1145u && pending) {
                        // S_DEFRANGE_REGISTER_REL (CV_REG_EBP = 22 on x86, CV_AMD64_RBP = 334 on x64)
                        u16 reg = 0;
                        i32 bpOffset = 0;
                        if (readAt(payload, 0, reg) && (reg == 22u || reg == 334u) && readAt(payload, 4, bpOffset)) {
                            const u32 group = pending->indirect
                                ? (bpOffset < 0 ? 5u : 6u)
                                : (bpOffset < 0 ? 2u : 4u);
                            const u32 absOffset = bpOffset < 0
                                ? static_cast<u32>(-static_cast<i64>(bpOffset))
                                : static_cast<u32>(bpOffset);
                            info.locals.push_back({pending->handler, pending->id, absOffset, pending->width, group});
                        }
                        pending.reset();
                    } else if (recKind == 0x114Fu || recKind == 0x0006u) { // S_PROC_ID_END / S_END
                        pending.reset();
                    }
                }
            }
            pos += (static_cast<size_t>(subSize) + 3u) & ~size_t{3};
        }
    }
    return info;
}

struct PeSection {
    char name[9]{};
    u32 virtualSize = 0;
    u32 virtualAddress = 0;
    u32 rawSize = 0;
    u32 rawPtr = 0;
};

struct PeView {
    std::span<const u8> bytes;
    u64 imageBase = 0;
    bool is64 = false;
    std::vector<PeSection> sections;

    std::optional<size_t> vaToOffset(u64 va) const {
        if (va < imageBase || va - imageBase > UINT32_MAX)
            return std::nullopt;
        const u32 rva = static_cast<u32>(va - imageBase);
        for (const auto &sec : sections) {
            const u32 span = std::max(sec.virtualSize, sec.rawSize);
            if (rva >= sec.virtualAddress && rva - sec.virtualAddress < span) {
                const u32 delta = rva - sec.virtualAddress;
                if (delta < sec.rawSize && sec.rawPtr <= bytes.size() && delta < bytes.size() - sec.rawPtr)
                    return static_cast<size_t>(sec.rawPtr + delta);
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    const PeSection *findSection(std::string_view target) const {
        for (const auto &sec : sections)
            if (std::string_view(sec.name) == target)
                return &sec;
        return nullptr;
    }
};

PeView parsePe(std::span<const u8> pe) {
    u16 mz = 0;
    u32 peOff = 0;
    if (!readAt(pe, 0, mz) || mz != 0x5A4Du || !readAt(pe, 0x3C, peOff))
        throw std::runtime_error("LLVM debug: invalid DOS header");
    u32 peSig = 0;
    u16 numSec = 0, optSize = 0, optMagic = 0;
    if (!readAt(pe, peOff, peSig) || peSig != 0x00004550u ||
        !readAt(pe, peOff + 6, numSec) || !readAt(pe, peOff + 20, optSize) ||
        !readAt(pe, peOff + 24, optMagic) || (optMagic != 0x010Bu && optMagic != 0x020Bu))
        throw std::runtime_error("LLVM debug: invalid PE header");
    PeView view{pe, 0, optMagic == 0x020Bu, {}};
    if (view.is64) {
        if (!readAt(pe, peOff + 24 + 24, view.imageBase))
            throw std::runtime_error("LLVM debug: missing PE32+ ImageBase");
    } else {
        u32 base32 = 0;
        if (!readAt(pe, peOff + 24 + 28, base32))
            throw std::runtime_error("LLVM debug: missing PE32 ImageBase");
        view.imageBase = base32;
    }
    const size_t shBase = static_cast<size_t>(peOff) + 24u + optSize;
    view.sections.reserve(numSec);
    for (u16 i = 0; i < numSec; ++i) {
        const size_t at = shBase + static_cast<size_t>(i) * 40u;
        if (at + 40u > pe.size())
            break;
        PeSection sec{};
        std::memcpy(sec.name, pe.data() + at, 8);
        sec.name[8] = '\0';
        readAt(pe, at + 8, sec.virtualSize);
        readAt(pe, at + 12, sec.virtualAddress);
        readAt(pe, at + 16, sec.rawSize);
        readAt(pe, at + 20, sec.rawPtr);
        view.sections.push_back(sec);
    }
    return view;
}

// Target-width .edbg structures matching LLVM IR layout on both x86 and x64
// regardless of whether easycl itself is built as 32-bit or 64-bit.
template <class Ptr>
struct EdbgHeaderT {
    u32 magic;
    u32 version;
    u32 handlerCount;
    u32 pointCount;
    u32 globalCount;
    Ptr handlers;
    Ptr points;
    Ptr globals;
};
template <class Ptr>
struct EdbgHandlerT {
    u32 handlerId;
    Ptr startAddr;
};
template <class Ptr>
struct EdbgPointT {
    u32 handlerId;
    u32 sourceOffset;
    Ptr codeAddr;
    u32 flags;
};
template <class Ptr>
struct EdbgGlobalT {
    u32 varId;
    u32 width;
    u32 group;
    Ptr addr;
};
static_assert(sizeof(EdbgHeaderT<u32>) == 32 && sizeof(EdbgHeaderT<u64>) == 48);
static_assert(sizeof(EdbgHandlerT<u32>) == 8 && sizeof(EdbgHandlerT<u64>) == 16);
static_assert(sizeof(EdbgPointT<u32>) == 16 && sizeof(EdbgPointT<u64>) == 24);
static_assert(sizeof(EdbgGlobalT<u32>) == 16 && sizeof(EdbgGlobalT<u64>) == 24);

struct HandlerRow { u32 id, startRva, size; };
struct PointRow { u32 handler, source, codeRva, flags; };

template <class Ptr>
void extractEdbgTables(const PeView &pe, const PeSection &edbg, const CodeViewInfo &cv,
                       std::vector<HandlerRow> &handlers,
                       std::vector<PointRow> &points,
                       std::vector<EncodedProgram::DebugVariableMeta> &variables) {
    using Header = EdbgHeaderT<Ptr>;
    using HandlerRec = EdbgHandlerT<Ptr>;
    using PointRec = EdbgPointT<Ptr>;
    using GlobalRec = EdbgGlobalT<Ptr>;

    std::optional<Header> header;
    for (size_t off = 0; off + sizeof(Header) <= edbg.rawSize; off += 4) {
        Header candidate{};
        if (readAt(pe.bytes, edbg.rawPtr + off, candidate) &&
            candidate.magic == EASY_DEBUG_SECTION_MAGIC &&
            candidate.version == EASY_DEBUG_SECTION_VERSION) {
            header = candidate;
            break;
        }
    }
    if (!header)
        throw std::runtime_error("LLVM debug: EasyDebugSectionHeader not found in .edbg");

    std::map<u32, size_t> handlerIndex;
    if (header->handlerCount > 0) {
        const auto tableOff = pe.vaToOffset(static_cast<u64>(header->handlers));
        if (!tableOff)
            throw std::runtime_error("LLVM debug: invalid .edbg handler table pointer");
        handlers.reserve(header->handlerCount);
        for (u32 i = 0; i < header->handlerCount; ++i) {
            HandlerRec rec{};
            if (!readAt(pe.bytes, *tableOff + static_cast<size_t>(i) * sizeof(rec), rec))
                throw std::runtime_error("LLVM debug: truncated handler table");
            const u64 va = static_cast<u64>(rec.startAddr);
            if (va < pe.imageBase || va - pe.imageBase > UINT32_MAX)
                throw std::runtime_error("LLVM debug: invalid handler address");
            const u32 startRva = static_cast<u32>(va - pe.imageBase);
            u32 codeSize = 0;
            if (auto it = cv.handlerSizes.find(rec.handlerId); it != cv.handlerSizes.end())
                codeSize = it->second;
            handlerIndex.emplace(rec.handlerId, handlers.size());
            handlers.push_back({rec.handlerId, startRva, codeSize});
        }
    }

    if (header->pointCount > 0) {
        const auto tableOff = pe.vaToOffset(static_cast<u64>(header->points));
        if (!tableOff)
            throw std::runtime_error("LLVM debug: invalid .edbg point table pointer");
        points.reserve(header->pointCount);
        for (u32 i = 0; i < header->pointCount; ++i) {
            PointRec rec{};
            if (!readAt(pe.bytes, *tableOff + static_cast<size_t>(i) * sizeof(rec), rec))
                throw std::runtime_error("LLVM debug: truncated point table");
            const u64 va = static_cast<u64>(rec.codeAddr);
            if (va < pe.imageBase || va - pe.imageBase > UINT32_MAX)
                continue; // 跳过被 LLVM 消除的不可达死代码基本块（blockaddress 折叠为常量 1）
            const u32 codeRva = static_cast<u32>(va - pe.imageBase);
            auto it = handlerIndex.find(rec.handlerId);
            if (it == handlerIndex.end())
                throw std::runtime_error("LLVM debug: point references unknown handler");
            auto &h = handlers[it->second];
            if (codeRva < h.startRva)
                throw std::runtime_error("LLVM debug: statement point precedes handler start");
            const u32 needed = (codeRva - h.startRva) + 16u;
            if (h.size < needed)
                h.size = needed;
            points.push_back({rec.handlerId, rec.sourceOffset, codeRva, rec.flags});
        }
    }

    for (auto &h : handlers) {
        if (h.size == 0)
            h.size = 1u;
    }

    if (header->globalCount > 0) {
        const auto tableOff = pe.vaToOffset(static_cast<u64>(header->globals));
        if (!tableOff)
            throw std::runtime_error("LLVM debug: invalid .edbg global table pointer");
        for (u32 i = 0; i < header->globalCount; ++i) {
            GlobalRec rec{};
            if (!readAt(pe.bytes, *tableOff + static_cast<size_t>(i) * sizeof(rec), rec))
                throw std::runtime_error("LLVM debug: truncated global table");
            const u64 va = static_cast<u64>(rec.addr);
            if (va >= pe.imageBase && va - pe.imageBase <= UINT32_MAX)
                variables.push_back({0u, rec.varId, static_cast<u32>(va - pe.imageBase), rec.width, rec.group});
        }
    }
}

} // namespace

edk::bytes BuildLlvmDebugPayload(const edk::bytes &objectBytes,
                                   const edk::bytes &peBytes,
                                   const EncodedProgram &program) {
    const auto cv = parseCoffCodeView({objectBytes.data(), objectBytes.size()});
    const auto pe = parsePe({peBytes.data(), peBytes.size()});
    const auto *edbg = pe.findSection(".edbg");
    if (!edbg || edbg->rawPtr > peBytes.size() || edbg->rawSize > peBytes.size() - edbg->rawPtr)
        throw std::runtime_error("LLVM debug: missing .edbg section in linked executable");

    std::vector<HandlerRow> handlers;
    std::vector<PointRow> points;
    std::vector<EncodedProgram::DebugVariableMeta> variables = program.debugVariables;
    variables.insert(variables.end(), cv.locals.begin(), cv.locals.end());
    if (pe.is64)
        extractEdbgTables<u64>(pe, *edbg, cv, handlers, points, variables);
    else
        extractEdbgTables<u32>(pe, *edbg, cv, handlers, points, variables);

    std::vector<u32> words;
    words.reserve(5u + handlers.size() * 3u + points.size() * 4u + variables.size() * 5u);
    words.push_back(source_debug::LlvmMapSignature);
    words.push_back(0u); // Zero legacy container bytes.
    words.push_back(static_cast<u32>(points.size()));
    words.push_back(static_cast<u32>(handlers.size()));
    for (const auto &h : handlers)
        words.insert(words.end(), {h.id, h.startRva, h.size});
    for (const auto &pt : points)
        words.insert(words.end(), {pt.handler, pt.source, pt.codeRva, pt.flags});
    words.push_back(static_cast<u32>(variables.size()));
    for (const auto &v : variables)
        words.insert(words.end(), {v.handler, v.id, v.offset, v.width, v.group});

    // The descriptor table is optional. Keep scalar-only maps byte-compatible.
    if (!program.debugFields.empty()) {
        words.push_back(static_cast<u32>(program.debugFields.size()));
        for (const auto &f : program.debugFields)
            words.insert(words.end(), {f.owner, f.id, f.type, f.offset, f.width, f.flags});
    }

    edk::bytes out(words.size() * sizeof(u32));
    std::memcpy(out.mutable_data(), words.data(), out.size());
    return out;
}

} // namespace easyc::codegen
