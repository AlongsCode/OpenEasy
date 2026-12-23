#include "../library.hpp"

// 命令 66「生成纹理坐标」

namespace {
    void implement(
        std::int32_t 坐标量,
        std::int32_t 映射值,
        edk::any_arg 坐标值) {
        easygl::param(66, 坐标量, 映射值, 坐标值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "坐标量",
        .m_szExplain = "参数值可以为以下常量：\r\n\t8192、#S分量； \r\n\t8193、#T分量；\r\n",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "映射值",
        .m_szExplain = "参数值可以为以下常量：\r\n\t9472、#纹理生成模式，坐标值可以为以下常量：\r\n\t\t9216、#观测线性插值； \r\n\t\t9217、#模型线性插值； \r\n\t\t9218、#纹理贴图形状；\r\n\t9473、#模型平面，四维数组，为生成纹理坐标的方程指定四个相应的参数，多余部分无效；\r\n\t9474、#观测平面，四维数组，为生成纹理坐标的方程指定四个相应的参数，多余部分无效；",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "坐标值",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "生成纹理坐标",
    .m_szEgName = "glTexGen",
    .m_szExplain = "需要生成纹理号",
    .m_shtCategory = 7,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 66, opengl__glTexGen,
    edk::detail::invoke_thunk<&implement>, command)
