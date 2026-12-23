#include "../components.hpp"

// 命令 0「选定来源」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(0,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否用默认选择",
        .m_szExplain = "本参数表示是否使用系统默认选择",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "来源选项",
        .m_szExplain = "-1表示弹出默认的对话框让用户选择,取值范围从1开始到“来源总数”属性所指定的数值，表示选择哪个来源。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "选定来源",
    .m_szEgName = "ChooseSource",
    .m_szExplain = "选择用哪个设备来获取图象,返回值:1表示选取了新的来源，2表示取消了选择，-1表示出错",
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

EDK_DEFINE_NAMED_RAW_CMD(twain, 0, twain_fnChooseSource,
    implement, command)
