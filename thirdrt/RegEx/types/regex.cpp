#include "../library.hpp"

// 类型 0「正则表达式」
#ifndef __E_STATIC_LIB
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {1, 2, 3, 4, 5, 6, 13, 0, 7, 15, 16};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = rx::kPtrSdt, .m_pArySpec = nullptr,
      .m_szName = "this", .m_szEgName = nullptr,
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_bool, .m_pArySpec = nullptr,
      .m_szName = "多行模式", .m_szEgName = "MultiLine",
      .m_szExplain = "指定在搜索、替换时，是否使用多行模式。\r\n    如果本成员值为真，字符“^”不仅匹配目标文本的开头，而且匹配目标文本中换行符（字符(10)，字符(13)或 #换行符）的后面；字符“$”不仅匹配目标文本的结尾，而且匹配目标文本中换行符的前面。否则字符“^”仅仅匹配目标文本的开头，“$”也仅仅匹配目标文本的结尾",
      .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 1 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "正则表达式",
    .m_szEgName = "regex",
    .m_szExplain = "一个正则表达式（regular expression）描述了一种文本匹配的模式，可以被用来检查一段文本是否符合某种特定的格式（匹配模式）或在一段文本中寻找、提取特定格式的子文本等。比如校验一段文本是否为有效的URL地址、从文本文件中提取所包含的E-Mail地址（请参考本支持库附带的例程）。关于正则表达式的更多知识，请查阅相关的书籍、资料。",
    .m_nCmdCount = static_cast<std::int32_t>(std::size(methods)),
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = static_cast<std::int32_t>(std::size(elements)),
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(RegEx, 0, dataType)
#endif
