#include "../runtime.hpp"

// 命令 10「注册热键」

namespace {
    std::int32_t implement(
        std::int32_t 窗口句柄,
        std::int32_t 标签句柄,
        std::int32_t 功能键,
        std::int32_t 主热键) {
        return shell_ext::hotkey(窗口句柄,标签句柄,功能键,主热键);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 10, shellex_reghotkey_Cmd_1, implement,
    (edk::command_desc{"注册热键", "RegHotKey",
        "注册系统热键，返回一个热键标识，失败返回0。", 3}),
    edk::arg("窗口句柄", "窗口句柄"),
    edk::arg("标签句柄", "使用标签的反馈事件来接受热键，反馈事件中的第一个参数为热键标识，第二个参数无效"),
    edk::arg("功能键", "可以为：0-无功能键；1-CTRL键状态；2-SHIFT键状态；4-ALT键状态或各键状态值之和", abi::Raw(abi::ArgState::None), 0),
    edk::arg("主热键", "键代码，可以使用易语言中的键代码常量"))
