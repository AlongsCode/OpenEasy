#include "../components.hpp"

// 命令 33「保存到ADTG」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(33, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "ADTG文件名",
        .m_szExplain = "本参数提供要写出到的ADTG文件名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "保存到ADTG",
    .m_szEgName = "SaveToADTG",
    .m_szExplain = "将数据库表用专用的\"Advanced Data Tablegram\"格式保存。返回一个逻辑值，如果保存ADTG文件成功返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 33, edb_SaveToADTG_RS,
    implement, command)
