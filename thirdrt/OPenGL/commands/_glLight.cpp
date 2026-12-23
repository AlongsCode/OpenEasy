#include "../library.hpp"

// 命令 52「设置光源参数」

namespace {
    void implement(
        std::int32_t 光源号,
        std::int32_t 参数名称,
        edk::any_arg 参数值) {
        easygl::param(52, 光源号, 参数名称, 参数值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "光源号",
        .m_szExplain = "参数值可以为以下常量：\r\n\t16384、#零号光源；\r\n\t16385、#一号光源；\r\n\t16386、#二号光源；\r\n\t16387、#三号光源；\r\n\t16388、#四号光源；\r\n\t16389、#五号光源；\r\n\t16390、#六号光源；\r\n\t16391、#七号光源",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数名称",
        .m_szExplain = "参数值可以为以下常量：\r\n\t4608、#环境光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组 ，默认值为（0，0，0，1），多余部分无效；\r\n\t4609、#漫反射光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组 ，#零号光源的默认值为（1，1，1，1），其他光源的默认值为（0，0，0，1），多余部分无效；\r\n\t4610、#镜面光，参数值为范围在[0，1]内的表示红绿蓝混合通道颜色的四维数组，#零号光源的默认值为（1，1，1，1），其他光源的默认值为（0，0，0，1），多余部分无效；\r\n\t4611、#光源位置，参数值为四维数组，默认值（0，0，1，0），前面三位表示坐标，最后一位为0时，表示平行光。否则，表示点光源。多余部分无效；\r\n\t4612、#光源聚光方向，对聚光灯才有效。参数值为三维数组（0，0，-1），多余部分无效；\r\n\t4613、#光源聚光指数，对聚光灯才有效。参数值范围在[0，128]内的非数组数值，默认值0；\r\n\t4614、#点光源聚光截止角。参数值范围在[0，90]内和特殊值180的非数组数值，默认值180，表示不产生聚光效果，[0，90]内的数值表示使用聚光效果；\r\n\t4615、#常量衰减，对聚光灯才有效。参数值为非数组数值，默认值1；\r\n\t4616、#线形衰减，对聚光灯才有效。参数值为非数组数值，默认值0；\r\n\t4617、#二次方衰减，对聚光灯才有效。参数值为非数组数值，默认值0",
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
    .m_szName = "设置光源参数",
    .m_szEgName = "glLight",
    .m_szExplain = "必须启用“#光照”后才有效。",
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

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 52, opengl__glLight,
    edk::detail::invoke_thunk<&implement>, command)
