#include "../library.hpp"
#include "../encoding/convert.hpp"

// 命令 0「内码转换」

namespace {
std::string fnCNCnv(std::string_view 待转换文本, std::int32_t 转换方式) {
    return cncnv::convert(待转换文本, 转换方式);
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    cncnv, 0, cncnv_fnCNCnv, fnCNCnv,
    (edk::command_desc{"内码转换", "CNCnv",
                       "将指定汉字编码的文本转换为另外一种编码方式，其中的非汉字部分不受影响，返回转换结果文本", 1,
                       static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("待转换文本", "本参数用作提供需要转换的文本"),
    edk::arg("转换方式", "可以为以下常量值之一： 1、#GBK到BIG5； 2、#BIG5到GBK； 3、#GBK繁体到简体； "
                         "4、#GBK简体到繁体； 5、#BIG5到GBK简体； 6、#GBK到SJIS； 7、#SJIS到GBK"))
