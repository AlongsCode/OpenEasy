#include "../library.hpp"

// 类型 10「打印信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "打印机名称", .m_szEgName = "DeviceName",
      .m_szExplain = "打印设备的名称。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "纸张方向", .m_szEgName = "Orientation",
      .m_szExplain = "指定打印纸的放置方向。可以为以下常量值之一： 1、#纵向； 2、#横向。如省略本参数，默认为“#纵向”。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "纸张类型", .m_szEgName = "PaperSize",
      .m_szExplain = "指定所使用的打印纸类型。可以为以下常量值之一：-1、自定义纸张（必须在后面参数中指定自定义纸张的大小）； 0、#默认纸； 1、#A3纸(297x420毫米)； 2、#A4纸(210x297毫米)； 3、#A5纸(148x210毫米)； 4、#B4纸(250x354毫米)； 5、#B5纸(182x257毫米)； 6、#四开(215x275毫米)； 7、#十六开(146x215毫米)； 8、#三十二开(97x151毫米)； 9、#信纸(216x279毫米)； 10、#法律用纸(216x355毫米)； 11、#行政用纸(184x266毫米)； 12、#声明(140x216毫米)； 13、#小报(279x432毫米)； 14、#笔记(216x279毫米)； 15、#帐本(432x279毫米)； 16、#对开纸(216x330毫米)。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 9 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "纸张宽度", .m_szEgName = "PaperWidth",
      .m_szExplain = "指定自定义纸张的宽度，单位为0.1毫米。只有当前面的“纸张”参数给定值为-1时，本参数才有作用且必须提供具体值。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "纸张高度", .m_szEgName = "PaperLength",
      .m_szExplain = "指定自定义纸张的高度，单位为0.1毫米。只有当前面的“纸张”参数给定值为-1时，本参数才有作用且必须提供具体值。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "打印份数", .m_szEgName = "Copies",
      .m_szExplain = "指定打印的份数。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 1 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "打印信息",
    .m_szEgName = "PrintInfo",
    .m_szExplain = "打印详细信息。",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = edk::dt_state_cross(),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 6,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(eAPI, 10, dataType)
