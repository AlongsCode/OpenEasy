#include "../library.hpp"

// 命令 5「等待线程」

namespace {
// Intentionally NOT noexcept so Linux pthread_cancel (__forced_unwind) during WaitThread
// propagates cleanly instead of triggering std::terminate().
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (!args || argc < 1) {
        edk_lib::ethread::write_bool_result(result, false);
        return;
    }
    const std::uintptr_t handle = edk_lib::ethread::read_ptr_arg(args[0]);
    const bool has_timeout = (argc >= 2 && args[1].m_dtDataType != abi::sdt_null);
    const std::int32_t timeout_ms = has_timeout ? args[1].m_int : -1;
    const bool ok = edk_lib::ethread::wait_thread(handle, timeout_ms, has_timeout);
    edk_lib::ethread::write_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "线程句柄",
        .m_szExplain = "可通过“启动线程”的第三个参数获取线程句柄。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::ethread::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "等待时间",
        .m_szExplain = "指定等待时间，单位为毫秒。如果为0或负数，或被省略，表示不限定等待时间。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "等待线程",
    .m_szEgName = "WaitThread",
    .m_szExplain = "等待，直到指定线程结束或等待超时才返回。返回真表示等待成功。注意，在Linux下暂不支持超时等待。",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EThread, 5, ethread_fnWaitThread,
    implement, command)
