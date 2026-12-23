#include "../library.hpp"

// 命令 5「映射资源」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲映射的资源路径",
        .m_szExplain = "该参数可以为局域网中的共享文件夹或共享打印机的路径，比如“\\\\Prog5\\共享测试”，“\\\\Prog5\\惠普打印机”",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "欲映射到的本地设备名称",
        .m_szExplain = "比如“Y:”，“LPT1”。如果本参数省略，系统将自动选择一个可用的设备名称",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "用户名",
        .m_szExplain = "访问指定的共享使用的用户名。如果本参数省略，将使用系统默认值",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "密码",
        .m_szExplain = "访问指定的共享使用的密码。如果本参数省略，将使用系统默认值",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否提示错误",
        .m_szExplain = "本参数指定当用户名或密码错误时，是否提示重新输入。如果提供的用户名或密码有误，且本参数为假，该命令将失败。如果本参数省略，默认值为“真”",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否自动重新连接",
        .m_szExplain = "本参数指定是否在下次登陆计算机时自动重新连接该映射驱动器。如果本参数省略，默认值为“真”",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "映射资源",
    .m_szEgName = "MapRes",
    .m_szExplain = "映射一个局域网内的共享资源到本地驱动器。成功返回映射到本地的驱动器名称（比如“X:”），失败返回空文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 5, wnet_fnWNetMapRes,
    wnet::invoke<wnet::Command::Map>, command)
