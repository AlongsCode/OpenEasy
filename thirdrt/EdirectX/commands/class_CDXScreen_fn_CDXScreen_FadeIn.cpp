#include "../library.hpp"

// 命令 76「淡入」

#ifndef __E_STATIC_LIB
namespace dx_meta_76 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "等待时间",
        .m_szExplain = "调色板淡入过程中的等待时间，取值范围是：0不等待，10大约1秒， 25大约2秒，50大约4秒，100大约8秒",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "调色板单元",
        .m_szExplain = "欲变换成的调色板单元数组",
        .m_dtType = abi::local_type(11),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "淡入",
    .m_szEgName = "FadeIn",
    .m_szExplain = "平滑的由当前的调色板转变成为参数调色板，这个方法仅仅适合8位颜色模式",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 76, edirectx_fn_CDXScreen_FadeIn, dx::entry<76>, dx_meta_76::command)
