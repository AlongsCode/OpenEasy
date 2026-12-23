#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 27「取文件内图标数」

namespace {
std::int32_t fnGetNumberOfIcons(std::string_view 图标所在文件) {
    return static_cast<int>(ExtractIconExW(edk::os::to_wide(图标所在文件).c_str(), -1, nullptr, nullptr, 0));
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext2, 27, iext2_fnGetNumberOfIcons, fnGetNumberOfIcons,
                     (edk::command_desc{"取文件内图标数", "GetNumberOfIcons", "返回指定文件中所包含的图标数目",
                                        2}),
                     edk::arg("图标所在文件", "本参数提供图标资源所在的文件名(譬如EXE、DLL或ICO等文件)"))
