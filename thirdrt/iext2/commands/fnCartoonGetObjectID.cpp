#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 39「取标识值」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    int index = a.integer(1);
    r->m_int = -1;
    if (index >= 0 && size_t(index) < s.objects.size()) {
        auto it = s.objects.begin();
        std::advance(it, index);
        r->m_int = it->first;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "索引值",
        .m_szExplain = "参数值从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取标识值",
    .m_szEgName = "GetObjectID",
    .m_szExplain = "返回动画框中指定索引位置处物体的标识值，如果索引位置超出范围，将返回-"
                   "1。注意动画框中物体的保存顺序是按照其层次的从小到大顺序排列的",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 39, iext2_fnCartoonGetObjectID, iext2::run_command<implement>, command)
