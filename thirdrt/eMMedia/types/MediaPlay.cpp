#include "../components.hpp"

// 类型 5「媒体播放」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {56, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 57, 79, 80};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "媒体播放",
    .m_szEgName = "MediaPlay",
    .m_szExplain = "本对象提供对媒体播放的支持，注意：本对象是架构在Windows MCI基础之上的，本对象提供了\"取别名\"方法，您可以通过该方法所得的文本，通过Windows API mciSendString等命令和本对象一起控制MCI播放。如果有媒体文件不能播放，请安装相应解码器",
    .m_nCmdCount = 16,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1012u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type5::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 5, dataType)
