#include "../components.hpp"

// 原库 22 个「暂空」保留槽。
namespace {
void empty_slot(abi::mdata_inf* result, int, abi::mdata_inf*) {
    if (result) *result = {};
}

#ifndef __E_STATIC_LIB
constexpr abi::cmd_info reserved{
    .m_szName = "暂空",
    .m_szEgName = "IsValid",
    .m_szExplain = "暂空",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
#endif
} // namespace

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 29, evectoraframe_fn_Vector_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 30, EVectorAFrame_IsValid, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 31, EVectorAFrame_IsValid_2, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 32, EVectorAFrame_IsValid_3, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 33, EVectorAFrame_IsValid_4, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 58, evectoraframe_fn_Sprite_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 59, EVectorAFrame_IsValid_5, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 64, evectoraframe_fn_Frame_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 65, EVectorAFrame_IsValid_6, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 66, EVectorAFrame_IsValid_7, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 72, evectoraframe_fn_Layer_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 75, evectoraframe_fn_Shape_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 76, EVectorAFrame_IsValid_8, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 77, EVectorAFrame_IsValid_9, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 106, evectoraframe_fn_EditText_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 107, EVectorAFrame_IsValid_10, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 108, EVectorAFrame_IsValid_11, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 109, EVectorAFrame_IsValid_12, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 110, EVectorAFrame_IsValid_13, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 117, evectoraframe_fn_Button_Null, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 118, EVectorAFrame_IsValid_14, empty_slot, reserved)
EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 119, EVectorAFrame_IsValid_15, empty_slot, reserved)
