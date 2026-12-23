#include "../units/tree.hpp"

// 命令 8「置选中图片」

namespace {
using namespace iext::units;

bool setSelImage(Receiver<Tree> c, int index, int value) {
    TVITEMW item{};
    item.hItem = c->at(index);
    item.mask = TVIF_SELECTEDIMAGE;
    item.iSelectedImage = value;
    return c->set(item);
}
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
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定图片组属性中的某张图片，从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置选中图片",
    .m_szEgName = "SetSelImage",
    .m_szExplain = "设置指定项目被选中后所显示图片的索引。成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 8, iext_fnSetSelImage,
    edk::detail::invoke_thunk<&setSelImage>, command)
