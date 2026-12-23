#include "../components.hpp"

// 命令 25「写日期时间」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(25, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "序号或字段名",
        .m_szExplain = "本参数提供字段的序号或者字段名，只能为数值或文本型，序号值从 0 开始",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "日期时间",
        .m_szExplain = "本参数提供要写入的日期型数据",
        .m_dtType = abi::sdt_date_time,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "日期时间类型",
        .m_szExplain = "本参数提供要写入的日期时间型数据的类型，为以下值之一：0、日期时间型；1、日期型；2、时间型。注意：如果参数值被省略或为无效值，将视为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "写日期时间",
    .m_szEgName = "WriteDateTime",
    .m_szExplain = "通过序号或字段名写入日期型数据。返回一个逻辑型值，如果写成功返回真，否则返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(eDB, 25, edb_WriteRecord_COleDateTime,
    implement, command)
