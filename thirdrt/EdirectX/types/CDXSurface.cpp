#include "../library.hpp"

// 类型 10「页面」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "页面结构指针", .m_szEgName = "SURFACEPOINTER",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "页面",
    .m_szEgName = "CDXSurface",
    .m_szExplain = "本数据类型提供对显示画面的编辑的支持",
    .m_nCmdCount = 86,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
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

EDK_REG_TYPE_RECORD(EdirectX, 10, dataType)
