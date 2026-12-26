#pragma once

#include "ide_debug_session.hpp"
#include "edk/source_debug_values.hpp"
#include "edk/abi.hpp"

#include <algorithm>
#include <type_traits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "edk/dynamic_runtime_abi.h"
#endif
#include <charconv>
#include <cmath>
#include <cstring>

namespace easycore_ide::core::detail {
namespace values = easyc::source_debug::values;
using Scalar = edk::abi::SystemDataType;

inline uint32_t scalar_width(uint32_t type, uint32_t pointer_size) {
    switch (static_cast<Scalar>(type)) {
        case Scalar::Byte: return 1;
        case Scalar::Short: case Scalar::UInt16: return 2;
        case Scalar::Int: case Scalar::UInt32: case Scalar::Float: case Scalar::Bool: return 4;
        case Scalar::Int64: case Scalar::UInt64: case Scalar::Double: case Scalar::DateTime: return 8;
        case Scalar::PlatformInt: case Scalar::PlatformUInt: case Scalar::Text: return pointer_size;
        default: return 0;
    }
}

template<class T>
bool parse_number_bytes(std::string_view input, std::string& out) {
    if (input.starts_with('+')) {
        input.remove_prefix(1);
        if (input.starts_with('-')) return false;
    }
    if (input.empty()) return false;
    T value{};
    const auto end = input.data() + input.size();
    const auto parsed = std::from_chars(input.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return false;
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(value)) return false;
    }
    out.assign(reinterpret_cast<const char*>(&value), sizeof(value));
    return true;
}

// UI text is converted once, using target width. Reject overflow instead of
// narrowing through the expression evaluator's floating point representation.
inline bool parse_edit(const DebugVariableSnapshot& var, std::string_view input, std::string& bytes) {
    if (var.type_id == edk::abi::sdt_text) {
        if (input.size() > values::MaxText || input.find('\0') != std::string_view::npos) return false;
        bytes.assign(input);
        return true;
    }
    while (!input.empty() && input.front() == ' ') input.remove_prefix(1);
    while (!input.empty() && input.back() == ' ') input.remove_suffix(1);
    switch (static_cast<Scalar>(var.type_id)) {
        case Scalar::Byte: return parse_number_bytes<uint8_t>(input, bytes);
        case Scalar::Short: return parse_number_bytes<int16_t>(input, bytes);
        case Scalar::UInt16: return parse_number_bytes<uint16_t>(input, bytes);
        case Scalar::Int: return parse_number_bytes<int32_t>(input, bytes);
        case Scalar::UInt32: return parse_number_bytes<uint32_t>(input, bytes);
        case Scalar::Int64: return parse_number_bytes<int64_t>(input, bytes);
        case Scalar::UInt64: return parse_number_bytes<uint64_t>(input, bytes);
        case Scalar::PlatformInt: return var.width == 4 ? parse_number_bytes<int32_t>(input, bytes)
                                                        : parse_number_bytes<int64_t>(input, bytes);
        case Scalar::PlatformUInt: return var.width == 4 ? parse_number_bytes<uint32_t>(input, bytes)
                                                         : parse_number_bytes<uint64_t>(input, bytes);
        case Scalar::Float: return parse_number_bytes<float>(input, bytes);
        case Scalar::Double: return parse_number_bytes<double>(input, bytes);
        case Scalar::Bool:
            if (input == "真" || input == "true" || input == "1") return parse_number_bytes<int32_t>("1", bytes);
            if (input == "假" || input == "false" || input == "0") return parse_number_bytes<int32_t>("0", bytes);
            return false;
        default: return false;
    }
}

#ifdef _WIN32
// The target supplies ERT allocations. Keep this adapter for one stop only:
// once execution resumes the program can free or reassign every live slot.
template<size_t PtrWidth = 4>
struct WindowsMemory {
    static constexpr size_t pointer_width = PtrWidth;
    static_assert(PtrWidth == 4 || PtrWidth == 8);
    HANDLE process;
    eobjparse::text::Charset charset;
    uint64_t pool_address = 0;
    uint32_t owner_thread = 0;
    uint64_t release_frame = 0;
    const char* error = nullptr;
    bool invalid_pool = false;
    struct Replacement { uint64_t slot; uint64_t buffer; };
    Replacement replacements[EASY_DEBUG_TEXT_SLOTS]{};

    static constexpr bool valid_address(uint64_t at) noexcept {
        if constexpr (PtrWidth == 4) return at != 0 && at <= UINT32_MAX;
        else return at != 0;
    }

    bool read(uint64_t at, void* out, size_t n) const {
        SIZE_T got = 0;
        return valid_address(at) && ::ReadProcessMemory(process,
            reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), out, n, &got) && got == n;
    }
    bool write(uint64_t at, const void* data, size_t n) const {
        if (!valid_address(at)) return false;
        auto ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(at));
        MEMORY_BASIC_INFORMATION info{};
        SIZE_T wrote = 0;
        return ::VirtualQueryEx(process, ptr, &info, sizeof(info)) &&
               info.Protect == PAGE_READWRITE &&
               ::WriteProcessMemory(process, ptr, data, n, &wrote) && wrote == n;
    }
    bool read_text(uint64_t at, std::string& text, size_t limit, bool& truncated) const {
        std::string raw;
        while (raw.size() <= limit) {
            const auto address = at + raw.size();
            char block[128];
            const auto count = std::min<size_t>(sizeof(block), 4096 - address % 4096);
            if (!read(address, block, count)) return false;
            const auto end = std::find(block, block + count, '\0');
            raw.append(block, end);
            if (end != block + count) break;
        }
        text = eobjparse::text::DecodeToUtf8(raw, charset);
        if (text.size() > limit) {
            truncated = true;
            while (limit && (text[limit] & 0xc0) == 0x80) --limit;
            text.resize(limit);
        }
        return true;
    }
    bool replace_text(uint64_t slot, const std::string& input) {
        static_assert(EASY_DEBUG_TEXT_CAPACITY == values::MaxText + 1);
        const auto bytes = eobjparse::text::EncodeFromUtf8(input, charset);
        if (bytes.size() >= EASY_DEBUG_TEXT_CAPACITY ||
            eobjparse::text::DecodeToUtf8(bytes, charset) != input) return false;
        uint64_t ptr = 0;
        if (!read(slot, &ptr, PtrWidth)) return false;
        if (!pool_address) {
            // Previously built images have no allocator handshake.
            if (!ptr) return bytes.empty();
            std::string old(bytes.size(), '\0');
            if (!old.empty() && (!read(ptr, old.data(), old.size()) || old.find('\0') != std::string::npos))
                return false;
            return write(ptr, bytes.c_str(), bytes.size() + 1);
        }
        // Edits to the same variable reuse its new allocation, even after
        // clearing the text or closing and reopening its parent row.
        for (const auto& replacement : replacements) {
            if (replacement.slot == slot && replacement.buffer == ptr)
                return write(ptr, bytes.c_str(), bytes.size() + 1);
        }
        EasyDebugTextPool pool{};
        if (!read(pool_address, &pool, sizeof(pool)) || pool.magic != EASY_DEBUG_TEXT_MAGIC) {
            error = "调试文本缓冲区不可用，请重新编译后调试。";
            return false;
        }
        if (pool.pending >= EASY_DEBUG_TEXT_SLOTS) {
            error = "文本缓冲区已用完或正在回收，请在调用返回或单步后重试。";
            return false;
        }
        if (ptr) {
            MEMORY_BASIC_INFORMATION info{};
            if (!::VirtualQueryEx(process, reinterpret_cast<const void*>(static_cast<uintptr_t>(ptr)),
                                  &info, sizeof(info)) || info.Type != MEM_PRIVATE || info.Protect != PAGE_READWRITE) {
                error = "原文本不在可写的运行时堆中，无法替换。";
                return false;
            }
        }
        const auto index = pool.pending;
        const uint64_t fresh = pool.buffers[index];
        if (!valid_address(fresh) || fresh == ptr || !write(fresh, bytes.c_str(), bytes.size() + 1)) return false;

        // All target threads are stopped. Hand ownership of the old string
        // back to ERT and switch the slot. Roll back before allowing resume
        // if either write fails, so no value can have two owners.
        const auto original = pool;
        pool.buffers[index] = ptr;
        pool.owner_thread[index] = owner_thread;
        pool.release_frame[index] = release_frame;
        ++pool.pending;
        if (!write(pool_address, &pool, sizeof(pool)) || !write(slot, &fresh, PtrWidth)) {
            invalid_pool = !write(pool_address, &original, sizeof(original));
            return false;
        }
        replacements[index] = {slot, fresh};
        return true;
    }
};
#endif
} // namespace easycore_ide::core::detail
