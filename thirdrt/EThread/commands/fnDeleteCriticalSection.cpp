#include "../library.hpp"

// 命令 2「删除进入许可证」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        edk_lib::ethread::write_bool_result(result, false);
        return;
    }
    const bool ok = edk_lib::ethread::delete_critical_section(
        edk_lib::ethread::read_ptr_arg(args[0]));
    edk_lib::ethread::write_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "进入许可证",
        .m_szExplain = "本参数应提供由“创建进入许可证”命令所创建并返回的数值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::ethread::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除进入许可证",
    .m_szEgName = "DeleteCriticalSection",
    .m_szExplain = "删除由“创建进入许可证”命令所创建返回的进入许可证。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(EThread, 2, ethread_fnDeleteCriticalSection,
    implement, command)
