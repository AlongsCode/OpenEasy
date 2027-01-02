#include "library.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace edk_lib::regex_lib {

namespace {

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

} // namespace

const edk_pcre2_api& pcre2() noexcept {
    return *edk_lib_regex_pcre2_get_api();
}

edk_pcre2_compile_context* tls_compile_context() noexcept {
    thread_local CompileContextGuard guard;
    return guard.ctx;
}

edk_pcre2_match_context* tls_match_context() noexcept {
    thread_local MatchContextGuard guard;
    return guard.ctx;
}

edk_pcre2_match_data* tls_match_data(std::uint32_t needed_pairs) noexcept {
    thread_local ReusableMatchData pool;
    return pool.ensure(needed_pairs);
}

void CompiledVariant::reset_unlocked() noexcept {
    ready_code.store(nullptr, std::memory_order_release);
    if (raw_code) {
        pcre2().code_free(raw_code);
        raw_code = nullptr;
    }
    attempted = false;
}

RegexImpl::~RegexImpl() noexcept {
    clear_variants_unlocked();
}

RegexImpl::RegexImpl(const RegexImpl& other) {
    std::scoped_lock lock(other.mutex_);
    pattern_        = other.pattern_;
    case_sensitive_ = other.case_sensitive_;
    has_pattern_.store(!pattern_.empty(), std::memory_order_relaxed);
    utf8_capable_.store(other.utf8_capable_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    capture_count_.store(other.capture_count_.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

RegexImpl& RegexImpl::operator=(const RegexImpl& other) {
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

bool RegexImpl::empty() const noexcept {
    return !has_pattern_.load(std::memory_order_acquire);
}

std::string RegexImpl::text() const {
    std::scoped_lock lock(mutex_);
    return pattern_;
}

std::int32_t RegexImpl::sub_exp_count() const noexcept {
    if (!has_pattern_.load(std::memory_order_acquire)) {
        return 0;
    }
    return static_cast<std::int32_t>(capture_count_.load(std::memory_order_acquire));
}

bool RegexImpl::create(std::string_view pat, bool case_sensitive, bool active_multiline) {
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

RegexImpl::ResolvedCode RegexImpl::resolve_for_subject(
    bool multiline, std::string_view subject, bool full_match) const {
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
        // 尝试执行 SLJIT 即时编译；若当前模式不支持 JIT，解释执行路径仍正常可用。
        (void)pcre2().jit_compile(slot.raw_code, EDK_PCRE2_JIT_COMPLETE);
        slot.ready_code.store(slot.raw_code, std::memory_order_release);
    }
    return { slot.raw_code, locked_utf8, capture_count_.load(std::memory_order_relaxed) };
}

edk_pcre2_code* RegexImpl::compile_only(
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

void RegexImpl::clear_variants_unlocked() noexcept {
    for (auto& v : variants_) {
        v.reset_unlocked();
    }
}

RegexBox* get_regex_box(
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

SearchResultBox* get_search_result_box(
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

std::string_view get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) return {};
    const auto& a = args[idx];
    if (a.m_dtDataType == abi::sdt_null) return {};
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return (a.m_ppText && *a.m_ppText) ? std::string_view(*a.m_ppText) : std::string_view{};
    }
    return a.m_pText ? std::string_view(a.m_pText) : std::string_view{};
}

bool is_arg_present(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    return args && idx >= 0 && idx < argc && args[idx].m_dtDataType != abi::sdt_null;
}

std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t def) noexcept {
    if (!is_arg_present(args, argc, idx)) return def;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return a.m_pInt ? *a.m_pInt : def;
    }
    return a.m_int;
}

bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool def) noexcept {
    if (!is_arg_present(args, argc, idx)) return def;
    const auto& a = args[idx];
    if ((a.m_dtDataType & abi::dt_is_var) != 0u) {
        return a.m_pBool ? (*a.m_pBool != 0) : def;
    }
    return a.m_bool != 0;
}

void write_int_out_arg(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!is_arg_present(args, argc, idx)) return;
    // AS_RECEIVE_VAR 参数将指针放在 m_pInt 中，且 m_dtDataType 仍为 sdt_int（不带 dt_is_var）。
    if (args[idx].m_pInt) {
        *args[idx].m_pInt = value;
    }
}

SearchResultBox* alloc_search_result_box(SearchResult&& sr) {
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

void* make_search_result_array(std::vector<SearchResult>& items) {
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

// 与原版 RegEx.fne 一致的区间规则：
//   - 起始位置 1-based，范围 [1, text.size()]
//   - 省略长度 => size - (start - 1)
//   - 负长度 => 截断为 0
//   - 长度超出剩余字节数 => 非法 (false)
bool compute_range(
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

void extract_captures(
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

std::size_t advance_one_unit(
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

bool regex_full_match(const RegexBox& box, std::string_view subject) {
    if (!box.expr) return false;
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, subject, true);
    if (!resolved.code) return false;

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) return false;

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

SearchResult regex_search_slice(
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

std::vector<SearchResult> regex_search_all(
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
            pos = advance_one_unit(text, m_end, resolved.utf8_mode);
        } else {
            pos = m_end;
        }
    }
    return results;
}

void extract_capture_to_result(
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
