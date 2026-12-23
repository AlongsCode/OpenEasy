#include "../library.hpp"

// 命令 0「置入代码」
// 编译器内联指令（m_wReserved == 45）：与原版 spec.fne / krnln.fne 保持一致，
// 动态表中 m_pCmdsFunc[0] 与 NL_GET_CMD_FUNC_NAMES[0] 均为 nullptr。

extern "C" void EDK_CDECL spec_MachineCode(
    [[maybe_unused]] abi::mdata_inf* pRetData,
    [[maybe_unused]] std::int32_t nArgCount,
    [[maybe_unused]] abi::mdata_inf* pArgInf) noexcept {
}

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "代码数据",
        .m_szExplain = "欲置入到代码段中的机器指令码数据，可以是字节集数据或二进制文件名文本",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置入代码",
    .m_szEgName = "MachineCode",
    .m_szExplain = "在编译后文件代码段中当前语句位置置入指定的机器指令码数据",
    .m_shtCategory = 3,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 45,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace

EDK_REG_CMD_RECORD(spec, 0, -1, (::edk::cmd_slot{command, nullptr, nullptr}))
#endif
