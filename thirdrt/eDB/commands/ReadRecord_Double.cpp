#include "../components.hpp"

// 命令 27「读双精度」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(27, result, argc, args);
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
        .m_szName = "双精度变量",
        .m_szExplain = "本参数提供要读取到的双精度变量",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "读双精度",
    .m_szEgName = "ReadDouble",
    .m_szExplain = "通过序号或字段名读取双精度小数数据到变量中。返回一个逻辑型值，如果读成功返回真，否则返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(eDB, 27, edb_ReadRecord_Double,
    implement, command)
