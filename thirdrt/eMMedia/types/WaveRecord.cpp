#include "../components.hpp"

// 类型 1「录音」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {11, 12, 13, 14, 15, 16, 17, 18, 19};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "录音",
    .m_szEgName = "WaveRecord",
    .m_szExplain = "本对象提供对Wave格式录音的支持",
    .m_nCmdCount = 9,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1007u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type1::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 1, dataType)
