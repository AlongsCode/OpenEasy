#include "../library.hpp"

// 类型 3「字符格式」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "字体名称", .m_szEgName = "FontName",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = reinterpret_cast<std::intptr_t>("宋体") },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "字体大小", .m_szEgName = "FontSize",
      .m_szExplain = "单位为点（1 / 72 英寸）", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 9 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "纵向偏移", .m_szEgName = "yOffset",
      .m_szExplain = "指定字符相对于基线的纵向偏移值，单位为点（1 / 72 英寸）。如果为正值，则字符表现为上标，如果为负值，则字符表现为下标", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "效果", .m_szEgName = "Effects",
      .m_szExplain = "可以为以下常量值之一或之和： 1、#粗体；2、#斜体；4、#下划线；8、#删除线；16、#禁止更改", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "文本颜色", .m_szEgName = "TextColor",
      .m_szExplain = "指定字符显示时使用的前景颜色，如果为“#默认色”常量值，则自动使用 Windows 系统默认文本颜色", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = -16777216 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "字符格式",
    .m_szEgName = "CharFormat",
    .m_szExplain = "本数据类型被超级编辑框的成员命令使用，用作指定字符文本的表现格式",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::None,
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 5,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 3, dataType)
