#include "../library.hpp"

// 类型 1「滚动页面」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "此类句柄", .m_szEgName = "SurfaceHandle",
      .m_szExplain = "这个类的句柄,无句柄时为0。", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "滚动页面",
    .m_szEgName = "CDXLayer",
    .m_szExplain = "本数据类型支持平滑的滚动页面。",
    .m_nCmdCount = 12,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::Hidden | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(EdirectX, 1, dataType)
