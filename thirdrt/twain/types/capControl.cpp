#include "../components.hpp"

// 类型 2「视频设备」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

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
};

constexpr abi::event_arg_info2 event0Arguments[] = {
    { .m_szName = "图片", .m_szExplain = "参数值表示这一帧的数据(位图格式)",
      .m_dwState = abi::EventArgState::None, .m_dtDataType = abi::sdt_bin },
};

constexpr abi::event_info2 events[] = {
    { .m_szName = "收到一帧数据后", .m_szExplain = "当收到一帧数据后触发此事件。此事件只有在捕获状态下才触发。",
      .m_dwState = abi::EventState::OsWindows | abi::EventState::Version2, .m_nArgCount = 1,
      .m_pEventArgInfo = event0Arguments, .m_dtRetDataType = abi::sdt_null },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "视频设备",
    .m_szEgName = "capControl",
    .m_szExplain = "实现了对数码设备(动态图像)的控制",
    .m_nCmdCount = 13,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::WindowUnit | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 1004u,
    .m_nEventCount = 1,
    .m_pEventBegin = events,
    .m_nPropertyCount = 12,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &twain_components::Type2::GetInterface,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(twain, 2, dataType)
