#include "../library.hpp"

// 命令 64「设置纹理映射方式」

namespace {
    void implement(std::int32_t 处理方式, edk::any_arg 映射值) {
        easygl::param(64, 0, 处理方式, 映射值);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "处理方式",
        .m_szExplain = "参数值可以为以下常量：\r\n\t8704、#纹理映射模式；映射值可以为以下常量：\r\n\t\t8448、#调节处理；调节当前亮度和颜色 \r\n\t\t8849、#粘贴处理；不受颜色和亮度影响 \r\n\t\t3042、#混合测试；与原来色颜色进行混合测试。\r\n\t8705、#纹理映射颜色；映射值为范围在[0，1]内的四维数组，多余部分无效",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "映射值",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "设置纹理映射方式",
    .m_szEgName = "glTexEnv",
    .m_szExplain = nullptr,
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

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 64, opengl__glTexEnv,
    edk::detail::invoke_thunk<&implement>, command)
