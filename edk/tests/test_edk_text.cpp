// edk::text 与 edk::os 文本/路径编码转换测试
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../include/edk/text.hpp"

static int g_pass = 0;
static int g_fail = 0;

static void check(bool ok, const char* msg) {
    if (ok) { ++g_pass; }
    else    { ++g_fail; std::cerr << "[FAIL] " << msg << "\n"; }
}

int main() {
    // UTF-8 字符边界与 floor/ceil 对齐
    {
        std::string s = "A中😀B"; // 1 + 3 + 4 + 1 = 9 字节
        check(edk::text::is_char_boundary(s, 0) && edk::text::is_char_boundary(s, 1) &&
              !edk::text::is_char_boundary(s, 2) && !edk::text::is_char_boundary(s, 3) &&
              edk::text::is_char_boundary(s, 4) && !edk::text::is_char_boundary(s, 6) &&
              edk::text::is_char_boundary(s, 8) && edk::text::is_char_boundary(s, 9),
              "UTF-8 字符边界判断");
        check(edk::text::floor_char_boundary(s, 6) == 4 && edk::text::ceil_char_boundary(s, 5) == 8,
              "floor/ceil 字符边界对齐");
    }

    // RFC 3629 UTF-8 校验（含 SWAR 长串、过长编码、代理项、超范围、截断）
    {
        std::string long_ok = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_中文😀🚀";
        auto r = edk::text::validate_utf8(long_ok);
        check(r.valid && r.valid_up_to == long_ok.size(), "长 UTF-8 + Emoji 校验");

        auto check_bad = [](std::string_view bad, std::size_t expected_up_to, const char* msg) {
            auto res = edk::text::validate_utf8(bad);
            check(!res.valid && res.valid_up_to == expected_up_to, msg);
        };
        check_bad("abcdefgh\xC0\xAF", 8, "拒绝 2 字节过长编码 C0 AF");
        check_bad("ok\xE0\x80\xAF", 2, "拒绝 3 字节过长编码 E0 80 AF");
        check_bad("ok\xED\xA0\x80", 2, "拒绝 UTF-16 代理项 ED A0 80");
        check_bad("ok\xF4\x90\x80\x80", 2, "拒绝超 U+10FFFF");
        check_bad("中文\xF0\x9F\x98", 6, "拒绝截断的 4 字节序列");
    }

    // Two-Way find / rfind：周期性对抗用例 + 5000 次随机差分测试
    {
        std::vector<std::pair<std::string, std::string>> fixed = {
            {"", ""}, {"abc", ""}, {"", "a"}, {"a", "a"}, {"a", "b"},
            {"aaaaaaaaaaab", "aaaab"}, {"ababababababac", "ababac"},
            {"abcabcabcabd", "abcabd"}, {"baaabaaabaaac", "aaabaaac"},
            {"测试一下😀测试一下😀", "😀"}, {"测试一下😀测试一下😀", "一下😀"},
            {"测试一下😀测试一下😀", "不存在"},
        };
        for (const auto& [h, n] : fixed) {
            check(edk::text::find(h, n) == h.find(n) && edk::text::rfind(h, n) == h.rfind(n),
                  "固定用例 Two-Way find/rfind");
        }

        std::mt19937 rng(20261204u);
        bool fuzz_ok = true;
        for (int iter = 0; iter < 5000; ++iter) {
            const std::size_t hlen = rng() % 80;
            const std::size_t nlen = rng() % 18;
            const int alpha = (iter % 2 == 0) ? 2 : 4;
            std::string hay(hlen, 'a'), ndl(nlen, 'a');
            for (auto& c : hay) c = static_cast<char>('a' + (rng() % alpha));
            for (auto& c : ndl) c = static_cast<char>('a' + (rng() % alpha));
            if (edk::text::find(hay, ndl) != hay.find(ndl) ||
                edk::text::rfind(hay, ndl) != hay.rfind(ndl)) {
                fuzz_ok = false;
                break;
            }
        }
        check(fuzz_ok, "5000 次周期随机串 Two-Way 差分测试");
    }

    // 全角/半角、空白字符、u16 <-> os_string 往返
    {
        std::string fw = edk::text::to_fullwidth("abc 123!中文😀");
        check(fw == "ａｂｃ\xE3\x80\x80１２３！中文😀" && edk::text::to_halfwidth(fw) == "abc 123!中文😀",
              "全角/半角往返");
        check(edk::text::is_whitespace(U' ') && edk::text::is_whitespace(U'\u3000') && !edk::text::is_whitespace(U'A'),
              "Unicode 空白判断");

        std::u16string u16 = edk::text::u8_to_u16("跨平台😀");
        auto u16_back = edk::os::os_string_to_u16(edk::os::u16_to_os_string(u16));
        check(u16_back == u16 && edk::text::u16_to_u8(u16_back) == "跨平台😀", "u16 <-> os_string 往返");
    }

    // 显式长度解码（含内嵌 NUL、非法 UTF-8 拒绝）与跨平台路径往返
    {
        using namespace edk::os;
#ifdef _WIN32
        static_assert(std::is_same_v<decltype(decode_to_ostring({})), std::wstring>);
#else
        static_assert(std::is_same_v<decltype(decode_to_ostring({})), std::string>);
#endif
        constexpr std::string_view with_nul{"a\0b", 3};
        constexpr std::u16string_view with_nul16{u"a\0b", 3};
        check(decode_to_ostring(with_nul) == u16_to_os_string(with_nul16) && decode_to_utf8(with_nul) == with_nul,
              "内嵌 NUL 保持长度");
        check(decode_to_ostring("中😀") == u16_to_os_string(u"中😀") && decode_to_utf8("中😀") == "中😀",
              "UTF-8 + Emoji 解码");
        check(decode_to_ostring("\xC0\xAF").empty() && decode_to_utf8("\xC0\xAF").empty(),
              "拒绝非法 UTF-8");
#ifdef _WIN32
        check(to_wide("中😀") == L"中😀" && from_wide(L"中😀") == "中😀", "Win32 UTF-8 <-> UTF-16 往返");
        check(u8_to_os_string("\xD6\xD0") == L"中", "旧 Win32 辅助接口保留 GBK 回退");
#endif
        const std::string utf8_rel = "目录/测试😀.txt";
        check(from_os_string(to_os_string(utf8_rel)) == utf8_rel, "os_string 往返");
        const auto p = to_path(utf8_rel);
        check(p.filename() == to_path("测试😀.txt") && from_path(p) == utf8_rel, "filesystem::path 往返");
    }

    std::cout << "EDK_TEXT_TEST: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
