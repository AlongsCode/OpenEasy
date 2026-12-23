#include "../library.hpp"

// 命令 117「删除纹理号」

namespace {
    std::int32_t implement(std::optional<std::int32_t> 需要删除的纹理号数量, edk::any_arg 纹理号数组) {
        return easygl::remove(需要删除的纹理号数量, 纹理号数组);
    }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "需要删除的纹理号数量",
        .m_szExplain = "默认删除纹理数组中所有的纹理号，否则删除数组中指定的前几项。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "纹理号数组",
        .m_szExplain = "保存了纹理号的数组。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除纹理号",
    .m_szEgName = "glDeleteTextures",
    .m_szExplain = "删除已经创建的纹理号，与纹理号相应的纹理将无法使用。返回实际删除的纹理号的数量",
    .m_shtCategory = 7,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(OPenGL, 117, opengl__glDeleteTextures,
    edk::detail::invoke_thunk<&implement>, command)
