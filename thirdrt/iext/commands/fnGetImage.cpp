#include "../units/tree.hpp"

// 命令 3「取图片」

namespace {
using namespace iext::units;

int getImage(Receiver<Tree> c, int index) { return c->get(c->at(index), TVIF_IMAGE).iImage; }
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "0 为项目一，1 为项目二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取图片",
    .m_szEgName = "GetImage",
    .m_szExplain = "返回指定项目的图片索引。如果该项目不存在，将返回 -1 ",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 3, iext_fnGetImage,
    edk::detail::invoke_thunk<&getImage>, command)
