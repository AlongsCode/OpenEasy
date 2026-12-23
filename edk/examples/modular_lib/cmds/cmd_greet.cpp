// cmds/cmd_greet.cpp
#include "../common.hpp"

std::string greet(std::string_view name) {
    return "你好，" + std::string(name) + "！😀";
}

EDK_DEFINE_CMD(modlib, /*id=*/2, greet, "现代问候", "返回 UTF-8 + Emoji 问候语", CAT_TEXT,
    edk::arg("名字", "称呼"));
