#include "../library.hpp"

// 类型 1「搜索结果DEELX」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {3, 4, 6, 22, 7, 8, 9, 10, 11, 19, 20, 33, 21, 34, 43};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "搜索结果DEELX",
    .m_szEgName = "DeelxSearchResult",
    .m_szExplain = "本对象中记录了所匹配到的字符串在整个文本中的位置，以及各个捕获组的位置。",
    .m_nCmdCount = 15,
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

EDK_REG_TYPE_RECORD(DeelxRegEx, 1, dataType)
