#include "../units/tree.hpp"

// 命令 7「置图片」

namespace {
using namespace iext::units;

bool setImage(Receiver<Tree> c, int index, int value) {
    TVITEMW item{};
    item.hItem = c->at(index);
    item.mask = TVIF_IMAGE;
    item.iImage = value;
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
    .m_szName = "置图片",
    .m_szEgName = "SetImage",
    .m_szExplain = "设置在指定项目首部所显示图片的索引。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 7, iext_fnSetImage,
    edk::detail::invoke_thunk<&setImage>, command)
