#include "../library.hpp"
#include "../exml_api.hpp"

#ifndef __E_STATIC_LIB
// 类型 0「XML树」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
    30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
};

const abi::lib_data_type_element elements[] = {
    {
        .m_dtType = abi::sdt_int,
        .m_pArySpec = nullptr,
        .m_szName = "创建标志",
        .m_szEgName = "CreateFlag",
        .m_szExplain = "1为已经创建 0为没有创建",
        .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden,
        .m_nDefault = 0,
    },
    {
        .m_dtType = edk_lib::exml_lib::kPtrSdt,
        .m_pArySpec = nullptr,
        .m_szName = "XML根节点的指针",
        .m_szEgName = "pXMLRootNode",
        .m_szExplain = "",
        .m_dwState = abi::ElementState::Hidden,
        .m_nDefault = 0,
    },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "XML树",
    .m_szEgName = "EXMLParser",
    .m_szExplain = "该数据类型提供对W3C标准XML文件的读写支持",
    .m_nCmdCount = 33,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 2,
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(EXMLParser, 0, dataType)
#endif
