#include "../components.hpp"

// 命令 9「捕获视频」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    // args[0] 是接收者。
    twain_components::call(9,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否使用默认值",
        .m_szExplain = "本参数表示是否使用硬件默认的参数。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "文件名",
        .m_szExplain = "本参数表示捕获的数据存放的文件名。如文件名为空，则表示只捕获不保存为文件。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "几毫秒一帧",
        .m_szExplain = "本参数表示几毫秒捕获一帧数据。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 66,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否显示提示对话框",
        .m_szExplain = "本参数表示是否显示提示对话框让用户来选择是否捕获。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否鼠标左键单击时结束",
        .m_szExplain = "本参数表示是否鼠标左键单击时结束捕获。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否鼠标右键单击时结束",
        .m_szExplain = "本参数表示是否鼠标右键单击时结束捕获。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "捕获时间",
        .m_szExplain = "本参数表示捕获的时间，-1表示不限时间(单位为秒)。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = -1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "捕获视频",
    .m_szEgName = "StartCapture",
    .m_szExplain = "捕获视频到文件(avi格式)。",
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

EDK_DEFINE_NAMED_RAW_CMD(twain, 9, twain_fnStartCapture,
    implement, command)
