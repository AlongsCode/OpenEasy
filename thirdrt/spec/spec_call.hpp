#pragma once

#include "library.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <mmsystem.h>
#endif

namespace edk_lib::spec {

namespace detail {

enum class call_ret_kind : std::uint8_t {
    integer = 0,
    f32 = 1,
    f64 = 2,
};

[[nodiscard]] inline call_ret_kind classify_return_kind(edk::abi::data_type_t raw_dt) noexcept {
    if (raw_dt == edk::abi::sdt_null) {
        return call_ret_kind::integer;
    }
    const auto dt = raw_dt & ~edk::abi::dt_is_var;
    if (dt == edk::abi::sdt_float) {
        return call_ret_kind::f32;
    }
    if (dt == edk::abi::sdt_double || dt == edk::abi::sdt_date_time) {
        return call_ret_kind::f64;
    }
    return call_ret_kind::integer;
}

[[nodiscard]] inline bool resolve_callable_address(
    const edk::abi::mdata_inf& arg, std::uintptr_t& out_addr) noexcept {
    out_addr = 0u;
    switch (arg.m_dtDataType) {
    case edk::abi::sdt_sub_ptr:
        out_addr = arg.m_dwSubCodeAdr;
        break;
    case edk::abi::sdt_int:
    case edk::abi::sdt_uint32:
        out_addr = static_cast<std::uintptr_t>(arg.m_uint);
        break;
    case edk::abi::sdt_int_ptr:
        out_addr = static_cast<std::uintptr_t>(arg.m_intptr);
        break;
    case edk::abi::sdt_ptr:
        out_addr = arg.m_uintptr;
        break;
    case edk::abi::sdt_int64:
    case edk::abi::sdt_uint64:
        if constexpr (sizeof(void*) == 8) {
            out_addr = static_cast<std::uintptr_t>(arg.m_uint64);
            break;
        }
        return false;
    default:
        return false;
    }
    return out_addr != 0u;
}

inline void write_call_return(
    edk::abi::mdata_inf& ret_var,
    std::uint64_t ret_int,
    float ret_f32,
    double ret_f64) noexcept {
    if (ret_var.m_dtDataType == edk::abi::sdt_null) {
        return;
    }
    const auto dt = ret_var.m_dtDataType & ~edk::abi::dt_is_var;
    switch (dt) {
    case edk::abi::sdt_byte:
        if (ret_var.m_pByte) {
            *ret_var.m_pByte = static_cast<edk::abi::byte_t>(ret_int & 0xFFu);
        }
        break;
    case edk::abi::sdt_short:
        if (ret_var.m_pShort) {
            *ret_var.m_pShort = static_cast<std::int16_t>(ret_int & 0xFFFFu);
        }
        break;
    case edk::abi::sdt_uint16:
        if (ret_var.m_pUInt16) {
            *ret_var.m_pUInt16 = static_cast<std::uint16_t>(ret_int & 0xFFFFu);
        }
        break;
    case edk::abi::sdt_int:
        if (ret_var.m_pInt) {
            *ret_var.m_pInt = static_cast<std::int32_t>(ret_int & 0xFFFFFFFFu);
        }
        break;
    case edk::abi::sdt_uint32:
        if (ret_var.m_pUInt) {
            *ret_var.m_pUInt = static_cast<std::uint32_t>(ret_int & 0xFFFFFFFFu);
        }
        break;
    case edk::abi::sdt_int64:
        if (ret_var.m_pInt64) {
            *ret_var.m_pInt64 = static_cast<std::int64_t>(ret_int);
        }
        break;
    case edk::abi::sdt_uint64:
        if (ret_var.m_pUInt64) {
            *ret_var.m_pUInt64 = ret_int;
        }
        break;
    case edk::abi::sdt_int_ptr:
        if (ret_var.m_pIntptr) {
            *ret_var.m_pIntptr = static_cast<std::intptr_t>(ret_int);
        }
        break;
    case edk::abi::sdt_ptr:
        if (ret_var.m_pUintptr) {
            *ret_var.m_pUintptr = static_cast<std::uintptr_t>(ret_int);
        }
        break;
    case edk::abi::sdt_sub_ptr:
        if (ret_var.m_pdwSubCodeAdr) {
            *ret_var.m_pdwSubCodeAdr = static_cast<std::uintptr_t>(ret_int);
        }
        break;
    case edk::abi::sdt_bool:
        if (ret_var.m_pBool) {
            *ret_var.m_pBool = (static_cast<std::uint32_t>(ret_int & 0xFFFFFFFFu) != 0u) ? 1 : 0;
        }
        break;
    case edk::abi::sdt_float:
        if (ret_var.m_pFloat) {
            *ret_var.m_pFloat = ret_f32;
        }
        break;
    case edk::abi::sdt_double:
        if (ret_var.m_pDouble) {
            *ret_var.m_pDouble = ret_f64;
        }
        break;
    case edk::abi::sdt_date_time:
        if (ret_var.m_pDate) {
            *ret_var.m_pDate = ret_f64;
        }
        break;
    case edk::abi::sdt_text:
        if (ret_var.m_ppText) {
            const auto* returned = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(ret_int));
            char* cloned = (returned && *returned != '\0')
                ? edk::host::clone_text(returned)
                : nullptr;
            char* old_ptr = *ret_var.m_ppText;
            *ret_var.m_ppText = cloned;
            if (old_ptr) {
                edk::host::free(old_ptr);
            }
        }
        break;
    case edk::abi::sdt_bin:
        // Original spec.fne does not interpret raw return pointers as SDT_BIN headers.
        break;
    default:
        break;
    }
}

#if defined(_M_IX86) || defined(__i386__)

struct x86_call_result {
    std::uint32_t eax = 0;
    std::uint32_t edx = 0;
    double fpu = 0.0;
};

#if defined(_MSC_VER)
__declspec(noinline) inline void invoke_stdcall_x86(
    std::uintptr_t fn_addr,
    const std::uint32_t* words,
    std::size_t word_count,
    bool capture_fpu,
    x86_call_result* out) noexcept {
    std::uint32_t res_eax = 0;
    std::uint32_t res_edx = 0;
    double res_fpu = 0.0;
    const std::uint32_t want_fpu = capture_fpu ? 1u : 0u;
    __asm {
        push ebx
        push esi
        push edi

        mov esi, esp
        mov ecx, word_count
        test ecx, ecx
        jz do_call
        mov edx, words
        lea edx, [edx + ecx*4]
    push_loop:
        sub edx, 4
        push dword ptr [edx]
        dec ecx
        jnz push_loop
    do_call:
        mov eax, fn_addr
        call eax
        mov esp, esi
        mov res_eax, eax
        mov res_edx, edx
        mov ecx, want_fpu
        test ecx, ecx
        jz skip_fpu
        fstp qword ptr [res_fpu]
    skip_fpu:
        pop edi
        pop esi
        pop ebx
    }
    out->eax = res_eax;
    out->edx = res_edx;
    out->fpu = res_fpu;
}
#else
__attribute__((noinline)) inline void invoke_stdcall_x86(
    std::uintptr_t fn_addr,
    const std::uint32_t* words,
    std::size_t word_count,
    bool capture_fpu,
    x86_call_result* out) noexcept {
    double res_fpu = 0.0;
    std::uintptr_t fn_eax = fn_addr;
    const std::uint32_t* arr_edx = words;
    std::uint32_t cnt_ecx = static_cast<std::uint32_t>(word_count);
    double* fpu_edi = capture_fpu ? &res_fpu : nullptr;
    __asm__ __volatile__(
        "movl %%esp, %%esi\n\t"
        "andl $-16, %%esp\n\t"
        "testl %%ecx, %%ecx\n\t"
        "jz 2f\n\t"
        "subl $16, %%esp\n\t"
        "testl $1, %%ecx\n\t"
        "jz 4f\n\t"
        "addl $4, %%esp\n\t"
        "4:\n\t"
        "testl $2, %%ecx\n\t"
        "jz 5f\n\t"
        "addl $8, %%esp\n\t"
        "5:\n\t"
        "leal (%%edx, %%ecx, 4), %%edx\n\t"
        "1:\n\t"
        "subl $4, %%edx\n\t"
        "pushl (%%edx)\n\t"
        "decl %%ecx\n\t"
        "jnz 1b\n\t"
        "2:\n\t"
        "call *%%eax\n\t"
        "movl %%esi, %%esp\n\t"
        "testl %%edi, %%edi\n\t"
        "jz 3f\n\t"
        "fstpl (%%edi)\n\t"
        "3:\n\t"
        : "+a"(fn_eax), "+d"(arr_edx), "+c"(cnt_ecx), "+D"(fpu_edi), "=m"(res_fpu)
        :
        : "esi", "memory", "cc", "st");
    out->eax = static_cast<std::uint32_t>(fn_eax);
    out->edx = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(arr_edx));
    out->fpu = res_fpu;
}
#endif

inline bool invoke_dynamic_call(
    std::uintptr_t fn_addr,
    const edk::abi::mdata_inf* extra_args,
    std::int32_t extra_count,
    edk::abi::mdata_inf* ret_var) noexcept {
    std::array<std::uint32_t, 64> stack_buf{};
    std::vector<std::uint32_t> heap_buf;
    std::size_t word_count = 0;

    auto push_word = [&](std::uint32_t w) {
        if (heap_buf.empty() && word_count < stack_buf.size()) {
            stack_buf[word_count++] = w;
            return;
        }
        if (heap_buf.empty()) {
            heap_buf.assign(stack_buf.begin(), stack_buf.begin() + static_cast<std::ptrdiff_t>(word_count));
        }
        heap_buf.push_back(w);
        ++word_count;
    };

    try {
        for (std::int32_t i = 0; i < extra_count; ++i) {
            const auto& arg = extra_args[i];
            switch (arg.m_dtDataType) {
            case edk::abi::sdt_byte:
                push_word(static_cast<std::uint32_t>(arg.m_byte));
                break;
            case edk::abi::sdt_short:
                push_word(static_cast<std::uint32_t>(static_cast<std::int32_t>(arg.m_short)));
                break;
            case edk::abi::sdt_uint16:
                push_word(static_cast<std::uint32_t>(arg.m_uint16));
                break;
            case edk::abi::sdt_bool:
                push_word(arg.m_bool != 0 ? 1u : 0u);
                break;
            case edk::abi::sdt_float:
                push_word(std::bit_cast<std::uint32_t>(arg.m_float));
                break;
            case edk::abi::sdt_int64:
            case edk::abi::sdt_uint64:
            case edk::abi::sdt_double:
            case edk::abi::sdt_date_time: {
                std::uint64_t bits = 0;
                std::memcpy(&bits, &arg.m_uint64, sizeof(bits));
                push_word(static_cast<std::uint32_t>(bits & 0xFFFFFFFFu));
                push_word(static_cast<std::uint32_t>(bits >> 32));
                break;
            }
            case edk::abi::sdt_bin:
                if (arg.m_pBin) {
                    push_word(static_cast<std::uint32_t>(
                        reinterpret_cast<std::uintptr_t>(arg.m_pBin + 2 * sizeof(std::int32_t))));
                } else {
                    push_word(0u);
                }
                break;
            case edk::abi::sdt_null:
            case edk::abi::sdt_statement:
                push_word(0u);
                break;
            default:
                push_word(arg.m_uint);
                break;
            }
        }
    } catch (...) {
        return false;
    }

    const call_ret_kind rkind = ret_var ? classify_return_kind(ret_var->m_dtDataType) : call_ret_kind::integer;
    const bool capture_fpu = (rkind == call_ret_kind::f32 || rkind == call_ret_kind::f64);
    const std::uint32_t* words_ptr = heap_buf.empty() ? stack_buf.data() : heap_buf.data();

    x86_call_result res{};
    invoke_stdcall_x86(fn_addr, words_ptr, word_count, capture_fpu, &res);

    if (ret_var && ret_var->m_dtDataType != edk::abi::sdt_null) {
        const std::uint64_t ret_u64 =
            (static_cast<std::uint64_t>(res.edx) << 32) | static_cast<std::uint64_t>(res.eax);
        write_call_return(*ret_var, ret_u64, static_cast<float>(res.fpu), res.fpu);
    }
    return true;
}

#elif defined(_M_X64) || defined(__x86_64__)

inline constexpr std::int32_t kMaxX64Args = 16;

struct x64_arg_slot {
    std::uint64_t bits = 0;
    bool is_fp = false;
};

[[nodiscard]] inline x64_arg_slot pack_x64_arg(const edk::abi::mdata_inf& arg) noexcept {
    switch (arg.m_dtDataType) {
    case edk::abi::sdt_byte:
        return {static_cast<std::uint64_t>(arg.m_byte), false};
    case edk::abi::sdt_short:
        return {static_cast<std::uint64_t>(static_cast<std::int64_t>(arg.m_short)), false};
    case edk::abi::sdt_uint16:
        return {static_cast<std::uint64_t>(arg.m_uint16), false};
    case edk::abi::sdt_int:
        return {static_cast<std::uint64_t>(static_cast<std::int64_t>(arg.m_int)), false};
    case edk::abi::sdt_uint32:
        return {static_cast<std::uint64_t>(arg.m_uint), false};
    case edk::abi::sdt_int64:
        return {static_cast<std::uint64_t>(arg.m_int64), false};
    case edk::abi::sdt_uint64:
        return {arg.m_uint64, false};
    case edk::abi::sdt_int_ptr:
        return {static_cast<std::uint64_t>(arg.m_intptr), false};
    case edk::abi::sdt_ptr:
        return {static_cast<std::uint64_t>(arg.m_uintptr), false};
    case edk::abi::sdt_bool:
        return {arg.m_bool != 0 ? 1ULL : 0ULL, false};
    case edk::abi::sdt_float:
        return {static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(arg.m_float)), true};
    case edk::abi::sdt_double:
    case edk::abi::sdt_date_time: {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &arg.m_double, sizeof(bits));
        return {bits, true};
    }
    case edk::abi::sdt_text:
        return {static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(arg.m_pText)), false};
    case edk::abi::sdt_bin:
        if (arg.m_pBin) {
            return {static_cast<std::uint64_t>(
                        reinterpret_cast<std::uintptr_t>(arg.m_pBin + 2 * sizeof(std::int32_t))),
                    false};
        }
        return {0ULL, false};
    case edk::abi::sdt_sub_ptr:
        return {static_cast<std::uint64_t>(arg.m_dwSubCodeAdr), false};
    case edk::abi::sdt_null:
    case edk::abi::sdt_statement:
        return {0ULL, false};
    default:
        return {static_cast<std::uint64_t>(arg.m_uintptr), false};
    }
}

#ifdef _WIN32

template <typename Ret, bool F0, bool F1, bool F2, bool F3>
inline Ret dispatch_win64_exact(
    std::uintptr_t fn_addr, const std::array<std::uint64_t, kMaxX64Args>& v) noexcept {
    using A0 = std::conditional_t<F0, double, std::uint64_t>;
    using A1 = std::conditional_t<F1, double, std::uint64_t>;
    using A2 = std::conditional_t<F2, double, std::uint64_t>;
    using A3 = std::conditional_t<F3, double, std::uint64_t>;
    using Fn = Ret (*)(
        A0, A1, A2, A3,
        std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
        std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
        std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
    auto conv = []<typename T>(std::uint64_t raw) noexcept -> T {
        if constexpr (std::is_same_v<T, double>) {
            return std::bit_cast<double>(raw);
        } else {
            return raw;
        }
    };
    auto fn = reinterpret_cast<Fn>(fn_addr);
    return fn(
        conv.template operator()<A0>(v[0]),
        conv.template operator()<A1>(v[1]),
        conv.template operator()<A2>(v[2]),
        conv.template operator()<A3>(v[3]),
        v[4], v[5], v[6], v[7],
        v[8], v[9], v[10], v[11],
        v[12], v[13], v[14], v[15]);
}

template <typename Ret>
inline Ret dispatch_win64(
    std::uintptr_t fn_addr,
    const std::array<std::uint64_t, kMaxX64Args>& v,
    unsigned fp_mask) noexcept {
    switch (fp_mask & 0xFu) {
    case 0x0u: return dispatch_win64_exact<Ret, false, false, false, false>(fn_addr, v);
    case 0x1u: return dispatch_win64_exact<Ret, true,  false, false, false>(fn_addr, v);
    case 0x2u: return dispatch_win64_exact<Ret, false, true,  false, false>(fn_addr, v);
    case 0x3u: return dispatch_win64_exact<Ret, true,  true,  false, false>(fn_addr, v);
    case 0x4u: return dispatch_win64_exact<Ret, false, false, true,  false>(fn_addr, v);
    case 0x5u: return dispatch_win64_exact<Ret, true,  false, true,  false>(fn_addr, v);
    case 0x6u: return dispatch_win64_exact<Ret, false, true,  true,  false>(fn_addr, v);
    case 0x7u: return dispatch_win64_exact<Ret, true,  true,  true,  false>(fn_addr, v);
    case 0x8u: return dispatch_win64_exact<Ret, false, false, false, true >(fn_addr, v);
    case 0x9u: return dispatch_win64_exact<Ret, true,  false, false, true >(fn_addr, v);
    case 0xAu: return dispatch_win64_exact<Ret, false, true,  false, true >(fn_addr, v);
    case 0xBu: return dispatch_win64_exact<Ret, true,  true,  false, true >(fn_addr, v);
    case 0xCu: return dispatch_win64_exact<Ret, false, false, true,  true >(fn_addr, v);
    case 0xDu: return dispatch_win64_exact<Ret, true,  false, true,  true >(fn_addr, v);
    case 0xEu: return dispatch_win64_exact<Ret, false, true,  true,  true >(fn_addr, v);
    case 0xFu: return dispatch_win64_exact<Ret, true,  true,  true,  true >(fn_addr, v);
    default:   return dispatch_win64_exact<Ret, false, false, false, false>(fn_addr, v);
    }
}

inline bool invoke_dynamic_call(
    std::uintptr_t fn_addr,
    const edk::abi::mdata_inf* extra_args,
    std::int32_t extra_count,
    edk::abi::mdata_inf* ret_var) noexcept {
    if (extra_count > kMaxX64Args) {
        return false;
    }
    std::array<std::uint64_t, kMaxX64Args> vals{};
    unsigned fp_mask = 0u;
    for (std::int32_t i = 0; i < extra_count; ++i) {
        const auto slot = pack_x64_arg(extra_args[i]);
        vals[static_cast<std::size_t>(i)] = slot.bits;
        if (i < 4 && slot.is_fp) {
            fp_mask |= (1u << static_cast<unsigned>(i));
        }
    }

    const call_ret_kind rkind = ret_var ? classify_return_kind(ret_var->m_dtDataType) : call_ret_kind::integer;
    std::uint64_t ret_i = 0;
    float ret_f32 = 0.0f;
    double ret_f64 = 0.0;
    switch (rkind) {
    case call_ret_kind::f32:
        ret_f32 = dispatch_win64<float>(fn_addr, vals, fp_mask);
        break;
    case call_ret_kind::f64:
        ret_f64 = dispatch_win64<double>(fn_addr, vals, fp_mask);
        break;
    default:
        ret_i = dispatch_win64<std::uint64_t>(fn_addr, vals, fp_mask);
        break;
    }

    if (ret_var && ret_var->m_dtDataType != edk::abi::sdt_null) {
        write_call_return(*ret_var, ret_i, ret_f32, ret_f64);
    }
    return true;
}

#else // Linux / System V AMD64 ABI

template <typename Ret>
inline Ret dispatch_sysv64(
    std::uintptr_t fn_addr,
    const std::array<std::uint64_t, 6>& ints,
    const std::array<double, 8>& fps,
    const std::array<std::uint64_t, 10>& spills) noexcept {
    using Fn = Ret (*)(
        std::uint64_t, std::uint64_t, std::uint64_t,
        std::uint64_t, std::uint64_t, std::uint64_t,
        double, double, double, double,
        double, double, double, double,
        std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
        std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
    auto fn = reinterpret_cast<Fn>(fn_addr);
    return fn(
        ints[0], ints[1], ints[2], ints[3], ints[4], ints[5],
        fps[0], fps[1], fps[2], fps[3], fps[4], fps[5], fps[6], fps[7],
        spills[0], spills[1], spills[2], spills[3], spills[4],
        spills[5], spills[6], spills[7], spills[8], spills[9]);
}

inline bool invoke_dynamic_call(
    std::uintptr_t fn_addr,
    const edk::abi::mdata_inf* extra_args,
    std::int32_t extra_count,
    edk::abi::mdata_inf* ret_var) noexcept {
    if (extra_count > kMaxX64Args) {
        return false;
    }
    std::array<std::uint64_t, 6> ints{};
    std::array<double, 8> fps{};
    std::array<std::uint64_t, 10> spills{};
    std::size_t int_idx = 0;
    std::size_t fp_idx = 0;
    std::size_t spill_idx = 0;

    for (std::int32_t i = 0; i < extra_count; ++i) {
        const auto slot = pack_x64_arg(extra_args[i]);
        if (slot.is_fp) {
            if (fp_idx < fps.size()) {
                fps[fp_idx++] = std::bit_cast<double>(slot.bits);
            } else if (spill_idx < spills.size()) {
                spills[spill_idx++] = slot.bits;
            } else {
                return false;
            }
        } else {
            if (int_idx < ints.size()) {
                ints[int_idx++] = slot.bits;
            } else if (spill_idx < spills.size()) {
                spills[spill_idx++] = slot.bits;
            } else {
                return false;
            }
        }
    }

    const call_ret_kind rkind = ret_var ? classify_return_kind(ret_var->m_dtDataType) : call_ret_kind::integer;
    std::uint64_t ret_i = 0;
    float ret_f32 = 0.0f;
    double ret_f64 = 0.0;
    switch (rkind) {
    case call_ret_kind::f32:
        ret_f32 = dispatch_sysv64<float>(fn_addr, ints, fps, spills);
        break;
    case call_ret_kind::f64:
        ret_f64 = dispatch_sysv64<double>(fn_addr, ints, fps, spills);
        break;
    default:
        ret_i = dispatch_sysv64<std::uint64_t>(fn_addr, ints, fps, spills);
        break;
    }

    if (ret_var && ret_var->m_dtDataType != edk::abi::sdt_null) {
        write_call_return(*ret_var, ret_i, ret_f32, ret_f64);
    }
    return true;
}

#endif // _WIN32 vs SysV AMD64

#else
inline bool invoke_dynamic_call(
    std::uintptr_t, const edk::abi::mdata_inf*, std::int32_t, edk::abi::mdata_inf*) noexcept {
    return false;
}
#endif

// Core CallFunction routine shared by Cmd 6, Cmd 8, and Cmd 15.
// args layout: [0]=sub_ptr_or_addr, [1]=reserved, [2]=ret_var, [3..]=extra_args
inline bool call_function_impl(edk::abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return false;
    }
    std::uintptr_t fn_addr = 0u;
    if (!resolve_callable_address(args[0], fn_addr)) {
        return false;
    }

    edk::abi::mdata_inf* ret_var = (argc >= 3) ? &args[2] : nullptr;
    std::int32_t extra_count = (argc > 3) ? (argc - 3) : 0;
    // Original spec.fne semantics: when a 0-arg call omits the 4th formal parameter,
    // Easy Language still passes argc==4 with args[3]==_SDT_NULL; push 0 args in that case.
    if (extra_count == 1 && args[3].m_dtDataType == edk::abi::sdt_null) {
        extra_count = 0;
    }
    const edk::abi::mdata_inf* extra_args = (extra_count > 0) ? &args[3] : nullptr;

    return invoke_dynamic_call(fn_addr, extra_args, extra_count, ret_var);
}

// ----------------------------------------------------------------------------
// DelayCallFunction (Cmd 8 & Cmd 15) context and shutdown-safe timer manager
// ----------------------------------------------------------------------------

struct delay_call_payload {
    std::vector<edk::abi::mdata_inf> sub_args;
    std::vector<std::unique_ptr<char[]>> owned_texts;
    std::vector<std::unique_ptr<edk::abi::byte_t[]>> owned_bins;
};

struct delay_call_entry {
    std::unique_ptr<delay_call_payload> payload;
#ifdef _WIN32
    UINT timer_id = 0u;
    DWORD callback_tid = 0u;
#endif
    bool cancelled = false;
    bool fired = false;
};

[[nodiscard]] inline std::shared_ptr<delay_call_entry> make_delay_entry(
    const edk::abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc < 2) {
        return nullptr;
    }
    auto payload = std::make_unique<delay_call_payload>();
    const std::size_t sub_argc = static_cast<std::size_t>(argc - 1);
    payload->sub_args.assign(args + 1, args + argc);

    // Deep-copy SDT_TEXT and SDT_BIN extra arguments (indices >= 3 in sub_args) so
    // temporary host-allocated buffers from the caller's expression never dangle.
    for (std::size_t i = 3; i < sub_argc; ++i) {
        auto& slot = payload->sub_args[i];
        if (slot.m_dtDataType == edk::abi::sdt_text && slot.m_pText) {
            const std::size_t len = std::strlen(slot.m_pText);
            auto copy = std::make_unique<char[]>(len + 1u);
            std::memcpy(copy.get(), slot.m_pText, len + 1u);
            slot.m_pText = copy.get();
            payload->owned_texts.push_back(std::move(copy));
        } else if (slot.m_dtDataType == edk::abi::sdt_bin && slot.m_pBin) {
            std::int32_t bin_len = 0;
            std::memcpy(&bin_len, slot.m_pBin + sizeof(std::int32_t), sizeof(bin_len));
            if (bin_len >= 0) {
                const std::size_t total = 2u * sizeof(std::int32_t) + static_cast<std::size_t>(bin_len);
                auto copy = std::make_unique<edk::abi::byte_t[]>(total);
                std::memcpy(copy.get(), slot.m_pBin, total);
                slot.m_pBin = copy.get();
                payload->owned_bins.push_back(std::move(copy));
            } else {
                slot.m_pBin = nullptr;
            }
        }
    }

    auto entry = std::make_shared<delay_call_entry>();
    entry->payload = std::move(payload);
    return entry;
}

inline bool& tls_in_delay_callback() noexcept {
    thread_local bool flag = false;
    return flag;
}

inline std::atomic<bool>& delay_manager_initialized() noexcept {
    static std::atomic<bool> initialized{false};
    return initialized;
}

inline void shutdown_delay_timers() noexcept;

#ifndef _WIN32
struct linux_worker_slot {
    std::shared_ptr<std::atomic<bool>> done;
    std::thread worker;
};
#endif

struct delay_timer_manager {
    std::mutex mutex;
    std::condition_variable cv;
    bool shutting_down = false;
    std::size_t in_flight = 0;
#ifdef _WIN32
    std::size_t arming_count = 0;
    std::uintptr_t next_token = 1u;
    std::unordered_map<std::uintptr_t, std::shared_ptr<delay_call_entry>> entries;
#else
    std::vector<linux_worker_slot> workers;
#endif

    delay_timer_manager() noexcept {
        delay_manager_initialized().store(true, std::memory_order_release);
        edk_lib::spec::register_cleanup(&shutdown_delay_timers);
    }
};

inline delay_timer_manager& get_delay_manager() noexcept {
    static delay_timer_manager instance;
    return instance;
}

#ifdef _WIN32

inline void CALLBACK win_delay_timer_proc(
    UINT uTimerID, UINT, DWORD_PTR dwUser, DWORD_PTR, DWORD_PTR) noexcept {
    auto& mgr = get_delay_manager();
    const auto token = static_cast<std::uintptr_t>(dwUser);
    std::unique_ptr<delay_call_payload> payload;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        auto it = mgr.entries.find(token);
        if (it == mgr.entries.end() || !it->second || it->second->cancelled || it->second->fired) {
            return;
        }
        it->second->fired = true;
        it->second->timer_id = uTimerID;
        it->second->callback_tid = ::GetCurrentThreadId();
        payload = std::move(it->second->payload);
        ++mgr.in_flight;
    }

    struct in_flight_guard {
        delay_timer_manager& mgr_ref;
        std::uintptr_t tok;
        std::unique_ptr<delay_call_payload>& payload_ref;
        bool prev_flag;

        in_flight_guard(
            delay_timer_manager& m,
            std::uintptr_t t,
            std::unique_ptr<delay_call_payload>& p) noexcept
            : mgr_ref(m), tok(t), payload_ref(p), prev_flag(tls_in_delay_callback()) {
            tls_in_delay_callback() = true;
        }

        ~in_flight_guard() noexcept {
            tls_in_delay_callback() = prev_flag;
            // Destroy payload BEFORE removing map record and decrementing in_flight so
            // FreeLibData cannot return while any copied argument buffers are still alive.
            payload_ref.reset();
            std::shared_ptr<delay_call_entry> entry_drop;
            {
                std::lock_guard<std::mutex> lock(mgr_ref.mutex);
                auto it = mgr_ref.entries.find(tok);
                if (it != mgr_ref.entries.end()) {
                    entry_drop = std::move(it->second);
                    mgr_ref.entries.erase(it);
                }
            }
            entry_drop.reset();
            {
                std::lock_guard<std::mutex> lock(mgr_ref.mutex);
                --mgr_ref.in_flight;
                if (mgr_ref.in_flight == 0u) {
                    mgr_ref.cv.notify_all();
                }
            }
        }
    } guard(mgr, token, payload);

    if (payload && !payload->sub_args.empty()) {
        (void)call_function_impl(
            payload->sub_args.data(),
            static_cast<std::int32_t>(payload->sub_args.size()));
    }
}

inline void shutdown_delay_timers() noexcept {
    if (!delay_manager_initialized().load(std::memory_order_acquire)) {
        return;
    }
    auto& mgr = get_delay_manager();
    const DWORD self_tid = ::GetCurrentThreadId();
    std::unordered_map<std::uintptr_t, std::shared_ptr<delay_call_entry>> local_entries;
    {
        std::unique_lock<std::mutex> lock(mgr.mutex);
        mgr.shutting_down = true;
        if (!tls_in_delay_callback()) {
            mgr.cv.wait(lock, [&]() noexcept { return mgr.arming_count == 0u; });
        }
        for (auto& [tok, ent] : mgr.entries) {
            (void)tok;
            if (ent) {
                ent->cancelled = true;
            }
        }
        local_entries.swap(mgr.entries);
    }

    // Kill all pending and non-self in-flight timers OUTSIDE mgr.mutex (no AB-BA lock inversion).
    // TIME_KILL_SYNCHRONOUS ensures every non-self callback has returned to winmm.dll.
    for (auto& [tok, ent] : local_entries) {
        (void)tok;
        if (ent && ent->timer_id != 0u && ent->callback_tid != self_tid) {
            ::timeKillEvent(ent->timer_id);
        }
    }
    local_entries.clear();

    std::unique_lock<std::mutex> lock(mgr.mutex);
    if (!tls_in_delay_callback()) {
        mgr.cv.wait(lock, [&]() noexcept { return mgr.in_flight == 0u; });
    }
    mgr.shutting_down = false;
}

inline bool schedule_delay_call(
    std::int32_t delay_ms,
    std::uint32_t resolution_ms,
    const edk::abi::mdata_inf* args,
    std::int32_t argc) noexcept {
    std::shared_ptr<delay_call_entry> entry;
    try {
        entry = make_delay_entry(args, argc);
    } catch (...) {
        return false;
    }
    if (!entry) {
        return false;
    }

    auto& mgr = get_delay_manager();
    std::uintptr_t token = 0u;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        if (mgr.shutting_down) {
            return false;
        }
        do {
            token = mgr.next_token++;
            if (token == 0u) {
                token = mgr.next_token++;
            }
        } while (mgr.entries.find(token) != mgr.entries.end());

        try {
            mgr.entries.emplace(token, entry);
        } catch (...) {
            return false;
        }
        ++mgr.arming_count;
    }

    // Call ::timeSetEvent OUTSIDE mgr.mutex so WinMM cannot deadlock with win_delay_timer_proc.
    const UINT timer_id = ::timeSetEvent(
        static_cast<UINT>(delay_ms),
        static_cast<UINT>(resolution_ms),
        &win_delay_timer_proc,
        static_cast<DWORD_PTR>(token),
        TIME_ONESHOT | TIME_KILL_SYNCHRONOUS);

    bool need_kill_on_shutdown = false;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        if (timer_id == 0u) {
            mgr.entries.erase(token);
            --mgr.arming_count;
            if (mgr.arming_count == 0u) {
                mgr.cv.notify_all();
            }
            return false;
        }
        if (mgr.shutting_down || entry->cancelled) {
            // Keep arming_count elevated until ::timeKillEvent finishes outside the lock so
            // shutdown_delay_timers() waits for this timer to be completely stopped too.
            mgr.entries.erase(token);
            need_kill_on_shutdown = true;
        } else {
            entry->timer_id = timer_id;
            --mgr.arming_count;
            if (mgr.arming_count == 0u) {
                mgr.cv.notify_all();
            }
            return true;
        }
    }

    if (need_kill_on_shutdown) {
        ::timeKillEvent(timer_id);
        std::lock_guard<std::mutex> lock(mgr.mutex);
        --mgr.arming_count;
        if (mgr.arming_count == 0u) {
            mgr.cv.notify_all();
        }
    }
    return false;
}

#else // Linux / POSIX

inline void reap_finished_linux_workers(delay_timer_manager& mgr) noexcept {
    std::vector<std::thread> to_join;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        const auto self_id = std::this_thread::get_id();
        std::vector<linux_worker_slot> remaining;
        remaining.reserve(mgr.workers.size());
        for (auto& slot : mgr.workers) {
            if (slot.done && slot.done->load(std::memory_order_acquire) &&
                slot.worker.joinable() && slot.worker.get_id() != self_id) {
                to_join.push_back(std::move(slot.worker));
            } else if (slot.worker.joinable()) {
                remaining.push_back(std::move(slot));
            }
        }
        mgr.workers = std::move(remaining);
    }
    for (auto& t : to_join) {
        if (t.joinable()) {
            t.join();
        }
    }
}

inline void shutdown_delay_timers() noexcept {
    if (!delay_manager_initialized().load(std::memory_order_acquire)) {
        return;
    }
    auto& mgr = get_delay_manager();
    const auto self_id = std::this_thread::get_id();
    for (;;) {
        std::vector<linux_worker_slot> batch;
        {
            std::lock_guard<std::mutex> lock(mgr.mutex);
            mgr.shutting_down = true;
            mgr.cv.notify_all();
            batch.swap(mgr.workers);
        }
        if (batch.empty()) {
            break;
        }
        bool joined_any = false;
        std::size_t kept_count = 0u;
        for (std::size_t i = 0u; i < batch.size(); ++i) {
            auto& slot = batch[i];
            if (slot.worker.joinable() && slot.worker.get_id() != self_id) {
                slot.worker.join();
                joined_any = true;
            } else if (slot.worker.joinable()) {
                if (kept_count != i) {
                    batch[kept_count] = std::move(slot);
                }
                ++kept_count;
            }
        }
        batch.resize(kept_count);
        if (!batch.empty()) {
            std::lock_guard<std::mutex> lock(mgr.mutex);
            if (mgr.workers.empty()) {
                mgr.workers.swap(batch);
            } else {
                try {
                    for (auto& s : batch) {
                        mgr.workers.push_back(std::move(s));
                    }
                } catch (...) {
                }
            }
        }
        if (!joined_any) {
            break;
        }
    }
    std::lock_guard<std::mutex> lock(mgr.mutex);
    mgr.shutting_down = false;
}

inline bool schedule_delay_call(
    std::int32_t delay_ms,
    std::uint32_t,
    const edk::abi::mdata_inf* args,
    std::int32_t argc) noexcept {
    std::shared_ptr<delay_call_entry> entry;
    std::shared_ptr<std::atomic<bool>> done;
    try {
        entry = make_delay_entry(args, argc);
        done = std::make_shared<std::atomic<bool>>(false);
    } catch (...) {
        return false;
    }
    if (!entry) {
        return false;
    }

    auto& mgr = get_delay_manager();
    reap_finished_linux_workers(mgr);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
    std::lock_guard<std::mutex> lock(mgr.mutex);
    if (mgr.shutting_down) {
        return false;
    }
    try {
        // Reserve before constructing std::thread so emplace_back cannot throw after spawn.
        mgr.workers.reserve(mgr.workers.size() + 1u);
        std::thread worker([entry = std::move(entry), done, deadline]() mutable noexcept {
            auto& m = get_delay_manager();
            std::unique_ptr<delay_call_payload> payload;
            {
                std::unique_lock<std::mutex> lk(m.mutex);
                m.cv.wait_until(lk, deadline, [&]() noexcept { return m.shutting_down; });
                if (!m.shutting_down && entry && !entry->cancelled) {
                    payload = std::move(entry->payload);
                    ++m.in_flight;
                }
            }

            if (payload) {
                struct in_flight_guard {
                    delay_timer_manager& mgr_ref;
                    std::unique_ptr<delay_call_payload>& payload_ref;
                    bool prev_flag;
                    in_flight_guard(
                        delay_timer_manager& mr,
                        std::unique_ptr<delay_call_payload>& pr) noexcept
                        : mgr_ref(mr), payload_ref(pr), prev_flag(tls_in_delay_callback()) {
                        tls_in_delay_callback() = true;
                    }
                    ~in_flight_guard() noexcept {
                        tls_in_delay_callback() = prev_flag;
                        payload_ref.reset();
                        std::lock_guard<std::mutex> lk(mgr_ref.mutex);
                        --mgr_ref.in_flight;
                        if (mgr_ref.in_flight == 0u) {
                            mgr_ref.cv.notify_all();
                        }
                    }
                } fguard(m, payload);

                if (!payload->sub_args.empty()) {
                    (void)call_function_impl(
                        payload->sub_args.data(),
                        static_cast<std::int32_t>(payload->sub_args.size()));
                }
            }

            entry.reset();
            done->store(true, std::memory_order_release);
        });
        mgr.workers.push_back(linux_worker_slot{std::move(done), std::move(worker)});
        return true;
    } catch (...) {
        return false;
    }
}

#endif // _WIN32 vs Linux

} // namespace detail

// Cmd 6: 调用子程序
inline void execute_call_function(
    edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept {
    if (result) {
        *result = {};
    }
    const bool ok = detail::call_function_impl(args, argc);
    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
}

// Cmd 7: 延迟
inline void execute_wait(std::int32_t wait_ms) noexcept {
    if (wait_ms <= 0) {
        return;
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    for (;;) {
        edk::host::notify(edk::abi::NotifySys::NrsDoEvents, 0u, 0u);

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            break;
        }

#ifdef _WIN32
        const auto remaining_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const DWORD slice_ms = (remaining_ms <= 0)
            ? 1u
            : static_cast<DWORD>((std::min)(remaining_ms, decltype(remaining_ms){10}));

        const DWORD rc = ::MsgWaitForMultipleObjects(0u, nullptr, FALSE, slice_ms, QS_ALLINPUT);
        if (rc == WAIT_OBJECT_0) {
            edk::host::notify(edk::abi::NotifySys::NrsDoEvents, 0u, 0u);
            if (HIWORD(::GetQueueStatus(QS_ALLINPUT)) != 0u) {
                ::Sleep(1u);
            }
        }
#else
        const auto remaining = deadline - now;
        const auto slice = (remaining < std::chrono::milliseconds(10))
            ? remaining
            : std::chrono::milliseconds(10);
        std::this_thread::sleep_for(slice);
#endif
    }
}

// Cmd 8 & Cmd 15: 推迟调用子程序 / 推迟调用子程序_高精度计时
inline void execute_delay_call_function(
    edk::abi::mdata_inf* result,
    std::int32_t argc,
    edk::abi::mdata_inf* args,
    std::uint32_t resolution_ms) noexcept {
    if (result) {
        *result = {};
    }
    if (!args || argc < 2) {
        return;
    }

    const std::int32_t delay_ms = args[0].m_int;
    if (delay_ms <= 0) {
        (void)detail::call_function_impl(args + 1, argc - 1);
        if (result) {
            result->m_bool = 1;
        }
        return;
    }

    const bool ok = detail::schedule_delay_call(delay_ms, resolution_ms, args, argc);
    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
}

} // namespace edk_lib::spec
