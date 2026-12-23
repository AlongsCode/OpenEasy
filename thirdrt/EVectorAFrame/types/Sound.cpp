#include "../library.hpp"

// 类型 7「矢量声音」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {120, 121, 1, 122, 123, 124};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "handle", .m_szEgName = "handle",
      .m_szExplain = "handle", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "矢量声音",
    .m_szEgName = "Sound",
    .m_szExplain = "实现了对矢量声音的控制。",
    .m_nCmdCount = 6,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::Hidden | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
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

EDK_REG_TYPE_RECORD(EVectorAFrame, 7, dataType)
