#pragma once

#include "library.hpp"

#include <cstdint>

namespace edk_lib::spec {

namespace detail {
// 参数布局：[0]=子程序指针或地址, [1]=保留参数, [2]=返回值接收变量, [3..]=附加调用参数
bool call_function_impl(edk::abi::mdata_inf* args, std::int32_t argc) noexcept;
} // namespace detail

// 命令 6：调用子程序
void execute_call_function(
    edk::abi::mdata_inf* result, std::int32_t argc, edk::abi::mdata_inf* args) noexcept;

// 命令 7：延迟
void execute_wait(std::int32_t wait_ms) noexcept;

// 命令 8 / 15：推迟调用子程序 / 推迟调用子程序_高精度计时
void execute_delay_call_function(
    edk::abi::mdata_inf* result,
    std::int32_t argc,
    edk::abi::mdata_inf* args,
    std::uint32_t resolution_ms) noexcept;

} // namespace edk_lib::spec
