#include "../components.hpp"

// 命令 26「取乐器序号」

namespace {
void fnGetInstrument(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(26, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "通道",
        .m_szExplain = "该参数指定乐器序号的通道，从0 ~ 15",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取乐器序号",
    .m_szEgName = "GetInstrument",
    .m_szExplain = "获取指定通道当前使用的乐器序号，乐器序号从1开始",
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

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 26, eMMedia_GetInstrument,
    fnGetInstrument, command)
