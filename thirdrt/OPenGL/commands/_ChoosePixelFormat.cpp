#include "../library.hpp"

// 命令 0「选择像素格式」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    easygl::raw(0, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "设备句柄",
        .m_szExplain = "需要取得像素格式号的设备句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "像素格式",
        .m_szExplain = "为指定的设备选择的像素格式。",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "选择像素格式",
    .m_szEgName = "ChoosePixelFormat",
    .m_szExplain = "为指定的设备选择一个匹配的像素格式。成功返回像素格式号，失败返回0。",
    .m_shtCategory = 1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 0, opengl__ChoosePixelFormat,
    implement, command)
