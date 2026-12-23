#include "../library.hpp"

// 类型 0「正则表达式DEELX」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 26, 5, 27, 14, 12, 35, 36, 37, 13, 15, 30, 38, 39, 16, 17, 31, 18, 32, 23, 28, 24, 25, 29, 40, 41, 42};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "正则表达式DEELX",
    .m_szEgName = "DeelxRegex",
    .m_szExplain = "封装了DEELX，支持 单行模式(SINGLELINE)、多行模式(MULTILINE)、全局模式(GLOBAL)、忽略大小写(IGNORECASE)、从右向左(RIGHTTOLEFT)、扩展模式(EXTENDED) 等常见匹配模式。支持与 Perl 兼容的正则表达式语法。注意，本支持库中的所有命令均为高级命令，要求使用者具有一定的正则表达式知识基础。",
    .m_nCmdCount = 29,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = &edk::object_handle_element
};

} // namespace

EDK_REG_TYPE_RECORD(DeelxRegEx, 0, dataType)
