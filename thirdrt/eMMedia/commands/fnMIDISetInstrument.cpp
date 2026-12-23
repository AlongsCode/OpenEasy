#include "../components.hpp"

// 命令 25「置乐器」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(25, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "乐器序号",
        .m_szExplain = "乐器序号范围为1至最大支持乐器数，最大支持乐器数可以通过\"取乐器数量\"方法取得",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "通道",
        .m_szExplain = "该参数指定设置乐器序号的通道，从0 ~ 15",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置乐器",
    .m_szEgName = "SetInstrument",
    .m_szExplain = "以指定的乐器序号设置当前MIDI设置要演奏的乐器，成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 25, emmedia_fnMIDISetInstrument,
    implement, command)
