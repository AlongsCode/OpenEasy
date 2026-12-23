#include "../library.hpp"

// 命令 2「编码转换_转换」

namespace {
    conversion::Output fn_Global_iconv_iconv(
        std::int32_t 转换句柄,
        edk::bytes_view 被转换数据,
        conversion::Status 执行结果) {
        return conversion::convert(转换句柄, 被转换数据, 执行结果);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(iconv, 2, iconv_fn_Global_iconv_iconv, fn_Global_iconv_iconv,
    (edk::command_desc{"编码转换_转换", "iconv_iconv",
        "对指定数据进行编码转换，返回转换后的数据。对同一个“转换句柄”，可多次执行本命令，直到该句柄被关闭。如果执行失败，将返回空字节集，同时设置参数“执行结果”为“假”。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("转换句柄", "必须是“编码转换_打开()”命令所返回的句柄。"),
    edk::arg("被转换数据"),
    edk::arg("执行结果", "如果提供本参数，其中将被写入本命令的执行结果——执行成功时为真，执行失败时为假。"))
