#include "../library.hpp"

// 命令 4「输出」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    edk_lib::console::cmd_output(result, args, argc);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横坐标",
        .m_szExplain = "指定输出数据时光标的横坐标",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain = "指定输出数据时光标的纵坐标",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "保存当前光标",
        .m_szExplain = "是否保存当前光标位置",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "前景颜色",
        .m_szExplain = "前景即字体的颜色，颜色值为“控制台颜色”数据类型中定义的值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 8,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "背景颜色",
        .m_szExplain = "背景的颜色，颜色值为“控制台颜色”数据类型中定义的值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "输出数据",
        .m_szExplain = "待输出的数据",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "输出",
    .m_szEgName = "OutPut",
    .m_szExplain = "向控制台输出数据，如果“横坐标”或“纵坐标”为空，那么从当前光标位置开始输出",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(console, 4, console_elib_OutPut,
    implement, command)
