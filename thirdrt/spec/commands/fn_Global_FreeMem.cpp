#include "../library.hpp"

// 命令 10「释放内存」

namespace {
void implement(
    [[maybe_unused]] abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        return;
    }
    edk_lib::spec::free_runtime_mem(edk_lib::spec::read_ptr_arg(args[0]));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲释放的内存地址",
        .m_szExplain = "本参数应当是“申请内存”命令的返回值。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::spec::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "释放内存",
    .m_szEgName = "FreeMem",
    .m_szExplain = "释放由“申请内存”所获取的内存区域。内存区域被释放后，不允许再进行读写操作。",
    .m_shtCategory = 3,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(spec, 10, spec_fn_Global_FreeMem,
    implement, command)
