#pragma once

#include <edk.hpp>

#include <cstdint>

namespace edk_lib::spec {

// 平台指针宽度有符号整数元数据（SDT_INT_PTR）：32 位下为 32 位，64 位下为 64 位。
inline constexpr edk::abi::data_type_t kPtrSdt = edk::abi::sdt_int_ptr;

void write_ptr_result(edk::abi::mdata_inf* result, std::uintptr_t addr) noexcept;
[[nodiscard]] std::uintptr_t read_ptr_arg(const edk::abi::mdata_inf& arg) noexcept;
[[nodiscard]] edk::abi::notify_param_t read_optional_notify_param(
    const edk::abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept;

// 命令 1：取变量地址
[[nodiscard]] std::uintptr_t resolve_var_address(const edk::abi::mdata_inf& arg) noexcept;

// 命令 3：取变量数据地址
[[nodiscard]] std::uintptr_t resolve_var_data_addr(const edk::abi::mdata_inf& arg) noexcept;

// 命令 9：申请内存
[[nodiscard]] std::uintptr_t alloc_runtime_mem(std::int32_t size, bool zero_fill) noexcept;

// 命令 10：释放内存
void free_runtime_mem(std::uintptr_t addr) noexcept;

// 支持库卸载（NL_FREE_LIB_DATA）清理回调注册接口
using cleanup_fn_t = void (*)() noexcept;
void register_cleanup(cleanup_fn_t fn) noexcept;
void run_cleanups() noexcept;

} // namespace edk_lib::spec
