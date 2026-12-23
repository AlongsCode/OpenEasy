#include "../library.hpp"

// 命令 54「设置材质」

namespace {
    void implement(
        std::int32_t 应用面,
        std::int32_t 参数名称,
        edk::any_arg 参数值) {
        easygl::param(54, 应用面, 参数名称, 参数值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "应用面",
        .m_szExplain = "参数值可以为以下常量：\r\n   1028、#正面； 1029、#背面； 1030、#正面和背面；\r\n",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数名称",
        .m_szExplain = "参数值可以为以下常量：\r\n\t4608、#环境光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，多余部分无效；\r\n\t4609、#漫反射光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，多余部分无效；\r\n\t4610、#镜面光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，多余部分无效；\r\n\t5632、#散射光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，多余部分无效；\r\n\t5633、#亮光，参数值为范围在[0，128]内的非数组数值；\r\n\t5634、#环境光和漫反射光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，多余部分无效；\r\n\t5635、#颜色索引，参数值为非数组数值",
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
    .m_szName = "设置材质",
    .m_szEgName = "glMaterial",
    .m_szExplain = nullptr,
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

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 54, opengl__glMaterial,
    edk::detail::invoke_thunk<&implement>, command)
