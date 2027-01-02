#pragma once

#include <edk.hpp>

#include <cstdint>
#include <iterator>

namespace edk_lib::ethread {

// x86 沿用 SDT_INT 兼容旧版，x64 使用 SDT_PTR 避免句柄截断。
inline constexpr edk::abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? edk::abi::sdt_ptr : edk::abi::sdt_int;

// ABI 参数与返回值读写辅助函数
void write_bool_result(edk::abi::mdata_inf* result, bool value) noexcept;
void write_ptr_result(edk::abi::mdata_inf* result, std::uintptr_t value) noexcept;
[[nodiscard]] std::uintptr_t read_ptr_arg(const edk::abi::mdata_inf& arg) noexcept;
[[nodiscard]] std::uintptr_t read_callable_addr(const edk::abi::mdata_inf& arg) noexcept;
[[nodiscard]] std::uintptr_t read_thread_param(
    const edk::abi::mdata_inf* args, std::int32_t argc) noexcept;
void write_ptr_out(edk::abi::mdata_inf& arg, std::uintptr_t value) noexcept;

// 导出命令操作 (0..7) 与卸载清理钩子
[[nodiscard]] bool create_thread(
    std::uintptr_t fn_addr,
    std::uintptr_t param,
    bool want_handle,
    std::uintptr_t& out_handle) noexcept;

[[nodiscard]] std::uintptr_t create_critical_section() noexcept;
[[nodiscard]] bool delete_critical_section(std::uintptr_t key) noexcept;
void enter_critical_section(std::uintptr_t key) noexcept;
void leave_critical_section(std::uintptr_t key) noexcept;

// Linux 下故意不加 noexcept，使 pthread_cancel (__forced_unwind) 在条件变量等待期间可正常栈展开。
[[nodiscard]] bool wait_thread(
    std::uintptr_t handle_val, std::int32_t timeout_ms, bool has_timeout);

[[nodiscard]] bool terminate_thread(std::uintptr_t handle_val) noexcept;
[[nodiscard]] bool close_thread_handle(std::uintptr_t handle_val) noexcept;
void cleanup_all() noexcept;

} // namespace edk_lib::ethread
