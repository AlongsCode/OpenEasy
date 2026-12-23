#include "../components.hpp"

// 命令 53「取长度」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(53, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "曲目号",
        .m_szExplain = "该参数为要取长度的曲目号",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取长度",
    .m_szEgName = "GetLength",
    .m_szExplain = "获取指定曲目的时间长度，以毫秒为单位",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 53, emmedia_fnCDPlayGetLength,
    implement, command)
