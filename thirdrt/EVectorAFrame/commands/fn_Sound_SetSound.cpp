#include "../components.hpp"

// 命令 123「置声音」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(123,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "声音数据",
        .m_szExplain = "要播放的声音数据。",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "采样率",
        .m_szExplain = "要设置声音的采样率(单位为: Hz)。可以取以下常量值之一：0、5500Hz；1、11000Hz；2、22000Hz；3、44000Hz。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "采样位数",
        .m_szExplain = "要设置声音的采样位数。可以为8或16。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "声道",
        .m_szExplain = "要设置声音的声道。可以取以下常量值之一：0、单声道；1、立体声道。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置声音",
    .m_szEgName = "SetSound",
    .m_szExplain = "设置要播放的声音数据。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 123, evectoraframe_fn_Sound_SetSound,
    implement, command)
