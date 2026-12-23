#include "../components.hpp"

// 类型 16「高级分隔条」
namespace {

constexpr abi::unit_property properties[] = {
    { .m_szName = "左边", .m_szEgName = "left",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "顶边", .m_szEgName = "top",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "宽度", .m_szEgName = "width",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "高度", .m_szEgName = "height",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "标记", .m_szEgName = "tag",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "可视", .m_szEgName = "visible",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "禁止", .m_szEgName = "disable",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "鼠标指针", .m_szEgName = "MousePointer",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Cursor,
      .m_wState = abi::PropertyState::FixedSlotMask, .m_szzPickStr = nullptr },
    { .m_szName = "对齐", .m_szEgName = "Align",
      .m_szExplain = "与 VCL 中 TWinControl.Align 功能一致", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无\0上\0下\0左\0右\0平铺\0自定义\0" },
    { .m_szName = "最小尺寸", .m_szEgName = "MinSize",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "自动吸附", .m_szEgName = "AutoSnap",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "移动时显示方式", .m_szEgName = "ResizeStyle",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "无\0实心\0实时改变\0阴影\0" },
    { .m_szName = "默认渐变起始颜色", .m_szEgName = "DefaultColor1",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "默认渐结束始颜色", .m_szEgName = "DefaultColor2",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "高亮渐变起始颜色", .m_szEgName = "OverColor1",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "高亮渐变结束颜色", .m_szEgName = "OverColor2",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "渐变速度", .m_szEgName = "FadeSpeed",
      .m_szExplain = nullptr, .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::OsWindows, .m_szzPickStr = "慢\0中速\0快\0很快\0" },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "大小", .m_szExplain = nullptr,
      .m_dwState = abi::EventArgState::ByRef, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "正在改变大小", .m_szExplain = "当分隔条正在改变被分割组件的大小时引发该事件。可以修改返回值以指定新的大小。返回假阻止大小被改变，返回真或不返回值接受改变",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_bool },
    { .m_szName = "被移动", .m_szExplain = "当分隔条被移动到新的位置时引发该事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 0,
      .m_pEventArgInfo = nullptr, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "高级分隔条",
    .m_szEgName = "VCLRbSplitter",
    .m_szExplain = "",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 113u,
    .m_nEventCount = 2,
    .m_pEventBegin = events,
    .m_nPropertyCount = 17,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &vclbase_GetInterface_VCLRbSplitter,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(vclbase, 16, dataType)
