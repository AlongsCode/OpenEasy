#include "../components.hpp"

// 命令 66「播放」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(66, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "播放位置",
        .m_szExplain = "该参数为播放位置，以毫秒为单位。默认为-1，表示从当前处播放",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "播放窗口",
        .m_szExplain = "指定播放窗口的窗口句柄。如果未指定此参数，或句柄非法，则自动使用之前“置句柄”指定的窗口句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "播放",
    .m_szEgName = "Play",
    .m_szExplain = "从指定位置开始播放。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 66, emmedia_fnMediaPlayPlay,
    implement, command)
