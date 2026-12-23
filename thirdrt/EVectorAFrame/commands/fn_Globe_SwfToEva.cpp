#include "../units/eva.hpp"

// 命令 0「转换为易动画」

namespace {
    std::string fn_Globe_SwfToEva(edk::bytes_view 源数据, edk::byref<edk::bytes> 目的数据) {
        try { 目的数据.set(eva::from_swf(源数据));return {}; }
        catch (const std::exception& e) {return e.what();}
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EVectorAFrame, 0, evectoraframe_fn_Globe_SwfToEva, fn_Globe_SwfToEva,
    (edk::command_desc{"转换为易动画", "SWF_To_EVA",
        "将SWF格式转换成EVA格式。如果成功返回值为空文本，否则返回出错信息。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("源数据", "本参数表示源数据，必须为SWF文件格式。"),
    edk::arg("目的数据", "本参数表示目的数据，存放转换后的EVA文件数据。"))
