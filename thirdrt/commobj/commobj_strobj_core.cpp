#include "library.hpp"
#include "commobj_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <string_view>
#include <vector>

namespace edk_lib::commobj_lib {

namespace {

namespace abi = edk::abi;
using namespace commobj_detail;

[[nodiscard]] char* clone_text_or_null(const char* src, std::size_t n) noexcept {
    if (src == nullptr || n == 0u) {
        return nullptr;
    }
    return edk::host::clone_text(std::string_view(src, n));
}

} // namespace

// ============================================================================
// RapidString Core Commands (lifecycle, access, edit, search, replace, split)
// ============================================================================

void cmd_StrObj_Constructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        std::memset(raw, 0, kObjStorageBytes);
        auto* obj = new (std::nothrow) RapidStringObj();
        write_slot_ptr(raw, obj);
    } catch (...) {
    }
}

void cmd_StrObj_CopyConstructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* dst_raw = get_self_raw(args, argc);
        if (dst_raw == nullptr) {
            return;
        }
        void* src_raw = (argc >= 2) ? args[1].m_pCompoundData : nullptr;
        if (dst_raw == src_raw && read_slot_ptr<RapidStringObj>(dst_raw) != nullptr) {
            return;
        }
        const auto* src = read_slot_ptr<RapidStringObj>(src_raw);

        std::memset(dst_raw, 0, kObjStorageBytes);
        auto* dst = new (std::nothrow) RapidStringObj();
        if (dst != nullptr && src != nullptr && src->len > 0 && src->data != nullptr) {
            (void)dst->append_bytes(src->data, static_cast<std::size_t>(src->len));
        }
        write_slot_ptr(dst_raw, dst);
    } catch (...) {
    }
}

void cmd_StrObj_Destructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        auto* obj = read_slot_ptr<RapidStringObj>(raw);
        if (obj != nullptr) {
            delete obj;
            write_slot_ptr<RapidStringObj>(raw, nullptr);
        }
    } catch (...) {
    }
}

void cmd_StrObj_GetLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    const auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj != nullptr) {
        result->m_int = obj->len;
    }
}

void cmd_StrObj_GetText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pText = nullptr;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::int32_t avail = obj->len - idx;
        std::int32_t count = avail;
        if (has_arg(args, argc, 2)) {
            count = args[2].m_int;
            if (count <= 0) {
                return;
            }
            if (count > avail) {
                count = avail;
            }
        }

        result->m_pText = clone_text_or_null(
            reinterpret_cast<const char*>(obj->data + idx),
            static_cast<std::size_t>(count));
    } catch (...) {
        result->m_pText = nullptr;
    }
}

void cmd_StrObj_SetText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);

        // Build into temp only if any argument aliases obj itself; otherwise clear and append directly.
        bool self_ref = false;
        for (std::int32_t i = 1; i < argc; ++i) {
            const abi::data_type_t dt = args[i].m_dtDataType;
            const abi::data_type_t base_dt = dt & ~abi::dt_is_ary;
            if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib) ||
                (dt == abi::sdt_text && obj->is_aliased(args[i].m_pText, 1u))) {
                self_ref = true;
                break;
            }
        }

        if (self_ref) {
            RapidStringObj tmp;
            tmp.max_mem_len = obj->max_mem_len;
            bool ok = true;
            for (std::int32_t i = 1; i < argc; ++i) {
                ok = append_arg_to_str(tmp, args[i], self_lib) && ok;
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
            ok = append_arg_to_str(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_EmptyText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    obj->clear();
    result->m_bool = 1;
}

void cmd_StrObj_AppendData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = append_arg_to_str(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_InsertData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        RapidStringObj tmp;
        tmp.min_mem_len = 256;
        tmp.max_mem_len = obj->max_mem_len;
        bool ok = true;
        for (std::int32_t i = 2; i < argc; ++i) {
            ok = append_arg_to_str(tmp, args[i], self_lib) && ok;
        }
        if (tmp.len > 0) {
            ok = obj->insert_bytes_at(idx, tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_DeleteChars(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || argc < 3) {
        return;
    }

    const std::int32_t count = args[2].m_int;
    if (count == 0) {
        result->m_bool = 1;
        return;
    }

    const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
    if (idx < 0) {
        return;
    }

    const std::int32_t del = (count < 0) ? (obj->len - idx) : count;
    obj->erase_range(idx, del);
    result->m_bool = 1;
}

void cmd_StrObj_Find(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        const char* needle = args[1].m_pText;
        if (needle == nullptr || needle[0] == '\0') {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const bool case_sensitive = has_arg(args, argc, 3) ? (args[3].m_bool != 0) : true;
        const std::size_t nlen = std::strlen(needle);
        const std::size_t hit = find_bytes(
            obj->data, static_cast<std::size_t>(obj->len),
            static_cast<std::size_t>(idx),
            reinterpret_cast<const std::uint8_t*>(needle), nlen,
            case_sensitive);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_StrObj_FindReverse(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        const char* needle = args[1].m_pText;
        if (needle == nullptr || needle[0] == '\0') {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const bool case_sensitive = has_arg(args, argc, 3) ? (args[3].m_bool != 0) : true;
        const std::size_t nlen = std::strlen(needle);
        const std::size_t end_excl = static_cast<std::size_t>(idx) + 1u;
        const std::size_t hit = rfind_bytes(
            obj->data, end_excl,
            reinterpret_cast<const std::uint8_t*>(needle), nlen,
            case_sensitive);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_StrObj_ReplaceText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || argc < 3) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t rep_len = args[2].m_int;
        const char* rep_str = has_arg(args, argc, 3) ? args[3].m_pText : nullptr;
        const std::size_t ins_len = (rep_str != nullptr) ? std::strlen(rep_str) : 0u;

        // Resolve position once before mutating (fixes negative-pos re-resolution bug).
        if (rep_len == 0) {
            if (rep_str == nullptr) {
                result->m_bool = 1;
                return;
            }
            const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
            if (idx < 0) {
                return;
            }
            result->m_bool = obj->insert_bytes_at(idx, rep_str, ins_len) ? 1 : 0;
            return;
        }

        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }
        result->m_bool = obj->replace_range(idx, rep_len, rep_str, ins_len) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_ReplaceSubText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || !has_arg(args, argc, 1)) {
            return;
        }
        const char* old_str = args[1].m_pText;
        if (old_str == nullptr || old_str[0] == '\0') {
            return;
        }

        const char* new_str = has_arg(args, argc, 2) ? args[2].m_pText : nullptr;
        const std::int32_t raw_start = has_arg(args, argc, 3) ? args[3].m_int : 1;
        const std::int32_t max_count = has_arg(args, argc, 4) ? args[4].m_int : -1;
        const bool case_sensitive = has_arg(args, argc, 5) ? (args[5].m_bool != 0) : true;

        if (max_count == 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::span<const std::uint8_t> needle(
            reinterpret_cast<const std::uint8_t*>(old_str), std::strlen(old_str));
        const std::span<const std::uint8_t> rep = (new_str != nullptr)
            ? std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(new_str), std::strlen(new_str))
            : std::span<const std::uint8_t>{};

        result->m_int = replace_sub_impl(*obj, needle, rep, idx, max_count, case_sensitive);
    } catch (...) {
        result->m_int = 0;
    }
}

void cmd_StrObj_SplitText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pAryData = nullptr;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const std::int32_t max_count = has_arg(args, argc, 2) ? args[2].m_int : -1;
        if (max_count == 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const char* delim = ",";
        if (has_arg(args, argc, 1)) {
            delim = args[1].m_pText;
        }
        const std::size_t dlen = (delim != nullptr) ? std::strlen(delim) : 0u;

        const char* base = (obj->data != nullptr) ? reinterpret_cast<const char*>(obj->data) : "";
        const auto total_len = (obj->len > 0) ? static_cast<std::size_t>(obj->len) : 0u;

        std::vector<std::string_view> slices;
        if (dlen == 0u) {
            slices.emplace_back(base, total_len);
            result->m_pAryData = make_text_ary_slices(slices);
            return;
        }

        std::size_t pos = 0u;
        const auto* u_delim = reinterpret_cast<const std::uint8_t*>(delim);
        for (;;) {
            const std::size_t hit = (pos < total_len)
                ? find_bytes(obj->data, total_len, pos, u_delim, dlen, true)
                : edk::text::npos;
            if (hit == edk::text::npos) {
                slices.emplace_back(base + pos, total_len - pos);
                break;
            }
            slices.emplace_back(base + pos, hit - pos);
            if (max_count > 0 && static_cast<std::int32_t>(slices.size()) >= max_count) {
                break;
            }
            pos = hit + dlen;
            if (pos >= total_len) {
                break;
            }
        }
        result->m_pAryData = make_text_ary_slices(slices);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

} // namespace edk_lib::commobj_lib
