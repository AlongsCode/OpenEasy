#include "../library.hpp"

// 命令 11「调用易系统功能」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (!args || argc < 1) {
        edk_lib::spec::write_ptr_result(result, 0u);
        return;
    }
    const auto msg = static_cast<abi::NotifySys>(args[0].m_int);
    const auto param1 = edk_lib::spec::read_optional_notify_param(args, argc, 1);
    const auto param2 = edk_lib::spec::read_optional_notify_param(args, argc, 2);
    edk_lib::spec::write_ptr_result(result, edk::host::notify(msg, param1, param2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "功能号",
        .m_szExplain = "可以为易语言支持库开发手册中定义的以“NES_”,“NRS_”,“NAS_”开头的常量之一。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数一",
        .m_szExplain = "如果本参数被省略，默认为0。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::spec::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "参数二",
        .m_szExplain = "如果本参数被省略，默认为0。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = edk_lib::spec::kPtrSdt,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "调用易系统功能",
    .m_szEgName = "ESysFunction",
    .m_szExplain = "具体的功能号及其所对应的参数值和返回值，请参考易语言支持库开发手册。",
    .m_shtCategory = 4,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)),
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

EDK_DEFINE_NAMED_RAW_CMD(spec, 11, spec_fn_Global_ESysFunction,
    implement, command)
