#include "../library.hpp"

// 类型 3「表格选择按钮」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "标题", .m_szEgName = "Text",
      .m_szExplain = "按钮上显示的文本。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "按钮ID", .m_szEgName = "CtlID",
      .m_szExplain = "用于区分多个按钮", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "宽度", .m_szEgName = "Width",
      .m_szExplain = "指定按钮宽度，0代表根据标题自动计算", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "高度", .m_szEgName = "Height",
      .m_szExplain = "指定按钮高度，0代表根据行高自动计算", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = "指定文本颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -1 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = "指定按钮的背景颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -1 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "边框颜色", .m_szEgName = "BorderColor",
      .m_szExplain = "指定边框颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "图标颜色", .m_szEgName = "IconColor",
      .m_szExplain = "指定图标颜色，或使用常量 #默认色（CLR_DEFAULT）", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = -16777216 },
    { .m_dtType = abi::sdt_bool, .m_pArySpec = nullptr,
      .m_szName = "选中", .m_szEgName = "Checked",
      .m_szExplain = "是否选中，默认为假", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "表格选择按钮",
    .m_szEgName = "EGridCheck",
    .m_szExplain = "本数据类型被高级表格的“置组件”命令使用，用作指定单元格内的选择按钮。",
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

EDK_REG_TYPE_RECORD(eGrid, 3, dataType)
