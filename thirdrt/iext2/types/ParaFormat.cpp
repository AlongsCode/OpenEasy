#include "../library.hpp"

// 类型 4「段落格式」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_bool, .m_pArySpec = nullptr,
      .m_szName = "项目符引导", .m_szEgName = "Bullet",
      .m_szExplain = nullptr, .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "首行缩进", .m_szEgName = "StartIndent",
      .m_szExplain = "指定段落首行相对于编辑框左边框的缩进量，单位为点（1 / 72 英寸）", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "非首行缩进", .m_szEgName = "Indent",
      .m_szExplain = "指定段落中所有非首行相对于首行的缩进量，单位为点（1 / 72 英寸），可为负数以达到首行缩进的效果", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "右边缩进", .m_szEgName = "RightIndent",
      .m_szExplain = "指定段落右边相对于编辑框右边框的缩进量，单位为点（1 / 72 英寸）", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "对齐方式", .m_szEgName = "Alignment",
      .m_szExplain = "指定段落的对齐方式，可以为以下常量值之一： 1、#段落居左；2、#段落居中；3、#段落居右", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "段落格式",
    .m_szEgName = "ParaFormat",
    .m_szExplain = "本数据类型被超级编辑框的成员命令使用，用作指定文本段落的表现格式",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::None,
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 5,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 4, dataType)
