#include "../library.hpp"

// 命令 3「进入许可区」

namespace {
void implement(
    [[maybe_unused]] abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        return;
    }
    edk_lib::ethread::enter_critical_section(edk_lib::ethread::read_ptr_arg(args[0]));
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
    .m_szName = "进入许可区",
    .m_szEgName = "EnterCriticalSection",
    .m_szExplain = "根据已经创建的许可证进入指定许可代码区，在此线程未退出之前，其它线程如要通过同一个进入许可证进入该许可代码区则必须先等待此线程退出许可代码区，从而保证了指定许可代码区在任何时候都只能有一条线程进入并执行",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EThread, 3, ethread_fnEnterCriticalSection,
    implement, command)
