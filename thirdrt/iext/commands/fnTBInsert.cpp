#include "../units/bars.hpp"

// 命令 37「插入按钮」

namespace {
using namespace iext::units;

int tBInsert(Receiver<Toolbar> c, std::optional<int> position, std::optional<int> type, std::optional<int> image,
             std::optional<std::string_view> caption, std::optional<std::string_view> tip, std::optional<int> state) {
    int index = position.value_or(-1);
    if (index < 0 || index > int(c->buttons.size())) index = int(c->buttons.size());
    c->sync();
    Button b{image.value_or(-1), BYTE(state.value_or(0) ^ TBSTATE_ENABLED),
             button_styles[std::clamp(type.value_or(0), 0, 4)], std::string(caption.value_or("")),
             std::string(tip.value_or(""))};
    c->buttons.insert(c->buttons.begin() + index, std::move(b));
    c->render();
    return index;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "插入位置",
        .m_szExplain = "指定新按钮插入的位置索引，0 为栏目一，1 为栏目二，如此类推。如果提供 -1 ，则插入到工具条的尾部。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "类型",
        .m_szExplain = "按钮的类型可以为以下常量值之一： 0: #普通按钮； 1: #多选按钮； 2: #单选按钮； 3: #下拉按钮； 4: #分隔条。 如果本参数被省略，默认值为“#普通按钮”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定图片组属性中的某张图片，该图片将被显示在按钮表面。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "标题",
        .m_szExplain = "本参数指定显示在按钮下的标题文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "动态提示文本",
        .m_szExplain = "本参数指定当鼠标移动到按钮上并停留一段时间后所动态显示的提示文本。如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "按钮状态",
        .m_szExplain = "本参数指定按钮的存在状态。状态值为 0 或者以下常量值任意组合(相加)： 1: #选中； 2: #按下； 4: #禁止； 8: #隐藏； 16: #变灰。 其中“选中”状态在类型为多选按钮或单选按钮时有效，“按下”状态在类型为普通按钮时有效。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入按钮",
    .m_szEgName = "Insert",
    .m_szExplain = "将指定按钮插入到工具条中，返回插入后该按钮所处的位置",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 37, iext_fnTBInsert,
    edk::detail::invoke_thunk<&tBInsert>, command)
