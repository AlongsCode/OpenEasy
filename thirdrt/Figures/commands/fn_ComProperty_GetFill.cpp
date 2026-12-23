#include "../components.hpp"

// 命令 86「取填充属性」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(86, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "填充风格",
        .m_szExplain = "0:默认; 1:填充颜色; 2:填充底纹; 3:填充底图; 4:透明。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "填充颜色",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "底纹类型",
        .m_szExplain = "0：右斜线；1：直交叉线；2：斜交叉线；3：左斜线；4：横线；5：竖线；6：%5色点；7：10%色点；8：20%色点；9：25%色点；10：30%色点；11：40色点；12：50色点；13：60%色点；14：70%色点；15：75%色点；16：80%色点；17：90%色点；18：浅色上对角线；19：浅色下对角线；20：深色上对角线；21：深色下对角线；22：宽上对角线；23：宽下对角线；24：浅色竖线；25：浅色横线；26：窄竖线；27：窄横线；28：深色竖线；29：深色横线；30：上对角虚线；31：下对角虚线；32：横虚线；33：竖虚线；34：小纸屑；35：大纸屑；36：之字形；37：波浪形；38：对角砖形；39：横向砖形；40：纺织物；41：方格呢；42：草皮；43：虚格线；44：点式菱形；45：瓦形；46：棚架；47：球体；48：小网格；49：大网格；50：小棋盘；51：大棋盘；52：轮廓式菱形；53：实心菱形。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "底纹背景颜色",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "底图填充类型",
        .m_szExplain = "0：缩放；1：上边左；2：上边中；3：上边右；4：中间左；5：中间；6：中间右；7：下边左；8：下边中；9：下边右；10：平铺；11：无变形缩放平铺；12：无变形缩放居中。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取填充属性",
    .m_szEgName = "GetFill",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 86, figures_fn_ComProperty_GetFill,
    implement, command)
