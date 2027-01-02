#pragma once

// test_edk_image 跨平台与 Win32 子测试共享的测试样例声明与断言接口（不含 <windows.h>）。

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace edk_image_test {

void check(bool cond, const char* msg, int line);
std::span<const std::uint8_t> png_2x2_alpha() noexcept;
std::span<const std::uint8_t> gif_anim_2x2() noexcept;
std::vector<std::uint8_t> make_ico_cur_dib(std::uint16_t type, std::uint16_t hx = 0, std::uint16_t hy = 0);

#ifdef _WIN32
void test_layer2_win32_image();
#endif

} // namespace edk_image_test
