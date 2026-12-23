#include "../library.hpp"

// 命令 1「解压数据」

namespace {
    edk::bytes fnUncompress(edk::bytes_view 字节集数据) {
        return edk_lib::dp1::uncompress_data(字节集数据);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(dp1, 1, dp1_fnUncompress, fnUncompress,
    (edk::command_desc{"解压数据", "Uncompress",
        "解压一个内含被压缩数据的字节集，返回被解压后的结果字节集。如果压缩失败，返回空字节集。注意解压后的数据也有可能是空字节集", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("字节集数据", "为命令提供所需的字节集数据"))
