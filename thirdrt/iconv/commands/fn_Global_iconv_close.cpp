#include "../library.hpp"

// 命令 3「编码转换_关闭」

namespace {
    bool fn_Global_iconv_close(std::int32_t 转换句柄) {
        return conversion::close(转换句柄);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(iconv, 3, iconv_fn_Global_iconv_close, fn_Global_iconv_close,
    (edk::command_desc{"编码转换_关闭", "iconv_close",
        "关闭由“编码转换_打开()”命令所返回的转换句柄，释放相关资源。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("转换句柄", "必须是“编码转换_打开()”命令所返回的句柄。"))
