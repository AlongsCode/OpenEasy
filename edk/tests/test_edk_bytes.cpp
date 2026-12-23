// edk::bytes 与 edk.hpp 核心 ABI 辅助接口回归测试
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "../include/edk.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(condition)) {                                                  \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #condition << '\n';  \
        }                                                                    \
    } while (false)

void TestFindAndReverseFind() {
    const edk::bytes blob{0x19, 0x73, 0x00, 0x11, 0x51, 0x53};
    CHECK(blob.find(edk::bytes{0x00, 0x11}).value_or(999) == 2);
    CHECK(!blob.find(edk::bytes{0xDE, 0xAD}).has_value());

    // 跨 Small / Medium / Large 存储档位，rfind 扫描到索引 0 的边界回归
    CHECK(!edk::bytes("AB", 2).rfind(edk::bytes("XY", 2)).has_value());
    CHECK(edk::bytes("XYAB", 4).rfind(edk::bytes("XY", 2)).value_or(999) == 0);
    CHECK(edk::bytes("XAXAX", 5).rfind(edk::bytes("XAX", 3)).value_or(999) == 2);
    CHECK(edk::bytes("XAXZ", 4).rfind(edk::bytes("XAX", 3)).value_or(999) == 0);

    edk::bytes med(64, uint8_t('A'));
    CHECK(!med.rfind(edk::bytes("XY", 2)).has_value());
    med[0] = 'X';
    med[1] = 'Y';
    CHECK(med.rfind(edk::bytes("XY", 2)).value_or(999) == 0);

    edk::bytes large(1024, uint8_t('B'));
    edk::bytes large_copy(large);
    CHECK(large.is_shared() && !large.rfind(edk::bytes("ZXY", 3)).has_value());
    CHECK(!edk::bytes::view(large).rfind(edk::bytes("ZXY", 3)).has_value());
    (void)large_copy;
}

void TestHexAndBase64() {
    const edk::bytes blob{0x19, 0x73, 0x00, 0x11, 0x51, 0x53};
    const auto decoded_hex = edk::bytes::from_hex(blob.hex());
    CHECK(decoded_hex.has_value() && decoded_hex->hex() == "197300115153");
    // 宽字符高位不能被截断为 ASCII
    CHECK(!edk::bytes::from_hex(std::wstring(L"\u01300")).has_value());

    // Base64 多长度往返（覆盖 padding 0/1/2 与长缓冲区）
    for (size_t len : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(25), size_t(300)}) {
        edk::bytes orig(len);
        for (size_t i = 0; i < len; ++i) orig[i] = static_cast<uint8_t>((i * 37 + 13) & 0xFF);
        const auto dec = edk::bytes::from_base64(orig.base64());
        CHECK(dec.has_value() && dec->size() == orig.size() &&
              std::memcmp(dec->data(), orig.data(), orig.size()) == 0);
    }

    // 畸形 padding 与无 padding 输入不越界
    struct B64Case { const char* in; size_t want; };
    const B64Case b64_cases[] = {
        {"==", 0}, {"=", 0}, {"A===", 0}, {"AA=A", 1}, {"AAA==", 2}, {"SGVsbG8", 5},
    };
    for (const auto& c : b64_cases) {
        const auto r = edk::bytes::from_base64(std::string(c.in));
        CHECK(r.has_value() && r->size() == c.want);
    }
    CHECK(edk::bytes::from_base64(std::string("SGVsbG8"))->to_string() == "Hello");
    CHECK(edk::bytes::from_base64(std::string(35, 'A') + "==")->size() == 26);
    CHECK(!edk::bytes::from_base64(std::wstring(L"\u0141AAA")).has_value());

    // 自定义字母表及长度校验
    const std::string url_alpha = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    CHECK((edk::bytes{0xfb, 0xff, 0xff}.base64(url_alpha) == "-___"));
    for (size_t bad_len : {size_t(63), size_t(65)}) {
        bool rejected = false;
        try { (void)blob.base64(std::string(bad_len, 'A')); } catch (const std::invalid_argument&) { rejected = true; }
        CHECK(rejected);
    }
    CHECK(edk::bytes::from_base64(std::string("SGVsbG8="), true, url_alpha)->to_string() == "Hello");
    CHECK(!edk::bytes::from_base64(std::wstring(L"AAAA"), true, std::wstring(64, L'\u0141')).has_value());
}

void TestReplaceAndSelfAliasing() {
    // replace_sub 带 start_index 不越界扫描
    edk::bytes s("ab_ab_ab", 8);
    s.replace_sub(edk::bytes("ab", 2), edk::bytes("XY", 2), 3);
    CHECK(s.to_string() == "ab_XY_XY");

    edk::bytes med(100, uint8_t('a'));
    med.replace_sub(edk::bytes("zz", 2), edk::bytes("w", 1), 80);
    CHECK(med.size() == 100);

    // 整数溢出保护
    edk::bytes r{1, 2, 3, 4};
    r.replace(2, (std::numeric_limits<size_t>::max)(), edk::bytes{9});
    CHECK(r.size() == 3 && r[2] == 9);
    const size_t huge_off = (std::numeric_limits<size_t>::max)() - 1;
    CHECK(r.extract_data<uint32_t>(huge_off) == 0 && !r.extract_num<uint32_t>(huge_off).has_value());

    // 自别名 insert / append 及跨档位扩容
    edk::bytes b{1, 2, 3, 4};
    b.insert(1, b.data() + 2, 2);
    CHECK(b.size() == 6 && b[1] == 3 && b[2] == 4 && b[3] == 2);

    edk::bytes b2{1, 2, 3, 4};
    b2.insert(1, b2);
    CHECK(b2.size() == 8 && b2[1] == 1 && b2[4] == 4 && b2[5] == 2);

    edk::bytes b3{1, 2, 3, 4};
    b3.insert(b3.cbegin() + 1, b3.cbegin() + 2, b3.cend());
    CHECK(b3.size() == 6 && b3[1] == 3 && b3[3] == 2);

    edk::bytes b4{1, 2, 3, 4};
    for (int round = 0; round < 8; ++round) {
        const size_t prev = b4.size();
        b4.insert(b4.cend(), b4.cbegin(), b4.cend());
        CHECK(b4.size() == prev * 2 && std::memcmp(b4.data(), b4.data() + prev, prev) == 0);
    }

    edk::bytes b5{1, 2, 3, 4};
    b5.append(b5.crbegin(), b5.crend());
    CHECK(b5.size() == 8 && b5[4] == 4 && b5[7] == 1);
}

void TestWideFileIOAndCow() {
    // 宽路径二进制读写（含 NUL 与 CRLF、奇数长度）
    const edk::bytes payload{0x00, 0x01, 0x0D, 0x0A, 0x7F, 0x80, 0xFE, 0xFF, 0x11, 0x22, 0x33, 0x44, 0x55};
    const auto tmp_path = std::filesystem::temp_directory_path() / L"edk_bytes_\u6d4b\u8bd5_io.bin";
    CHECK(payload.write_to_file(tmp_path.wstring()));
    const auto loaded = edk::bytes::from_file(tmp_path.wstring());
    CHECK(loaded.has_value() && loaded->size() == payload.size() &&
          std::memcmp(loaded->data(), payload.data(), payload.size()) == 0);
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    // Large COW 共享、写时分离、独占扩容与 smart_realloc 缩容
    edk::bytes big(512, uint8_t(0x5A));
    edk::bytes shared_copy(big);
    CHECK(big.is_shared() && shared_copy.is_shared());
    shared_copy.push_back(0xA5);
    CHECK(!big.is_shared() && !shared_copy.is_shared() && big.size() == 512 && shared_copy.back() == 0xA5);

    big.reserve(4096);
    CHECK(big.size() == 512 && big.capacity() >= 4096 && big[0] == 0x5A && big[511] == 0x5A);

    void* p = edk::safe::memory::smart_realloc(nullptr, 0, 0, 128);
    CHECK(p != nullptr);
    std::memset(p, 0x3C, 64);
    p = edk::safe::memory::smart_realloc(p, 64, 128, 16);
    const auto* bp = static_cast<const uint8_t*>(p);
    CHECK(p != nullptr && bp[0] == 0x3C && bp[15] == 0x3C);
    edk::safe::memory::edk_free(p);
}

int sample_default_fn(int a, int b, bool c, int d) { return a + b + (c ? 1 : 0) + d; }

struct ThrowingObj {
    static inline bool should_throw = false;
    ThrowingObj() { if (should_throw) throw std::runtime_error("ctor failed"); }
    ThrowingObj(const ThrowingObj&) { if (should_throw) throw std::runtime_error("copy failed"); }
};

std::string g_last_host_error;
int g_alloc_live = 0;
int g_fail_alloc_after = -1;

edk::abi::notify_ret_t EDK_WINAPI test_notify_sys(
    edk::abi::NotifySys msg, edk::abi::notify_param_t p1, edk::abi::notify_param_t) noexcept {
    switch (msg) {
    case edk::abi::NotifySys::NrsMalloc: {
        if (g_fail_alloc_after == 0) { g_fail_alloc_after = -1; return 0; }
        if (g_fail_alloc_after > 0) --g_fail_alloc_after;
        void* ptr = std::calloc(1, p1 ? static_cast<std::size_t>(p1) : 1);
        if (ptr) ++g_alloc_live;
        return edk::abi::NotifyPtr(ptr);
    }
    case edk::abi::NotifySys::NrsMfree:
        if (p1) { --g_alloc_live; std::free(reinterpret_cast<void*>(p1)); }
        return 0;
    case edk::abi::NotifySys::NrsRuntimeErr:
        if (p1) g_last_host_error = reinterpret_cast<const char*>(p1);
        return 0;
    default:
        return 0;
    }
}

void check_e_ary_header(const void* raw, std::int32_t expected_count) {
    CHECK(raw != nullptr);
    if (!raw) return;
    std::int32_t dims = 0, count = -1;
    std::memcpy(&dims, raw, sizeof(dims));
    std::memcpy(&count, static_cast<const edk::abi::byte_t*>(raw) + sizeof(dims), sizeof(count));
    CHECK(dims == 1 && count == expected_count);
}

void TestEdkContractsAndAbiHelpers() {
    using state = edk::abi::CommandState;
    constexpr edk::command_desc hidden_cmd{"兼容命令", "Legacy", "", 1,
        edk::abi::cmd_os(edk::abi::OsFlag::Windows) | state::Hidden};
    constexpr auto hidden = edk::make_cmd_info<&sample_default_fn>(hidden_cmd, nullptr);
    static_assert(hidden.is_hidden() && !hidden.is_error() && edk::abi::Raw(hidden.m_wState) == 0x8004u);

    // 区分未指定默认值与显式 0 / false 默认值
    constexpr auto descs = edk::make_arg_desc_array(
        edk::arg("a", "无默认"),
        edk::arg("b", "显式0", 0u, 0),
        edk::arg("c", "显式假", 0u, false),
        edk::arg("d", "显式7", 0u, 7));
    constexpr auto infos = edk::make_arg_infos<&sample_default_fn>(descs);
    CHECK(!edk::abi::HasFlag(infos[0].m_dwState, edk::abi::ArgState::HasDefaultValue));
    CHECK(edk::abi::HasFlag(infos[1].m_dwState, edk::abi::ArgState::HasDefaultValue) && infos[1].m_nDefault == 0);
    CHECK(edk::abi::HasFlag(infos[2].m_dwState, edk::abi::ArgState::HasDefaultValue) && infos[2].m_nDefault == 0);
    CHECK(edk::abi::HasFlag(infos[3].m_dwState, edk::abi::ArgState::HasDefaultValue) && infos[3].m_nDefault == 7);

    const edk::any_arg null_any = edk::detail::param_traits<edk::any_arg>::unpack(nullptr, 0, 0);
    CHECK(null_any.is_null() && null_any.raw() == nullptr);

    // 构造/拷贝 thunk 捕获异常并清零目标指针
    edk::host::set_notify_sys(&test_notify_sys);
    ThrowingObj::should_throw = true;
    edk::object_box<ThrowingObj> dst_box{reinterpret_cast<ThrowingObj*>(static_cast<std::uintptr_t>(0xDEADBEEF))};
    edk::abi::mdata_inf ctor_arg{};
    ctor_arg.m_pCompoundData = &dst_box;
    edk::detail::obj_construct_thunk<ThrowingObj>(nullptr, 1, &ctor_arg);
    CHECK(dst_box.ptr == nullptr && g_last_host_error == "ctor failed");
    edk::detail::obj_free_thunk<ThrowingObj>(nullptr, 1, &ctor_arg);

    g_last_host_error.clear();
    ThrowingObj::should_throw = false;
    edk::object_box<ThrowingObj> src_box{new ThrowingObj()};
    ThrowingObj::should_throw = true;
    dst_box.ptr = reinterpret_cast<ThrowingObj*>(static_cast<std::uintptr_t>(0xCAFEBABE));
    edk::abi::mdata_inf copy_args[2]{};
    copy_args[0].m_pCompoundData = &dst_box;
    copy_args[1].m_pCompoundData = &src_box;
    edk::detail::obj_copy_thunk<ThrowingObj>(nullptr, 2, copy_args);
    CHECK(dst_box.ptr == nullptr && g_last_host_error == "copy failed");
    edk::detail::obj_free_thunk<ThrowingObj>(nullptr, 1, &copy_args[1]);
    CHECK(src_box.ptr == nullptr);

    // 平台隐藏位辅助（编译期校验）
#if defined(_WIN32)
    static_assert(!edk::abi::HasFlag(edk::cmd_state_win_only(), state::Hidden));
    static_assert(edk::abi::HasFlag(edk::cmd_state_linux_only(), state::Hidden));
#elif defined(__linux__)
    static_assert(edk::abi::HasFlag(edk::cmd_state_win_only(), state::Hidden));
    static_assert(!edk::abi::HasFlag(edk::cmd_state_linux_only(), state::Hidden));
#endif
    static_assert(edk::abi::HasFlag(edk::cmd_state_always_hidden(state::Error), state::Hidden));

    // 复合类型参数单/双层解引用（值 vs dt_is_var）
    struct SampleCompound { std::int32_t id = 0; char* name = nullptr; std::int32_t score = 0; };
    SampleCompound sample{7, nullptr, 99};
    void* sample_ptr = &sample;
    void* null_ptr = nullptr;
    edk::abi::mdata_inf null_arg{}, direct_arg{}, var_arg{}, var_null_inner{};
    null_arg.m_dtDataType = edk::abi::sdt_null;
    null_arg.m_pCompoundData = &sample;
    direct_arg.m_dtDataType = 0x00010001u;
    direct_arg.m_pCompoundData = &sample;
    var_arg.m_dtDataType = 0x00010001u | edk::abi::dt_is_var;
    var_arg.m_ppCompoundData = &sample_ptr;
    var_null_inner.m_dtDataType = 0x00010001u | edk::abi::dt_is_var;
    var_null_inner.m_ppCompoundData = &null_ptr;

    CHECK(edk::get_compound_param<SampleCompound>(null_arg) == nullptr);
    CHECK(edk::get_compound_param<SampleCompound>(direct_arg) == &sample);
    CHECK(edk::get_compound_param<SampleCompound>(var_arg) == &sample);
    CHECK(edk::get_compound_param<SampleCompound>(var_null_inner) == nullptr);
    edk::abi::mdata_inf arg_list[2] = {direct_arg, var_arg};
    CHECK(edk::get_compound_param<SampleCompound>(arg_list, 2, 1) == &sample);
    CHECK(edk::get_compound_param<SampleCompound>(arg_list, 2, 2) == nullptr);

    // 宿主堆分配辅助与 OOM 回滚（确保 0 泄漏）
    g_alloc_live = 0;
    g_fail_alloc_after = -1;

    char* text = nullptr;
    edk::set_text_field(text, "first");
    edk::set_text_field(text, "替换😀");
    CHECK(text && std::strcmp(text, "替换😀") == 0);
    edk::free_text_field(text);
    edk::free_text_field(text);
    CHECK(text == nullptr && g_alloc_live == 0);

    {
        edk::abi::mdata_inf res{};
        SampleCompound out_val{42, nullptr, 100};
        edk::set_text_field(out_val.name, "comp");
        CHECK(edk::set_compound_result(&res, out_val));
        auto* got = static_cast<SampleCompound*>(res.m_pCompoundData);
        CHECK(got && got->id == 42 && std::strcmp(got->name, "comp") == 0);
        edk::free_text_field(got->name);
        edk::host::free(got);
        CHECK(g_alloc_live == 0);
    }

    {
        std::vector<SampleCompound> items(2);
        items[0].id = 1; edk::set_text_field(items[0].name, "alpha");
        items[1].id = 2; edk::set_text_field(items[1].name, "beta😀");
        edk::abi::mdata_inf res{};
        CHECK(edk::set_compound_ary_result(&res, items));
        auto* raw = static_cast<edk::abi::byte_t*>(res.m_pAryData);
        check_e_ary_header(raw, 2);
        auto** slots = reinterpret_cast<SampleCompound**>(raw + 2 * sizeof(std::int32_t));
        CHECK(slots[0]->id == 1 && std::strcmp(slots[1]->name, "beta😀") == 0);
        for (int i = 0; i < 2; ++i) { edk::free_text_field(slots[i]->name); edk::host::free(slots[i]); }
        edk::host::free(raw);
        CHECK(g_alloc_live == 0);

        // 复合数组 OOM 回滚
        std::vector<SampleCompound> plain{{1, nullptr, 10}, {2, nullptr, 20}};
        g_fail_alloc_after = 2;
        CHECK(edk::make_compound_ary(std::span<const SampleCompound>(plain)) == nullptr && g_alloc_live == 0);
    }

    {
        auto* empty_raw = edk::make_empty_ary();
        check_e_ary_header(empty_raw, 0);
        edk::host::free(empty_raw);

        const std::vector<std::string> texts{"one", "", "中文😀"};
        auto* t_raw = static_cast<edk::abi::byte_t*>(edk::make_text_ary(texts));
        check_e_ary_header(t_raw, 3);
        auto** slots = reinterpret_cast<char**>(t_raw + 2 * sizeof(std::int32_t));
        CHECK(std::strcmp(slots[1], "") == 0 && std::strcmp(slots[2], "中文😀") == 0);
        for (int i = 0; i < 3; ++i) edk::host::free(slots[i]);
        edk::host::free(t_raw);
        CHECK(g_alloc_live == 0);

        g_fail_alloc_after = 2;
        CHECK(edk::make_text_ary(texts) == nullptr && g_alloc_live == 0);

        const std::vector<std::int32_t> nums{10, -20, 30};
        auto* i_raw = static_cast<edk::abi::byte_t*>(edk::make_int_ary(nums));
        check_e_ary_header(i_raw, 3);
        std::int32_t vals[3]{};
        std::memcpy(vals, i_raw + 2 * sizeof(std::int32_t), sizeof(vals));
        CHECK(vals[0] == 10 && vals[1] == -20 && vals[2] == 30);
        edk::host::free(i_raw);
        CHECK(g_alloc_live == 0);
    }

    edk::host::set_notify_sys(nullptr);
}

} // namespace

int main() {
    TestFindAndReverseFind();
    TestHexAndBase64();
    TestReplaceAndSelfAliasing();
    TestWideFileIOAndCow();
    TestEdkContractsAndAbiHelpers();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": "
              << (g_checks - g_failures) << '/' << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
