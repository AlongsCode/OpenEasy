#include "../units/tree.hpp"

// 命令 16「加入项目」

namespace {
using namespace iext::units;

int add(Receiver<Tree> c, std::optional<int> parent, edk::any_arg text, edk::any_arg image, edk::any_arg selected,
        edk::any_arg data, edk::any_arg bold, edk::any_arg check) {
    const bool batch = (text.type() & abi::dt_is_ary) != 0;
    auto raw = batch && text.raw() ? text.raw()->m_pAryData : nullptr;
    if (batch && (!raw || *static_cast<const int*>(raw) != 1)) return -1;
    edk::array_view<std::string_view> titles(raw);
    auto owner = c->at(parent.value_or(-1));
    int result = -1;
    for (size_t i = 0; i < (batch ? titles.size() : 1); ++i) {
        auto number = [&](edk::any_arg a, int fallback) {
            if (a.is_null()) return fallback;
            if (!(a.type() & abi::dt_is_ary)) return a.as_int();
            if (!batch || !a.raw()->m_pAryData || *static_cast<const int*>(a.raw()->m_pAryData) != 1) return fallback;
            edk::array_view<int> values(a.raw()->m_pAryData);
            return values.empty() ? fallback : values[std::min(i, values.size() - 1)];
        };
        Node node;
        node.text = batch ? titles[i] : text.as_text();
        node.image = std::max(0, number(image, 0));
        node.selected = number(selected, -1);
        if (node.selected < 0) node.selected = node.image;
        node.data = number(data, 0);
        node.flags = (number(bold, 0) ? 1u : 0u) | (uint32_t(std::clamp(number(check, 0), -1, 14) + 1) << 28);
        auto h = c->add(owner, node);
        if (!h) return -1;
        if (!batch) result = c->index(h);
    }
    return batch ? 0 : result;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "父项目索引",
        .m_szExplain = "指定欲加入项目所处的父项目，0 为项目一，1 为项目二，如此类推。如果没有父项目（即欲加入项目为顶层项目），请提供值 -1 。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "项目文本",
        .m_szExplain = "如果欲加入一批项目，请提供单维数组数据",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定图片组属性中的某张图片，从 0 开始。如果欲加入一批项目，可以提供单维数组数据为每个被加入项目指定单独的图片索引值，也可以仅提供一个数值以应用于所有被加入项目。如果本参数被省略，所有被加入项目的图片索引都默认为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveAllType,
    },
    {
        .m_szName = "选中图片索引",
        .m_szExplain = "选中图片索引用于指定项目被选中后所显示的图片，-1 表示与图片索引一致。如果欲加入一批项目，可以提供单维数组数据为每个被加入项目指定单独的选中图片索引值，也可以仅提供一个数值以应用于所有被加入项目。如果本参数被省略，所有被加入项目的选中图片索引都默认为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveAllType,
    },
    {
        .m_szName = "项目数值",
        .m_szExplain = "指定与本项目相关联的数值。如果欲加入一批项目，可以提供单维数组数据为每个被加入项目指定单独的项目数值，也可以仅提供一个数值以应用于所有被加入项目。如果本参数被省略，所有被加入项目的项目数值都默认为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveAllType,
    },
    {
        .m_szName = "是否加粗",
        .m_szExplain = "指定本项目标题是否加粗显示。如果欲加入一批项目，可以提供单维数组数据为每个被加入项目单独指定是否加粗，也可以仅提供一个参数值以应用于所有被加入项目。如果本参数被省略，所有被加入项目的项目数值都默认为假。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveAllType,
    },
    {
        .m_szName = "检查框状态",
        .m_szExplain = "指定本项目的检查框状态，仅在属性“是否有检查框”为真时生效。如果欲加入一批项目，可以提供单维数组数据为每个被加入项目指定单独的检查框状态，也可以仅提供一个参数值以应用于所有被加入项目。如果本参数被省略，所有被加入项目的项目数值都默认为 0 。默认情况下，0：未选中，1：选中，2：半选中。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入项目",
    .m_szEgName = "Add",
    .m_szExplain = "将单个或一批项目加入到树型框中，如果仅加入一个项目，成功返回加入后该项目所处的位置，失败返回 -1 。如果成批加入项目，成功返回 0 ，失败返回 -1 。成批加入项目可以用作一次性快速加入大量项目到树型框中",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 16, iext_fnAdd,
    edk::detail::invoke_thunk<&add>, command)
