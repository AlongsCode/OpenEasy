#include "../library.hpp"

// 类型 3「层」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {67, 68, 69, 70, 71, 72};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "层",
    .m_szEgName = "Layer",
    .m_szExplain = "实现了对动画帧的控制。",
    .m_nCmdCount = 6,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(EVectorAFrame, 3, dataType)
