#include "../components.hpp"

// 类型 4「CD播放」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 70, 55};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "CD播放",
    .m_szEgName = "CDPlay",
    .m_szExplain = "本对象提供对CD播放的支持。注意：本对象是架构在Windows MCI基础之上的，本对象提供了\"取别名\"方法，您可以通过该方法所得的文本，通过Windows API mciSendString等命令和本对象一起控制MCI播放",
    .m_nCmdCount = 19,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1010u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type4::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 4, dataType)
