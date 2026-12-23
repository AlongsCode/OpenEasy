#include "../components.hpp"

// 类型 3「录音音波」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {31, 32, 33, 34, 35, 36, 37};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "录音音波",
    .m_szEgName = "WaveInForm",
    .m_szExplain = "本对象提供对获取录音音波的支持",
    .m_nCmdCount = 7,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1006u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type3::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 3, dataType)
