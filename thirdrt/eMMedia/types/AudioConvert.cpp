#include "../components.hpp"

// 类型 7「音频转换」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {71, 75, 76, 77, 78, 72, 73, 74};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "音频转换",
    .m_szEgName = "AudioConvert",
    .m_szExplain = "本对象提供了对音频格式转换的支持。目前支持wav到mp3，mp3到wav以及wav到其他支持格式的转换。部分功能需要DirectX支持，转换的成功与否依赖于您Windows系统中关于音频的编码器和解码器。",
    .m_nCmdCount = 8,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1014u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = &support_components::Type7::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(eMMedia, 7, dataType)
