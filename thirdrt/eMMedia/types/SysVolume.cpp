#include "../components.hpp"

// 类型 0「系统音量」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};

constexpr abi::event_info2 events[] = {
    { .m_szName = "音量改变", .m_szExplain = "当前对象所控制的音量被改变后触发此事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
    { .m_szName = "静音改变", .m_szExplain = "当前对象所控制的静音被改变后触发此事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "系统音量",
    .m_szEgName = "SysVolume",
    .m_szExplain = "本对象提供对控制Windows系统音量的支持",
    .m_nCmdCount = 11,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1005u,
    .m_nEventCount = 2,
    .m_pEventBegin = events,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 0, dataType)
