#include "../library.hpp"

// 命令 2「取子程序地址」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        edk_lib::spec::write_ptr_result(result, 0u);
        return;
    }
    edk_lib::spec::write_ptr_result(result, edk_lib::spec::read_ptr_arg(args[0]));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲获取其地址的子程序",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_sub_ptr,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子程序地址",
    .m_szEgName = "GetSubAddress",
    .m_szExplain = "返回指定子程序的内存代码地址（在内联汇编代码中可以在执行本命令后立即检查EAX寄存器获得）",
    .m_shtCategory = 3,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = edk_lib::spec::kPtrSdt,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(spec, 2, spec_fn_Global_GetSubAddress,
    implement, command)
