#include "../library.hpp"

// 命令 1「创建进入许可证」

namespace {
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) noexcept {
    edk_lib::ethread::write_ptr_result(result, edk_lib::ethread::create_critical_section());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建进入许可证",
    .m_szEgName = "CreateCriticalSection",
    .m_szExplain = "创建并返回一个进入许可证数值，此许可证值用作进入程序中的指定许可代码区，以避免多线程冲突。成功返回非零整数值，失败返回0。所创建的许可证在不再使用后，必须使用“删除进入许可证”命令将其删除",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = edk_lib::ethread::kPtrSdt,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EThread, 1, ethread_fnCreateCriticalSection,
    implement, command)
