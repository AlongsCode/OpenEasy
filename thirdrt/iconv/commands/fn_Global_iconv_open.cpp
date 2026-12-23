#include "../library.hpp"

// 命令 1「编码转换_打开」

namespace {
    std::int32_t fn_Global_iconv_open(const char* 转换前的数据编码, const char* 转换后的数据编码) {
        return conversion::open(转换前的数据编码, 转换后的数据编码);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(iconv, 1, iconv_fn_Global_iconv_open, fn_Global_iconv_open,
    (edk::command_desc{"编码转换_打开", "iconv_open",
        "初始化编码转换环境，返回一个句柄，供后续“编码转换_转换()”命令使用。如果本命令返回值为-1，表示执行失败。本命令返回的有效句柄必须使用“编码转换_关闭()”命令关闭。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("转换前的数据编码", "可以使用本库中定义的以“编码_”开头的编码常量。编码名称不区分字母大小写。注意：如果指定的编码与“被转换数据”的实际编码不符，很可能导致编码转换失败。"),
    edk::arg("转换后的数据编码", "可以使用本库中定义的以“编码_”开头的编码常量。编码名称不区分字母大小写。"))
