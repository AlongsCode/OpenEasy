#include "../library.hpp"

// 类型 6「表格进度条」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "标题", .m_szEgName = "Text",
      .m_szExplain = "进度条上显示的文本。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "位置", .m_szEgName = "Position",
      .m_szExplain = "进度条的现行位置", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "最小位置", .m_szEgName = "Minimum",
      .m_szExplain = "进度条的最小位置。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "最大位置", .m_szEgName = "Maximum",
      .m_szExplain = "进度条的最大位置。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 100 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = "指定文本颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = "指定进度条的背景颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "进度颜色", .m_szEgName = "Foreground",
      .m_szExplain = "指定进度条现行位置的颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "边框颜色", .m_szEgName = "BorderColor",
      .m_szExplain = "指定边框颜色，或使用常量 #默认色（CLR_DEFAULT）、#透明（CLR_NONE）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "表格进度条",
    .m_szEgName = "EGridProgress",
    .m_szExplain = "本数据类型被高级表格的“置组件”命令使用，用作指定单元格内的进度条。",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::None,
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = static_cast<std::int32_t>(std::size(elements)),
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eGrid, 6, dataType)
