#include "../components.hpp"

// 类型 2「MIDI演奏」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "MIDI演奏",
    .m_szEgName = "MIDIPlay",
    .m_szExplain = "本对象提供对MIDI演奏的基本支持",
    .m_nCmdCount = 11,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1004u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type2::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 2, dataType)
