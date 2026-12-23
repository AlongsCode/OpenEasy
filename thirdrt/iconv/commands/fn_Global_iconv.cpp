#include "../library.hpp"

// 命令 0「编码转换」

namespace {
    conversion::Output fn_Global_iconv(
        edk::bytes_view 被转换数据,
        const char* 转换前的数据编码,
        const char* 转换后的数据编码,
        conversion::Status 执行结果) {
        return conversion::convert(被转换数据, 转换前的数据编码, 转换后的数据编码, 执行结果);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(iconv, 0, iconv_fn_Global_iconv, fn_Global_iconv,
    (edk::command_desc{"编码转换", "iconv",
        "将指定的数据从一种编码转换为另一种编码，返回转换后的数据。如果执行失败，将返回空字节集，同时设置参数“执行结果”为“假”。本命令相当于“编码转换_打开()”“编码转换_转换()”“编码转换_关闭()”三个命令的组合使用。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("被转换数据"),
    edk::arg("转换前的数据编码", "可以使用本库中定义的以“编码_”开头的编码常量。编码名称不区分字母大小写。注意：如果指定的编码与“被转换数据”的实际编码不符，很可能导致编码转换失败。"),
    edk::arg("转换后的数据编码", "可以使用本库中定义的以“编码_”开头的编码常量。编码名称不区分字母大小写。"),
    edk::arg("执行结果", "如果提供本参数，其中将被写入本命令的执行结果——执行成功时为真，执行失败时为假。"))
