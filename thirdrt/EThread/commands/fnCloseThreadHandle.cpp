#include "../library.hpp"

// 命令 7「关闭线程句柄」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        edk_lib::ethread::write_bool_result(result, false);
        return;
    }
    const bool ok = edk_lib::ethread::close_thread_handle(
        edk_lib::ethread::read_ptr_arg(args[0]));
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
};

constexpr abi::cmd_info command{
    .m_szName = "关闭线程句柄",
    .m_szEgName = "CloseThreadHandle",
    .m_szExplain = "返回真表示已成功关闭线程句柄。在Linux下，如果线程已经结束，本命令可能返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(EThread, 7, ethread_fnCloseThreadHandle,
    implement, command)
