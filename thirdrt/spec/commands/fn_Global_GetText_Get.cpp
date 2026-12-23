#include "../library.hpp"
#include "../spec_text.hpp"

// 命令 14「取文本_属性读取」

namespace {
    void fn_Global_GetText_Get(
        std::optional<edk::byref<std::string>> 半角双引号替换符,
        std::optional<edk::byref<std::string>> 全角左引号替换符,
        std::optional<edk::byref<std::string>> 全角右引号替换符,
        std::optional<edk::byref<std::string>> 文本替换符前缀) {
        const auto cfg = edk_lib::spec::get_text_settings_snapshot();
        if (半角双引号替换符) {
            半角双引号替换符->set(cfg.double_quote);
        }
        if (全角左引号替换符) {
            全角左引号替换符->set(cfg.cn_left_quote);
        }
        if (全角右引号替换符) {
            全角右引号替换符->set(cfg.cn_right_quote);
        }
        if (文本替换符前缀) {
            文本替换符前缀->set(cfg.text_prefix);
        }
    }
} // namespace

EDK_DEFINE_NAMED_CMD(spec, 14, spec_fn_Global_GetText_Get, fn_Global_GetText_Get,
    (edk::command_desc{"取文本_属性读取", "GetText_Get",
        "本命令用于获取“取文本”命令所使用的各项属性设置，结果将存入相应的参数变量中。", 4, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android)), abi::level::high}),
    edk::arg("半角双引号替换符"),
    edk::arg("全角左引号替换符"),
    edk::arg("全角右引号替换符"),
    edk::arg("文本替换符前缀"))
