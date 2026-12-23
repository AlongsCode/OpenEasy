#include "../components.hpp"

// 类型 0「数码设备」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 2, 3};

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
    { .m_szName = "来源总数", .m_szEgName = "SourceCount",
      .m_szExplain = "返回系统中可用的来源的总数。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "来源名称", .m_szEgName = "SourceName",
      .m_szExplain = "返回当前来源的名称。", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "当前来源", .m_szEgName = "SourceNo",
      .m_szExplain = "设置或返回当前的来源。取值范围从1开始到“来源总数”属性所指定的数值", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "错误信息", .m_szEgName = "ErrorText",
      .m_szExplain = "返回最后一条错误信息。", .m_shtType = abi::PropertyKind::Text,
      .m_wState = abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "像素类型", .m_szEgName = "PixelType",
      .m_szExplain = "设置或返回像素类型,可以为“像素类型”数据类型中的常量", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "横向分辨率", .m_szEgName = "ResulotionX",
      .m_szExplain = "设置或返回横向分辨率（dpi）。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "图像顶边", .m_szEgName = "ImageTop",
      .m_szExplain = "设置或返回图像顶边，单位为英寸。", .m_shtType = abi::PropertyKind::Double,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "图像底边", .m_szEgName = "ImageBottom",
      .m_szExplain = "设置或返回图像底边，单位为英寸。", .m_shtType = abi::PropertyKind::Double,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "图像左边", .m_szEgName = "ImageLeft",
      .m_szExplain = "设置或返回图像左边，单位为英寸。", .m_shtType = abi::PropertyKind::Double,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "图像右边", .m_szEgName = "ImageRight",
      .m_szExplain = "设置或返回图像右边，单位为英寸。", .m_shtType = abi::PropertyKind::Double,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
    { .m_szName = "纵向分辨率", .m_szEgName = "ResulotionY",
      .m_szExplain = "设置或返回纵向分辨率（dpi）。", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::CannotInit | abi::PropertyState::OsWindows, .m_szzPickStr = nullptr },
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "图片", .m_szExplain = "参数值表示本图片的数据",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_bin },
    { .m_szName = "图片宽度", .m_szExplain = "参数值表示本图片的宽度",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
    { .m_szName = "图片高度", .m_szExplain = "参数值表示本图片的高度",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_int },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "图片传送完毕", .m_szExplain = "当图片传送完毕时触发此事件",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 3,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "数码设备",
    .m_szEgName = "TwainControl",
    .m_szExplain = "实现了对数码设备(静态图像)的控制",
    .m_nCmdCount = 4,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | abi::DataTypeState::FunctionProvider | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1001u,
    .m_nEventCount = 1,
    .m_pEventBegin = events,
    .m_nPropertyCount = 19,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &twain_components::Type0::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(twain, 0, dataType)
