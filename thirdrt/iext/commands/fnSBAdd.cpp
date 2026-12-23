#include "../units/bars.hpp"

// 命令 20「加入栏目」

namespace {
using namespace iext::units;

int sBAdd(Receiver<Status> c, std::optional<std::string_view> text, std::optional<int> width,
          std::optional<std::string_view> tip, std::optional<int> image, std::optional<int> type) {
    auto index = static_cast<int>(c->parts.size());
    if (index >= 256) return -1;
    c->parts.push_back({std::max(-1, width.value_or(50)), part_styles[std::clamp(type.value_or(0), 0, 2)],
                        image.value_or(-1), std::string(text.value_or("")), std::string(tip.value_or(""))});
    c->render();
    return index;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "栏目文本",
        .m_szExplain = "栏目文本指定栏目中的文本内容。如果本参数被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "宽度",
        .m_szExplain = "单位为像素，如果为 -1 ，表示一直到窗口的最右边。如果被省略，默认值为 50 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "动态提示文本",
        .m_szExplain = "动态提示文本仅当栏目只有图片但没有内容文本或者内容文本不能被全部显示的情况下才有效。如果本参数被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定图片组属性中的某张图片，该图片将被显示在栏目的首部。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "外观类型",
        .m_szExplain = "外观类型指定栏目的显示外观，可以为以下常量值之一： 0: #凹入； 1: #无边框； 2: #凸出。如果本参数被省略，默认值为“#凹入”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入栏目",
    .m_szEgName = "Add",
    .m_szExplain = "将指定栏目加入到状态条中，返回加入后该项目所处的位置",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 20, iext_fnSBAdd,
    edk::detail::invoke_thunk<&sBAdd>, command)
