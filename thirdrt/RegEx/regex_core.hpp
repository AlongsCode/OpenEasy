#pragma once

#include <edk.hpp>
#include "third_party/pcre2/edk_pcre2_bridge.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace edk_lib::regex_lib {

namespace abi = edk::abi;

// x86 沿用 32 位整数槽位（兼容 e.exe 5.9 ABI），x64 使用指针宽度槽位。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// 通过 PCRE2 匹配上下文施加的回溯与内存上限。
inline constexpr std::uint32_t kMatchLimit = 5'000'000u;
inline constexpr std::uint32_t kDepthLimit = 250'000u;
inline constexpr std::uint32_t kHeapLimit  = 20'000'000u;

[[nodiscard]] const edk_pcre2_api& pcre2() noexcept;
[[nodiscard]] edk_pcre2_compile_context* tls_compile_context() noexcept;
[[nodiscard]] edk_pcre2_match_context* tls_match_context() noexcept;
[[nodiscard]] edk_pcre2_match_data* tls_match_data(std::uint32_t needed_pairs) noexcept;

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
    // 仅在编译与可选 JIT 编译完成后以原子方式发布，读路径无需加锁。
    std::atomic<edk_pcre2_code*> ready_code{nullptr};
    edk_pcre2_code*              raw_code  = nullptr; // 由 RegexImpl::mutex_ 保护
    bool                         attempted = false;   // 由 RegexImpl::mutex_ 保护

    void reset_unlocked() noexcept;
};

class RegexImpl {
public:
    RegexImpl() = default;
    ~RegexImpl() noexcept;
    RegexImpl(const RegexImpl& other);
    RegexImpl& operator=(const RegexImpl& other);

    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] std::string text() const;
    [[nodiscard]] std::int32_t sub_exp_count() const noexcept;

    // 若 pat 为空或编译失败，保留原有已编译表达式不变；JIT 编译推迟至首次匹配时执行。
    [[nodiscard]] bool create(std::string_view pat, bool case_sensitive, bool active_multiline);

    struct ResolvedCode {
        const edk_pcre2_code* code          = nullptr;
        bool                  utf8_mode     = false;
        std::uint32_t         capture_count = 0;
    };

    [[nodiscard]] ResolvedCode resolve_for_subject(
        bool multiline, std::string_view subject, bool full_match = false) const;

private:
    static constexpr std::size_t slot_index(bool full_match, bool multiline, bool utf8) noexcept {
        return (full_match ? 4u : 0u) + (multiline ? 2u : 0u) + (utf8 ? 1u : 0u);
    }

    static edk_pcre2_code* compile_only(
        std::string_view pat, bool case_sensitive, bool multiline, bool use_utf8, bool full_match) noexcept;

    void clear_variants_unlocked() noexcept;

    mutable std::mutex                     mutex_;
    std::string                            pattern_;
    bool                                   case_sensitive_ = true;
    std::atomic<bool>                      has_pattern_{false};
    std::atomic<bool>                      utf8_capable_{false};
    std::atomic<std::uint32_t>             capture_count_{0};
    mutable std::array<CompiledVariant, 8> variants_{};
};

// 易语言类型 0「正则表达式」内存布局：
//   x86: [0..3] RegexImpl* expr, [4..7] int32_t multiline (共 8 字节)
//   x64: [0..7] RegexImpl* expr, [8..11] int32_t multiline (+4 字节对齐填充 = 16 字节)
struct RegexBox {
    RegexImpl*  expr      = nullptr;
    abi::bool_t multiline = 1;
};

static_assert(offsetof(RegexBox, expr) == 0, "RegexBox::expr must be at offset 0");
static_assert(offsetof(RegexBox, multiline) == sizeof(void*), "RegexBox::multiline must follow expr");

using SearchResultBox = edk::object_box<SearchResult>;

[[nodiscard]] RegexBox* get_regex_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] SearchResultBox* get_search_result_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] std::string_view get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] bool is_arg_present(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t def = 0) noexcept;
[[nodiscard]] bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool def = false) noexcept;
void write_int_out_arg(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept;

[[nodiscard]] SearchResultBox* alloc_search_result_box(SearchResult&& sr);
[[nodiscard]] void* make_search_result_array(std::vector<SearchResult>& items);

[[nodiscard]] bool compute_range(
    std::size_t text_size,
    const abi::mdata_inf* args, std::int32_t argc,
    std::int32_t start_idx, std::int32_t len_idx,
    std::size_t& out_start, std::size_t& out_length) noexcept;

void extract_captures(
    edk_pcre2_match_data* mdata, std::uint32_t capture_count,
    std::size_t base_offset, std::vector<MatchCapture>& out);

[[nodiscard]] std::size_t advance_one_unit(
    std::string_view text, std::size_t pos, bool utf8_mode) noexcept;

[[nodiscard]] bool regex_full_match(const RegexBox& box, std::string_view subject);
[[nodiscard]] SearchResult regex_search_slice(
    const RegexBox& box, std::string_view full_text,
    std::size_t start, std::size_t length);
[[nodiscard]] std::vector<SearchResult> regex_search_all(
    const RegexBox& box, std::string_view text);
[[nodiscard]] std::string regex_replace_slice(
    const RegexBox& box, std::string_view full_text, std::string_view fmt,
    std::size_t start, std::size_t length,
    bool include_unmatched, bool replace_all);

void extract_capture_to_result(
    abi::mdata_inf* result,
    abi::mdata_inf* args, std::int32_t argc,
    std::int32_t text_idx, std::int32_t capture_idx, std::int32_t pos_out_idx) noexcept;

} // namespace edk_lib::regex_lib
