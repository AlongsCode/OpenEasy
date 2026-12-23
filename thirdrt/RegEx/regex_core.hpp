#pragma once

#include <edk.hpp>
#include "third_party/pcre2/edk_pcre2_bridge.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::regex_lib {

namespace abi = edk::abi;

// Pointer-sized slot metadata: sdt_int on x86 (e.exe 5.9 ABI), sdt_ptr on x64.
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// ReDoS safety bounds enforced via PCRE2 match context.
inline constexpr std::uint32_t kMatchLimit = 5'000'000u;
inline constexpr std::uint32_t kDepthLimit = 250'000u;
inline constexpr std::uint32_t kHeapLimit  = 20'000'000u;

[[nodiscard]] inline const edk_pcre2_api& pcre2() noexcept {
    return *edk_lib_regex_pcre2_get_api();
}

// ============================================================================
// Thread-Local Reusable PCRE2 Contexts & Match Data
// (Uses PCRE2's internal C malloc/free only — never calls host NotifySys.)
// ============================================================================

struct CompileContextGuard {
    edk_pcre2_compile_context* ctx = nullptr;

    CompileContextGuard() noexcept {
        ctx = pcre2().compile_context_create();
        if (ctx) {
            pcre2().set_newline(ctx, EDK_PCRE2_NEWLINE_ANYCRLF);
        }
    }
    ~CompileContextGuard() noexcept {
        if (ctx) {
            pcre2().compile_context_free(ctx);
            ctx = nullptr;
        }
    }
    CompileContextGuard(const CompileContextGuard&) = delete;
    CompileContextGuard& operator=(const CompileContextGuard&) = delete;
};

struct MatchContextGuard {
    edk_pcre2_match_context* ctx = nullptr;

    MatchContextGuard() noexcept {
        ctx = pcre2().match_context_create();
        if (ctx) {
            pcre2().set_match_limit(ctx, kMatchLimit);
            pcre2().set_depth_limit(ctx, kDepthLimit);
            pcre2().set_heap_limit(ctx, kHeapLimit);
        }
    }
    ~MatchContextGuard() noexcept {
        if (ctx) {
            pcre2().match_context_free(ctx);
            ctx = nullptr;
        }
    }
    MatchContextGuard(const MatchContextGuard&) = delete;
    MatchContextGuard& operator=(const MatchContextGuard&) = delete;
};

struct ReusableMatchData {
    edk_pcre2_match_data* data     = nullptr;
    std::uint32_t         capacity = 0;

    ReusableMatchData() = default;
    ~ReusableMatchData() noexcept {
        if (data) {
            pcre2().match_data_free(data);
            data = nullptr;
        }
    }
    ReusableMatchData(const ReusableMatchData&) = delete;
    ReusableMatchData& operator=(const ReusableMatchData&) = delete;

    [[nodiscard]] edk_pcre2_match_data* ensure(std::uint32_t needed_pairs) noexcept {
        const std::uint32_t target = (needed_pairs < 32u) ? 32u : needed_pairs;
        if (!data || capacity < target) {
            edk_pcre2_match_data* fresh = pcre2().match_data_create(target);
            if (!fresh) return nullptr;
            if (data) {
                pcre2().match_data_free(data);
            }
            data = fresh;
            capacity = target;
        }
        return data;
    }
};

[[nodiscard]] inline edk_pcre2_compile_context* tls_compile_context() noexcept {
    thread_local CompileContextGuard guard;
    return guard.ctx;
}

[[nodiscard]] inline edk_pcre2_match_context* tls_match_context() noexcept {
    thread_local MatchContextGuard guard;
    return guard.ctx;
}

[[nodiscard]] inline edk_pcre2_match_data* tls_match_data(std::uint32_t needed_pairs) noexcept {
    thread_local ReusableMatchData pool;
    return pool.ensure(needed_pairs);
}

// ============================================================================
// Core Types: SearchResult & RegexImpl & RegexBox
// ============================================================================

struct MatchCapture {
    std::size_t offset  = 0;
    std::size_t length  = 0;
    bool        matched = false;
};

struct SearchResult {
    std::vector<MatchCapture> captures;

    [[nodiscard]] bool empty() const noexcept {
        return captures.empty();
    }
};

struct CompiledVariant {
    // Published atomically ONLY after compile + best-effort jit_compile finish.
    // Enables lock-free fast-path reads on Match/Search/SearchAll/Replace.
    std::atomic<edk_pcre2_code*> ready_code{nullptr};
    edk_pcre2_code*              raw_code  = nullptr; // guarded by RegexImpl::mutex_
    bool                         attempted = false;   // guarded by RegexImpl::mutex_

    void reset_unlocked() noexcept {
        ready_code.store(nullptr, std::memory_order_release);
        if (raw_code) {
            pcre2().code_free(raw_code);
            raw_code = nullptr;
        }
        attempted = false;
    }
};

class RegexImpl {
public:
    RegexImpl() = default;

    ~RegexImpl() noexcept {
        clear_variants_unlocked();
    }

    RegexImpl(const RegexImpl& other) {
        std::scoped_lock lock(other.mutex_);
        pattern_        = other.pattern_;
        case_sensitive_ = other.case_sensitive_;
        has_pattern_.store(!pattern_.empty(), std::memory_order_relaxed);
        utf8_capable_.store(other.utf8_capable_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        capture_count_.store(other.capture_count_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }

    RegexImpl& operator=(const RegexImpl& other) {
        if (this == &other) return *this;
        std::string new_pat;
        bool new_cs = true;
        bool new_u8 = false;
        std::uint32_t new_caps = 0;
        {
            std::scoped_lock lock(other.mutex_);
            new_pat  = other.pattern_;
            new_cs   = other.case_sensitive_;
            new_u8   = other.utf8_capable_.load(std::memory_order_relaxed);
            new_caps = other.capture_count_.load(std::memory_order_relaxed);
        }
        std::scoped_lock self_lock(mutex_);
        clear_variants_unlocked();
        pattern_        = std::move(new_pat);
        case_sensitive_ = new_cs;
        has_pattern_.store(!pattern_.empty(), std::memory_order_release);
        utf8_capable_.store(new_u8, std::memory_order_release);
        capture_count_.store(new_caps, std::memory_order_release);
        return *this;
    }

    [[nodiscard]] bool empty() const noexcept {
        return !has_pattern_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::string text() const {
        std::scoped_lock lock(mutex_);
        return pattern_;
    }

    [[nodiscard]] std::int32_t sub_exp_count() const noexcept {
        if (!has_pattern_.load(std::memory_order_acquire)) {
            return 0;
        }
        return static_cast<std::int32_t>(capture_count_.load(std::memory_order_acquire));
    }

    // Strong exception/failure guarantee: if `pat` is empty or fails to compile,
    // any previously compiled expression is preserved untouched (matching RegEx.fne).
    // JIT compilation is deferred lazily to first execution so `Create()` stays fast.
    [[nodiscard]] bool create(std::string_view pat, bool case_sensitive, bool active_multiline) {
        if (pat.empty()) {
            return false;
        }

        const bool want_utf8 = edk::os::is_utf8_runtime() && edk::text::validate_utf8(pat).valid;
        edk_pcre2_code* compiled = compile_only(pat, case_sensitive, active_multiline, want_utf8, false);
        if (!compiled) {
            return false;
        }
        const std::uint32_t caps = pcre2().capture_count(compiled);

        std::scoped_lock lock(mutex_);
        clear_variants_unlocked();
        pattern_.assign(pat.data(), pat.size());
        case_sensitive_ = case_sensitive;
        capture_count_.store(caps, std::memory_order_release);
        utf8_capable_.store(want_utf8, std::memory_order_release);
        has_pattern_.store(true, std::memory_order_release);

        CompiledVariant& slot = variants_[slot_index(false, active_multiline, want_utf8)];
        slot.raw_code  = compiled;
        slot.attempted = true;
        return true;
    }

    struct ResolvedCode {
        const edk_pcre2_code* code          = nullptr;
        bool                  utf8_mode     = false;
        std::uint32_t         capture_count = 0;
    };

    // Resolves a JIT-studied variant for `(full_match, multiline, utf8)`:
    //   - Hot path: 0 mutex locks, 0 allocations (single atomic acquire load).
    //   - Cold path: compiles + runs best-effort SLJIT JIT under `mutex_` BEFORE
    //     publishing `ready_code` atomically (thread-safe, zero data race).
    // Compiling `full_match` with `EDK_PCRE2_ANCHORED | EDK_PCRE2_ENDANCHORED`
    // at compile time lets `pcre2_match_8` execute the native SLJIT JIT path!
    [[nodiscard]] ResolvedCode resolve_for_subject(
        bool multiline, std::string_view subject, bool full_match = false) const {
        if (!has_pattern_.load(std::memory_order_acquire)) {
            return {};
        }

        const bool use_utf8 =
            utf8_capable_.load(std::memory_order_acquire) && edk::text::validate_utf8(subject).valid;
        const std::size_t idx = slot_index(full_match, multiline, use_utf8);
        if (edk_pcre2_code* fast = variants_[idx].ready_code.load(std::memory_order_acquire)) {
            return { fast, use_utf8, capture_count_.load(std::memory_order_relaxed) };
        }

        std::scoped_lock lock(mutex_);
        if (pattern_.empty()) {
            return {};
        }
        const bool locked_utf8 =
            utf8_capable_.load(std::memory_order_relaxed) && edk::text::validate_utf8(subject).valid;
        const std::size_t locked_idx = slot_index(full_match, multiline, locked_utf8);
        CompiledVariant& slot = variants_[locked_idx];

        if (edk_pcre2_code* ready = slot.ready_code.load(std::memory_order_relaxed)) {
            return { ready, locked_utf8, capture_count_.load(std::memory_order_relaxed) };
        }
        if (!slot.attempted) {
            slot.raw_code  = compile_only(pattern_, case_sensitive_, multiline, locked_utf8, full_match);
            slot.attempted = true;
        }
        if (slot.raw_code) {
            // Best-effort JIT compilation; falls back seamlessly to interpretive match on error.
            (void)pcre2().jit_compile(slot.raw_code, EDK_PCRE2_JIT_COMPLETE);
            slot.ready_code.store(slot.raw_code, std::memory_order_release);
        }
        return { slot.raw_code, locked_utf8, capture_count_.load(std::memory_order_relaxed) };
    }

private:
    // 8 variant slots: [full_match:2][multiline:2][utf8:2]
    static constexpr std::size_t slot_index(bool full_match, bool multiline, bool utf8) noexcept {
        return (full_match ? 4u : 0u) + (multiline ? 2u : 0u) + (utf8 ? 1u : 0u);
    }

    static edk_pcre2_code* compile_only(
        std::string_view pat, bool case_sensitive, bool multiline, bool use_utf8, bool full_match) noexcept {
        std::uint32_t opts = EDK_PCRE2_DOTALL;
        if (!case_sensitive) {
            opts |= EDK_PCRE2_CASELESS;
        }
        if (multiline) {
            opts |= EDK_PCRE2_MULTILINE;
        } else {
            opts |= EDK_PCRE2_DOLLAR_ENDONLY;
        }
        if (use_utf8) {
            opts |= EDK_PCRE2_UTF;
        }
        if (full_match) {
            opts |= EDK_PCRE2_ANCHORED | EDK_PCRE2_ENDANCHORED;
        }

        int errcode = 0;
        std::size_t erroffset = 0;
        return pcre2().compile(
            reinterpret_cast<const std::uint8_t*>(pat.data()),
            pat.size(),
            opts,
            &errcode,
            &erroffset,
            tls_compile_context());
    }

    void clear_variants_unlocked() noexcept {
        for (auto& v : variants_) {
            v.reset_unlocked();
        }
    }

    mutable std::mutex                     mutex_;
    std::string                            pattern_;
    bool                                   case_sensitive_ = true;
    std::atomic<bool>                      has_pattern_{false};
    std::atomic<bool>                      utf8_capable_{false};
    std::atomic<std::uint32_t>             capture_count_{0};
    mutable std::array<CompiledVariant, 8> variants_{};
};

// Binary-compatible layout for Easy Language type 0「正则表达式」(regex):
//   x86: [0..3] RegexImpl* expr, [4..7] int32_t multiline (8 bytes total)
//   x64: [0..7] RegexImpl* expr, [8..11] int32_t multiline (+4B pad = 16 bytes)
struct RegexBox {
    RegexImpl*  expr      = nullptr;
    abi::bool_t multiline = 1;
};

static_assert(offsetof(RegexBox, expr) == 0, "RegexBox::expr must be at offset 0");
static_assert(offsetof(RegexBox, multiline) == sizeof(void*), "RegexBox::multiline must follow expr");

using SearchResultBox = edk::object_box<SearchResult>;

// ============================================================================
// ABI Parameter & Return Helpers
// ============================================================================

[[nodiscard]] inline RegexBox* get_regex_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) return nullptr;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return (a.m_ppCompoundData && *a.m_ppCompoundData)
            ? static_cast<RegexBox*>(*a.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<RegexBox*>(a.m_pCompoundData);
}

[[nodiscard]] inline SearchResultBox* get_search_result_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) return nullptr;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return (a.m_ppCompoundData && *a.m_ppCompoundData)
            ? static_cast<SearchResultBox*>(*a.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<SearchResultBox*>(a.m_pCompoundData);
}

[[nodiscard]] inline std::string_view get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) return {};
    const auto& a = args[idx];
    if (a.m_dtDataType == abi::sdt_null) return {};
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return (a.m_ppText && *a.m_ppText) ? std::string_view(*a.m_ppText) : std::string_view{};
    }
    return a.m_pText ? std::string_view(a.m_pText) : std::string_view{};
}

[[nodiscard]] inline bool is_arg_present(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    return args && idx >= 0 && idx < argc && args[idx].m_dtDataType != abi::sdt_null;
}

[[nodiscard]] inline std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t def = 0) noexcept {
    if (!is_arg_present(args, argc, idx)) return def;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return a.m_pInt ? *a.m_pInt : def;
    }
    return a.m_int;
}

[[nodiscard]] inline bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool def = false) noexcept {
    if (!is_arg_present(args, argc, idx)) return def;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return a.m_pBool ? (*a.m_pBool != 0) : def;
    }
    return a.m_bool != 0;
}

inline void write_int_out_arg(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!is_arg_present(args, argc, idx)) return;
    // AS_RECEIVE_VAR parameters carry a pointer in m_pInt with m_dtDataType == sdt_int
    // (krnln.fnr / e.exe 5.9 does NOT set dt_is_var on AS_RECEIVE_VAR slots).
    if (args[idx].m_pInt) {
        *args[idx].m_pInt = value;
    }
}

[[nodiscard]] inline SearchResultBox* alloc_search_result_box(SearchResult&& sr) {
    auto* box = static_cast<SearchResultBox*>(edk::host::alloc(sizeof(SearchResultBox)));
    if (!box) {
        return nullptr;
    }
    box->ptr = nullptr;
    try {
        box->ptr = new SearchResult(std::move(sr));
    } catch (...) {
        edk::host::free(box);
        throw;
    }
    return box;
}

[[nodiscard]] inline void* make_search_result_array(std::vector<SearchResult>& items) {
    constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
    const std::size_t count = items.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - header_size) / sizeof(SearchResultBox*)) {
        edk::host::report_error("regex search result array exceeds ABI size limit");
        return nullptr;
    }

    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(header_size + count * sizeof(SearchResultBox*)));
    if (!raw) {
        return nullptr;
    }

    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));

    auto** slots = reinterpret_cast<SearchResultBox**>(raw + header_size);
    for (std::size_t i = 0; i < count; ++i) {
        SearchResultBox* box = nullptr;
        try {
            box = alloc_search_result_box(std::move(items[i]));
        } catch (...) {
            for (std::size_t j = 0; j < i; ++j) {
                delete slots[j]->ptr;
                edk::host::free(slots[j]);
            }
            edk::host::free(raw);
            throw;
        }
        if (!box) {
            for (std::size_t j = 0; j < i; ++j) {
                delete slots[j]->ptr;
                edk::host::free(slots[j]);
            }
            edk::host::free(raw);
            return nullptr;
        }
        slots[i] = box;
    }
    return raw;
}

// ============================================================================
// Range, Matching, Search, SearchAll & Boost format_all Replacement Engine
// ============================================================================

// Matches original RegEx.fne range semantics empirically:
//   - 1-based start in [1, text.size()]
//   - omitted length => size - (start - 1)
//   - negative length => clamped to 0
//   - length > size - (start - 1) => invalid (false)
[[nodiscard]] inline bool compute_range(
    std::size_t text_size,
    const abi::mdata_inf* args, std::int32_t argc,
    std::int32_t start_idx, std::int32_t len_idx,
    std::size_t& out_start, std::size_t& out_length) noexcept {
    const std::int32_t first = get_int_arg(args, argc, start_idx, 1);
    if (first < 1 || static_cast<std::size_t>(first) > text_size) {
        return false;
    }
    out_start = static_cast<std::size_t>(first - 1);
    const std::size_t avail = text_size - out_start;
    if (!is_arg_present(args, argc, len_idx)) {
        out_length = avail;
        return true;
    }
    const std::int32_t req_len = get_int_arg(args, argc, len_idx, 0);
    if (req_len < 0) {
        out_length = 0;
        return true;
    }
    if (static_cast<std::size_t>(req_len) > avail) {
        return false;
    }
    out_length = static_cast<std::size_t>(req_len);
    return true;
}

inline void extract_captures(
    edk_pcre2_match_data* mdata, std::uint32_t capture_count,
    std::size_t base_offset, std::vector<MatchCapture>& out) {
    out.clear();
    const std::size_t total_slots = static_cast<std::size_t>(capture_count) + 1u;
    const std::uint32_t ovec_pairs = pcre2().get_ovector_count(mdata);
    const std::size_t* ovec = pcre2().get_ovector_pointer(mdata);
    out.reserve(total_slots);
    for (std::size_t i = 0; i < total_slots; ++i) {
        MatchCapture cap{};
        if (ovec && i < static_cast<std::size_t>(ovec_pairs)) {
            const std::size_t s = ovec[2u * i];
            const std::size_t e = ovec[2u * i + 1u];
            if (s != EDK_PCRE2_UNSET && e != EDK_PCRE2_UNSET && e >= s) {
                cap.offset  = base_offset + s;
                cap.length  = e - s;
                cap.matched = true;
            }
        }
        out.push_back(cap);
    }
}

// Advances past one character/newline unit without splitting CRLF or UTF-8 sequences.
[[nodiscard]] inline std::size_t advance_one_unit(
    std::string_view text, std::size_t pos, bool utf8_mode) noexcept {
    if (pos >= text.size()) return text.size();
    if (text[pos] == '\r' && pos + 1u < text.size() && text[pos + 1u] == '\n') {
        return pos + 2u;
    }
    if (utf8_mode) {
        const std::size_t w = edk::text::utf8_char_bytes(text, pos);
        return pos + (w > 0 ? w : 1u);
    }
    return pos + 1u;
}

[[nodiscard]] inline bool regex_full_match(const RegexBox& box, std::string_view subject) {
    if (!box.expr) return false;
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, subject, true);
    if (!resolved.code) return false;

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) return false;

    // Compile-time ANCHORED | ENDANCHORED ensures options stay inside PUBLIC_JIT_MATCH_OPTIONS
    // so pcre2_match_8 dispatches straight to SLJIT native machine code!
    const std::uint32_t opts = resolved.utf8_mode ? EDK_PCRE2_NO_UTF_CHECK : 0u;
    const int rc = pcre2().match(
        resolved.code,
        reinterpret_cast<const std::uint8_t*>(subject.data()),
        subject.size(),
        0,
        opts,
        mdata,
        mctx);
    return rc >= 0;
}

[[nodiscard]] inline SearchResult regex_search_slice(
    const RegexBox& box, std::string_view full_text,
    std::size_t start, std::size_t length) {
    SearchResult sr;
    if (!box.expr) return sr;
    const std::string_view slice = full_text.substr(start, length);
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, slice, false);
    if (!resolved.code) return sr;

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) return sr;

    const std::uint32_t opts = resolved.utf8_mode ? EDK_PCRE2_NO_UTF_CHECK : 0u;
    const int rc = pcre2().match(
        resolved.code,
        reinterpret_cast<const std::uint8_t*>(slice.data()),
        slice.size(),
        0,
        opts,
        mdata,
        mctx);
    if (rc >= 0) {
        extract_captures(mdata, resolved.capture_count, start, sr.captures);
    }
    return sr;
}

[[nodiscard]] inline std::vector<SearchResult> regex_search_all(
    const RegexBox& box, std::string_view text) {
    std::vector<SearchResult> results;
    if (!box.expr || text.empty()) {
        return results;
    }
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, text, false);
    if (!resolved.code) {
        return results;
    }

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) {
        return results;
    }

    const std::uint32_t cap_count = resolved.capture_count;
    const std::uint32_t base_opts = resolved.utf8_mode ? EDK_PCRE2_NO_UTF_CHECK : 0u;
    const auto* subj_ptr = reinterpret_cast<const std::uint8_t*>(text.data());
    const std::size_t subj_len = text.size();

    std::size_t pos = 0;
    while (pos < subj_len) {
        const int rc = pcre2().match(
            resolved.code, subj_ptr, subj_len, pos, base_opts, mdata, mctx);
        if (rc < 0) {
            break;
        }
        SearchResult sr;
        extract_captures(mdata, cap_count, 0, sr.captures);
        const std::size_t m_start = sr.captures[0].offset;
        const std::size_t m_end   = m_start + sr.captures[0].length;
        results.push_back(std::move(sr));

        if (m_end >= subj_len) {
            break;
        }
        if (m_end == m_start) {
            // Advance strictly by one newline / UTF-8 code point / byte to prevent infinite loops.
            pos = advance_one_unit(text, m_end, resolved.utf8_mode);
        } else {
            pos = m_end;
        }
    }
    return results;
}

namespace detail {

enum class CaseMode : std::uint8_t {
    None,
    NextUpper,
    NextLower,
    AllUpper,
    AllLower,
};

[[nodiscard]] inline char ascii_to_upper(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - ('a' - 'A')) : c;
}

[[nodiscard]] inline char ascii_to_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

[[nodiscard]] inline bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

[[nodiscard]] inline int hex_digit_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

inline void emit_char(std::string& out, char c, CaseMode& mode) {
    switch (mode) {
    case CaseMode::NextUpper:
        c = ascii_to_upper(c);
        mode = CaseMode::None;
        break;
    case CaseMode::NextLower:
        c = ascii_to_lower(c);
        mode = CaseMode::None;
        break;
    case CaseMode::AllUpper:
        c = ascii_to_upper(c);
        break;
    case CaseMode::AllLower:
        c = ascii_to_lower(c);
        break;
    case CaseMode::None:
        break;
    }
    out.push_back(c);
}

inline void emit_view(std::string& out, std::string_view sv, CaseMode& mode) {
    if (mode == CaseMode::None) {
        out.append(sv.data(), sv.size());
        return;
    }
    for (char c : sv) {
        emit_char(out, c, mode);
    }
}

inline void emit_group(
    std::string& out, std::string_view slice,
    const std::vector<MatchCapture>& caps, std::size_t idx, CaseMode& mode) {
    if (idx < caps.size() && caps[idx].matched) {
        const auto& cap = caps[idx];
        if (cap.offset <= slice.size()) {
            const std::size_t safe_len = (std::min)(cap.length, slice.size() - cap.offset);
            emit_view(out, slice.substr(cap.offset, safe_len), mode);
        }
    }
}

[[nodiscard]] inline bool parse_uint_digits(
    std::string_view fmt, std::size_t& pos, std::size_t& out_val) noexcept {
    if (pos >= fmt.size() || !is_ascii_digit(fmt[pos])) {
        return false;
    }
    std::size_t val = 0;
    while (pos < fmt.size() && is_ascii_digit(fmt[pos])) {
        const auto d = static_cast<std::size_t>(fmt[pos] - '0');
        if (val < 1'000'000u) {
            val = val * 10u + d;
        }
        ++pos;
    }
    out_val = val;
    return true;
}

[[nodiscard]] inline bool parse_braced_uint(
    std::string_view fmt, std::size_t& pos, std::size_t& out_val) noexcept {
    if (pos >= fmt.size() || fmt[pos] != '{') return false;
    std::size_t scan = pos + 1u;
    std::size_t val = 0;
    if (!parse_uint_digits(fmt, scan, val)) return false;
    if (scan >= fmt.size() || fmt[scan] != '}') return false;
    pos = scan + 1u;
    out_val = val;
    return true;
}

inline void format_all_scope(
    std::string_view fmt, std::size_t& pos,
    std::string_view slice, const std::vector<MatchCapture>& caps,
    std::string& out, CaseMode& mode,
    bool stop_on_colon, bool stop_on_rparen, bool emit) {
    while (pos < fmt.size()) {
        const char c = fmt[pos];
        if (stop_on_colon && c == ':') {
            return;
        }
        if (stop_on_rparen && c == ')') {
            return;
        }

        if (c == '(') {
            ++pos;
            format_all_scope(fmt, pos, slice, caps, out, mode, false, true, emit);
            if (pos < fmt.size() && fmt[pos] == ')') {
                ++pos;
            }
            continue;
        }

        if (c == '?') {
            const std::size_t saved = pos;
            ++pos;
            std::size_t grp = 0;
            bool has_grp = parse_braced_uint(fmt, pos, grp);
            if (!has_grp) {
                has_grp = parse_uint_digits(fmt, pos, grp);
            }
            if (has_grp) {
                const bool cond = (grp < caps.size() && caps[grp].matched);
                format_all_scope(fmt, pos, slice, caps, out, mode, true, stop_on_rparen, emit && cond);
                if (pos < fmt.size() && fmt[pos] == ':') {
                    ++pos;
                    format_all_scope(fmt, pos, slice, caps, out, mode, false, stop_on_rparen, emit && !cond);
                }
                continue;
            }
            pos = saved + 1u;
            if (emit) {
                emit_char(out, '?', mode);
            }
            continue;
        }

        if (c == '$') {
            ++pos;
            if (pos >= fmt.size()) {
                if (emit) emit_char(out, '$', mode);
                break;
            }
            const char n = fmt[pos];
            if (n == '$') {
                ++pos;
                if (emit) emit_char(out, '$', mode);
            } else if (n == '&') {
                ++pos;
                if (emit) emit_group(out, slice, caps, 0, mode);
            } else if (n == '`') {
                ++pos;
                if (emit && !caps.empty() && caps[0].offset <= slice.size()) {
                    emit_view(out, slice.substr(0, caps[0].offset), mode);
                }
            } else if (n == '\'') {
                ++pos;
                if (emit && !caps.empty()) {
                    const std::size_t m_end = (std::min)(caps[0].offset + caps[0].length, slice.size());
                    emit_view(out, slice.substr(m_end), mode);
                }
            } else if (n == '{') {
                std::size_t grp = 0;
                if (parse_braced_uint(fmt, pos, grp)) {
                    if (emit) emit_group(out, slice, caps, grp, mode);
                } else {
                    if (emit) emit_char(out, '$', mode);
                }
            } else if (is_ascii_digit(n)) {
                std::size_t grp = 0;
                (void)parse_uint_digits(fmt, pos, grp);
                if (emit) emit_group(out, slice, caps, grp, mode);
            } else {
                ++pos;
                if (emit) {
                    emit_char(out, '$', mode);
                    emit_char(out, n, mode);
                }
            }
            continue;
        }

        if (c == '\\') {
            ++pos;
            if (pos >= fmt.size()) {
                if (emit) emit_char(out, '\\', mode);
                break;
            }
            const char e = fmt[pos++];
            switch (e) {
            case 'a': if (emit) emit_char(out, '\a', mode); break;
            case 'e': if (emit) emit_char(out, '\x1B', mode); break;
            case 'f': if (emit) emit_char(out, '\f', mode); break;
            case 'n': if (emit) emit_char(out, '\n', mode); break;
            case 'r': if (emit) emit_char(out, '\r', mode); break;
            case 't': if (emit) emit_char(out, '\t', mode); break;
            case 'v': if (emit) emit_char(out, '\v', mode); break;
            case 'u': if (emit) mode = CaseMode::NextUpper; break;
            case 'l': if (emit) mode = CaseMode::NextLower; break;
            case 'U': if (emit) mode = CaseMode::AllUpper; break;
            case 'L': if (emit) mode = CaseMode::AllLower; break;
            case 'E': if (emit) mode = CaseMode::None; break;
            case '1': case '2': case '3': case '4': case '5':
            case '6': case '7': case '8': case '9':
                if (emit) emit_group(out, slice, caps, static_cast<std::size_t>(e - '0'), mode);
                break;
            case '0': {
                unsigned val = 0;
                for (int k = 0; k < 3 && pos < fmt.size(); ++k) {
                    if (fmt[pos] >= '0' && fmt[pos] <= '7') {
                        val = (val << 3) | static_cast<unsigned>(fmt[pos] - '0');
                        ++pos;
                    } else {
                        break;
                    }
                }
                if (emit) emit_char(out, static_cast<char>(val & 0xFFu), mode);
                break;
            }
            case 'x': {
                unsigned val = 0;
                if (pos < fmt.size() && fmt[pos] == '{') {
                    std::size_t scan = pos + 1u;
                    bool any = false;
                    while (scan < fmt.size() && fmt[scan] != '}') {
                        const int d = hex_digit_value(fmt[scan]);
                        if (d < 0) break;
                        val = (val << 4) | static_cast<unsigned>(d);
                        any = true;
                        ++scan;
                    }
                    if (any && scan < fmt.size() && fmt[scan] == '}') {
                        pos = scan + 1u;
                        if (emit) emit_char(out, static_cast<char>(val & 0xFFu), mode);
                    } else {
                        if (emit) emit_char(out, 'x', mode);
                    }
                } else {
                    int count = 0;
                    while (count < 2 && pos < fmt.size()) {
                        const int d = hex_digit_value(fmt[pos]);
                        if (d < 0) break;
                        val = (val << 4) | static_cast<unsigned>(d);
                        ++pos;
                        ++count;
                    }
                    if (emit) {
                        emit_char(out, count > 0 ? static_cast<char>(val & 0xFFu) : 'x', mode);
                    }
                }
                break;
            }
            case 'c': {
                if (pos < fmt.size()) {
                    const char ctrl = static_cast<char>(static_cast<unsigned char>(fmt[pos++]) % 32u);
                    if (emit) emit_char(out, ctrl, mode);
                } else if (emit) {
                    emit_char(out, 'c', mode);
                }
                break;
            }
            default:
                if (emit) emit_char(out, e, mode);
                break;
            }
            continue;
        }

        ++pos;
        if (emit) {
            emit_char(out, c, mode);
        }
    }
}

inline void format_boost_all(
    std::string_view fmt, std::string_view slice,
    const std::vector<MatchCapture>& caps, std::string& out) {
    std::size_t pos = 0;
    CaseMode mode = CaseMode::None;
    // Matches Boost 1.33 format_all: unescaped ')' terminates scope even at top level.
    format_all_scope(fmt, pos, slice, caps, out, mode, false, true, true);
}

} // namespace detail

[[nodiscard]] inline std::string regex_replace_slice(
    const RegexBox& box, std::string_view full_text, std::string_view fmt,
    std::size_t start, std::size_t length,
    bool include_unmatched, bool replace_all) {
    if (!box.expr) {
        return {};
    }
    const std::string_view slice = full_text.substr(start, length);
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, slice, false);
    if (!resolved.code) {
        return {};
    }

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) {
        return {};
    }

    const std::uint32_t cap_count = resolved.capture_count;
    const std::uint32_t base_opts = resolved.utf8_mode ? EDK_PCRE2_NO_UTF_CHECK : 0u;
    const auto* subj_ptr = reinterpret_cast<const std::uint8_t*>(slice.data());
    const std::size_t subj_len = slice.size();

    std::string out;
    out.reserve(subj_len);

    std::vector<MatchCapture> caps;
    std::size_t pos = 0;
    std::size_t last_copied = 0;
    bool prev_was_empty = false;

    while (pos <= subj_len) {
        std::uint32_t opts = base_opts;
        if (prev_was_empty) {
            opts |= EDK_PCRE2_NOTEMPTY_ATSTART | EDK_PCRE2_ANCHORED;
        }

        const int rc = pcre2().match(
            resolved.code, subj_ptr, subj_len, pos, opts, mdata, mctx);
        if (rc < 0) {
            if (prev_was_empty) {
                prev_was_empty = false;
                if (pos >= subj_len) {
                    break;
                }
                const std::size_t next_pos = advance_one_unit(slice, pos, resolved.utf8_mode);
                if (include_unmatched) {
                    out.append(slice.data() + last_copied, next_pos - last_copied);
                }
                last_copied = next_pos;
                pos = next_pos;
                continue;
            }
            break;
        }

        extract_captures(mdata, cap_count, 0, caps);
        const std::size_t m_start = caps[0].offset;
        const std::size_t m_end   = m_start + caps[0].length;

        if (include_unmatched && m_start > last_copied) {
            out.append(slice.data() + last_copied, m_start - last_copied);
        }
        detail::format_boost_all(fmt, slice, caps, out);
        last_copied = m_end;
        pos = m_end;

        if (!replace_all) {
            break;
        }
        if (m_end == m_start) {
            if (pos >= subj_len) {
                break;
            }
            prev_was_empty = true;
        } else {
            prev_was_empty = false;
        }
    }

    if (include_unmatched && last_copied < subj_len) {
        out.append(slice.data() + last_copied, subj_len - last_copied);
    }
    return out;
}

// ============================================================================
// SearchResult Capture Extraction (Safe Bounds Checked, 0-Based Offset)
// ============================================================================

inline void extract_capture_to_result(
    abi::mdata_inf* result,
    abi::mdata_inf* args, std::int32_t argc,
    std::int32_t text_idx, std::int32_t capture_idx, std::int32_t pos_out_idx) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text({});
    }
    const auto* box = get_search_result_box(args, argc, 0);
    if (!box || !box->ptr) {
        return;
    }
    const SearchResult& sr = *box->ptr;
    if (capture_idx < 0 || static_cast<std::size_t>(capture_idx) >= sr.captures.size()) {
        return;
    }
    const MatchCapture& cap = sr.captures[static_cast<std::size_t>(capture_idx)];
    if (!cap.matched) {
        return;
    }

    const std::string_view text = get_text_arg(args, argc, text_idx);
    if (cap.offset > text.size()) {
        return;
    }
    const std::size_t safe_len = (std::min)(cap.length, text.size() - cap.offset);
    write_int_out_arg(args, argc, pos_out_idx, static_cast<std::int32_t>(cap.offset));
    if (result && safe_len > 0) {
        edk::host::free(result->m_pText);
        result->m_pText = edk::host::clone_text(text.substr(cap.offset, safe_len));
    }
}

} // namespace edk_lib::regex_lib
