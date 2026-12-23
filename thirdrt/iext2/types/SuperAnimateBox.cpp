#include "../components.hpp"

// 类型 1「高级影像框」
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
    { .m_szName = "播放位置", .m_szEgName = "PlayPositon",
      .m_szExplain = "本属性指定影像在窗口中的播放位置。仅在播放前设置有效", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "窗口内居中\0扩展到窗口\0自动调整窗口\0" },
    { .m_szName = "影像文件名", .m_szEgName = "AVIFileName",
      .m_szExplain = "本属性指定欲播放影像文件的名称", .m_shtType = abi::PropertyKind::FileName,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "请输入影像文件的名称：\0影像文件 (*.avi)|*.avi\0avi\0" "0" },
    { .m_szName = "播放速度", .m_szEgName = "Speed",
      .m_szExplain = "本属性值可以设置为大于 0 的小数，数值越小播放速度越快，数值为 1 则保持原定播放速度。具体计算公式为：实际播放速度 = 此属性值 X 影像文件内原定速度。仅在播放前设置有效", .m_shtType = abi::PropertyKind::Double,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "背景颜色", .m_szEgName = "BackColor",
      .m_szExplain = "本属性指定播放窗口的背景颜色", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "透明颜色", .m_szEgName = "TransColor",
      .m_szExplain = "本属性指定影像中透明部分的颜色，如果属性值为默认背景色则自动以影像内第一帧左上角第一点的颜色值作为透明色。仅在播放前设置有效", .m_shtType = abi::PropertyKind::ColorBack,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "播放", .m_szEgName = "play",
      .m_szExplain = "在设计阶段，指定本属性值为“播放”可使运行时影像文件在影像框被创建后自动开始播放。在运行阶段，通过改变此属性值可控制影像的播放、停止、暂停或继续。在运行阶段读取本属性值将始终得到0（播放）或1（停止），用作提供当前的播放状态", .m_shtType = abi::PropertyKind::PickInt,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = "播放\0停止\0暂停\0继续\0" },
    { .m_szName = "仅播放一次", .m_szEgName = "PlayOnce",
      .m_szExplain = "如果本属性值为真，则仅播放一次，否则无限次地循环播放。仅在播放前设置有效", .m_shtType = abi::PropertyKind::Bool,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "当前帧", .m_szEgName = "CurrentFrame",
      .m_szExplain = "本属性返回或设置当前播放帧的帧号，属性值范围为从 1 到当前影像文件全部帧数，支持在播放前设置", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::None, .m_szzPickStr = nullptr },
    { .m_szName = "全部帧数", .m_szEgName = "Frames",
      .m_szExplain = "本属性返回当前影像文件所包含的全部帧数", .m_shtType = abi::PropertyKind::Int,
      .m_wState = abi::PropertyState::ReadOnly, .m_szzPickStr = nullptr },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "高级影像框",
    .m_szEgName = "SuperAnimateBox",
    .m_szExplain = "相比起基本影像框，本组件可以播放更多格式的AVI文件",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = abi::DataTypeState::WindowUnit,
    .m_dwUnitBmpID = 11017u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 17,
    .m_pPropertyBegin = properties,
    .m_pfnGetInterface = &iext2_GetInterface_SuperAnimateBox,
    .m_nElementCount = 0,
    .m_pElementBegin = nullptr
};

} // namespace

EDK_REG_TYPE_RECORD(iext2, 1, dataType)
