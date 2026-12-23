#include "../library.hpp"

// 命令 56「设置雾」

namespace {
    void implement(std::int32_t 参数名称, edk::any_arg 参数值) {
        easygl::param(56, 0, 参数名称, 参数值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "参数名称",
        .m_szExplain = "参数值可以为以下常量：\r\n\t2913、#雾索引，参数值为非数组数值；\r\n\t2914、#雾密度，参数值为范围在[0，+∞)内的非数组数值；\r\n\t2915、#雾起点，参数值为非数组数值；\r\n\t2916、#雾终点，参数值为非数组数值；\r\n\t2917、#雾模式，参数值可以为以下常量：\r\n\t\t2048、#雾模式1；\r\n\t\t2049、#雾模式2；\r\n\t\t9729、#线性\r\n\t2918、#雾颜色，参数值为范围在[0，1]内的四维数组，多余部分无效",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数值",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "设置雾",
    .m_szEgName = "glFog",
    .m_szExplain = "必须启用“#雾”后才有效。",
    .m_shtCategory = 6,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 56, opengl__glFog,
    edk::detail::invoke_thunk<&implement>, command)
