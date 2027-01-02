#include "library.hpp"
#include "commobj_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <span>
#include <string>
#include <vector>

namespace edk_lib::commobj_lib {

namespace {

namespace abi = edk::abi;
using namespace commobj_detail;

[[nodiscard]] abi::byte_t* clone_bin_or_null(const std::uint8_t* src, std::size_t n) noexcept {
    if (src == nullptr || n == 0u) {
        return nullptr;
    }
    return edk::host::clone_bin(std::span<const std::uint8_t>(src, n));
}

} // namespace

// ============================================================================
// RapidBinary Commands (22 commands)
// ============================================================================

void cmd_BinObj_Constructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        std::memset(raw, 0, kObjStorageBytes);
        auto* obj = new (std::nothrow) RapidBinaryObj();
        write_slot_ptr(raw, obj);
    } catch (...) {
    }
}

void cmd_BinObj_CopyConstructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* dst_raw = get_self_raw(args, argc);
        if (dst_raw == nullptr) {
            return;
        }
        void* src_raw = (argc >= 2) ? args[1].m_pCompoundData : nullptr;
        if (dst_raw == src_raw && read_slot_ptr<RapidBinaryObj>(dst_raw) != nullptr) {
            return;
        }
        const auto* src = read_slot_ptr<RapidBinaryObj>(src_raw);

        std::memset(dst_raw, 0, kObjStorageBytes);
        auto* dst = new (std::nothrow) RapidBinaryObj();
        if (dst != nullptr && src != nullptr && src->len > 0 && src->data != nullptr) {
            (void)dst->append_bytes(src->data, static_cast<std::size_t>(src->len));
        }
        write_slot_ptr(dst_raw, dst);
    } catch (...) {
    }
}

void cmd_BinObj_Destructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        auto* obj = read_slot_ptr<RapidBinaryObj>(raw);
        if (obj != nullptr) {
            delete obj;
            write_slot_ptr<RapidBinaryObj>(raw, nullptr);
        }
    } catch (...) {
    }
}

void cmd_BinObj_GetLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj != nullptr) {
        result->m_int = obj->len;
    }
}

void cmd_BinObj_GetData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pBin = nullptr;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::int32_t avail = obj->len - idx;
        std::int32_t out_len = avail;
        if (has_arg(args, argc, 2)) {
            const std::int32_t req = args[2].m_int;
            // Exact parity with original commobj.obj: only 0 <= req <= avail overrides avail
            // (req < 0 leaves out_len == avail; req == 0 returns nullptr).
            if (req >= 0 && req <= avail) {
                out_len = req;
            }
        }
        if (out_len <= 0) {
            return;
        }
        result->m_pBin = clone_bin_or_null(obj->data + idx, static_cast<std::size_t>(out_len));
    } catch (...) {
        result->m_pBin = nullptr;
    }
}

void cmd_BinObj_SetData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);

        bool self_ref = false;
        for (std::int32_t i = 1; i < argc; ++i) {
            const abi::data_type_t dt = args[i].m_dtDataType;
            const abi::data_type_t base_dt = dt & ~abi::dt_is_ary;
            if (is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib) ||
                (dt == abi::sdt_text && obj->is_aliased(args[i].m_pText, 1u))) {
                self_ref = true;
                break;
            }
        }

        if (self_ref) {
            RapidBinaryObj tmp;
            tmp.max_mem_len = obj->max_mem_len;
            bool ok = true;
            for (std::int32_t i = 1; i < argc; ++i) {
                ok = append_arg_to_bin(tmp, args[i], self_lib) && ok;
            }
            if (tmp.len > 0) {
                ok = obj->assign_bytes(tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
            } else {
                obj->clear();
            }
            result->m_bool = ok ? 1 : 0;
            return;
        }

        obj->clear();
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = append_arg_to_bin(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_Empty(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    obj->clear();
    result->m_bool = 1;
}

void cmd_BinObj_AppendData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = append_arg_to_bin(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_InsertData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 2) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        RapidBinaryObj tmp;
        tmp.min_mem_len = 256;
        tmp.max_mem_len = obj->max_mem_len;
        bool ok = true;
        for (std::int32_t i = 2; i < argc; ++i) {
            ok = append_arg_to_bin(tmp, args[i], self_lib) && ok;
        }
        if (tmp.len > 0) {
            ok = obj->insert_bytes_at(idx, tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_DeleteBytes(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr || argc < 3) {
        return;
    }

    const std::int32_t count = args[2].m_int;
    if (count == 0) {
        result->m_bool = 1;
        return;
    }
    if (count < 0) {
        return;
    }

    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(args[1].m_int));
    if (idx < 0) {
        return;
    }
    obj->erase_range(idx, count);
    result->m_bool = 1;
}

void cmd_BinObj_GetByte(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_byte = 0u;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 2) {
            return;
        }

        const std::int32_t raw_pos = args[1].m_int;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0 || obj->data == nullptr) {
            char msg_u8[256];
            std::snprintf(
                msg_u8, sizeof(msg_u8),
                "快速文本对象.取字节() 访问越界，不存在该字节！索引值为%d，总字节数为%d。",
                static_cast<int>(raw_pos),
                static_cast<int>(obj->len));
#ifdef _WIN32
            if (!edk::os::is_utf8_runtime()) {
                const auto u16 = edk::text::u8_to_u16(msg_u8);
                const std::wstring wmsg(u16.begin(), u16.end());
                const std::string acp_msg = edk::os::from_wide(wmsg);
                edk::host::report_error(acp_msg.empty() ? msg_u8 : acp_msg.c_str());
            } else {
                edk::host::report_error(msg_u8);
            }
#else
            edk::host::report_error(msg_u8);
#endif
            return;
        }

        result->m_byte = obj->data[idx];
    } catch (...) {
        result->m_byte = 0u;
    }
}

void cmd_BinObj_Find(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], get_self_lib_id(args, argc), needle) || needle.len == 0u) {
            return;
        }

        const std::size_t hit = find_bytes(
            obj->data, static_cast<std::size_t>(obj->len),
            static_cast<std::size_t>(idx),
            needle.ptr, needle.len, true);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_BinObj_FindReverse(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], get_self_lib_id(args, argc), needle) || needle.len == 0u) {
            return;
        }

        const std::size_t end_excl = static_cast<std::size_t>(idx) + 1u;
        const std::size_t hit = rfind_bytes(obj->data, end_excl, needle.ptr, needle.len, true);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_BinObj_ReplaceBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 3) {
            return;
        }

        const std::int32_t rep_len = args[2].m_int;
        if (rep_len <= 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(args[1].m_int));
        if (idx < 0) {
            return;
        }

        if (!has_arg(args, argc, 3)) {
            obj->erase_range(idx, rep_len);
            result->m_bool = 1;
            return;
        }

        ExtractedBytes rep;
        if (!extract_single_arg_bytes(args[3], get_self_lib_id(args, argc), rep)) {
            return;
        }
        if (rep.len == 0u) {
            obj->erase_range(idx, rep_len);
            result->m_bool = 1;
            return;
        }

        result->m_bool = obj->replace_range(idx, rep_len, rep.ptr, rep.len) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_ReplaceSubBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 3) ? args[3].m_int : 1;
        const std::int32_t max_count = has_arg(args, argc, 4) ? args[4].m_int : -1;
        if (max_count == 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], self_lib, needle) || needle.len == 0u) {
            return;
        }

        ExtractedBytes rep;
        if (has_arg(args, argc, 2)) {
            if (!extract_single_arg_bytes(args[2], self_lib, rep)) {
                return;
            }
        }

        result->m_int = replace_sub_impl(*obj, needle.span(), rep.span(), idx, max_count, true);
    } catch (...) {
        result->m_int = 0;
    }
}

void cmd_BinObj_SplitBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pAryData = nullptr;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const std::int32_t max_count = has_arg(args, argc, 2) ? args[2].m_int : -1;
        if (max_count == 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        static constexpr std::uint8_t kDefaultDelim = 0x00u;
        std::span<const std::uint8_t> delim(&kDefaultDelim, 1u);
        if (has_arg(args, argc, 1)) {
            delim = edk::bin_to_span(args[1].m_pBin);
        }

        const auto total_len = (obj->len > 0) ? static_cast<std::size_t>(obj->len) : 0u;
        std::vector<std::span<const std::uint8_t>> slices;

        if (delim.empty()) {
            slices.emplace_back(obj->data, total_len);
            result->m_pAryData = make_bin_ary_slices(slices);
            return;
        }

        std::size_t pos = 0u;
        for (;;) {
            const std::size_t hit = (pos < total_len)
                ? find_bytes(obj->data, total_len, pos, delim.data(), delim.size(), true)
                : edk::text::npos;
            if (hit == edk::text::npos) {
                slices.emplace_back(obj->data ? (obj->data + pos) : nullptr, total_len - pos);
                break;
            }
            slices.emplace_back(obj->data + pos, hit - pos);
            if (max_count > 0 && static_cast<std::int32_t>(slices.size()) >= max_count) {
                break;
            }
            pos = hit + delim.size();
            if (pos >= total_len) {
                break;
            }
        }
        result->m_pAryData = make_bin_ary_slices(slices);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

void cmd_BinObj_ReadFromFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = read_from_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_WriteToFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = write_to_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_GetBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_uintptr = 0u;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }

    const std::int32_t req = has_arg(args, argc, 1) ? args[1].m_int : obj->len;
    if (req < 0) {
        return;
    }
    if (req == 0) {
        result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
        return;
    }
    if (!obj->ensure_capacity(static_cast<std::size_t>(req), true)) {
        return;
    }
    result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
}

void cmd_BinObj_ReleaseBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (has_arg(args, argc, 1)) {
        const std::int32_t n = args[1].m_int;
        if (n <= 0 || obj->data == nullptr) {
            obj->len = 0;
        } else {
            obj->len = static_cast<std::int32_t>((std::min)(static_cast<std::size_t>(n), obj->cap));
        }
    }
    result->m_bool = 1;
}

void cmd_BinObj_SetMemLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    const std::int32_t new_min = has_arg(args, argc, 1) ? args[1].m_int : obj->min_mem_len;
    const std::int32_t new_max = has_arg(args, argc, 2) ? args[2].m_int : obj->max_mem_len;
    result->m_bool = obj->set_mem_length(new_min, new_max) ? 1 : 0;
}

void cmd_BinObj_SetMemGrowSize(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr || argc < 2) {
        return;
    }
    result->m_bool = obj->set_grow_size(args[1].m_int) ? 1 : 0;
}

} // namespace edk_lib::commobj_lib
