#include "../library.hpp"

// 命令 0「压缩数据」

namespace {
    edk::bytes fnCompress(edk::bytes_view 字节集数据) {
        return edk_lib::dp1::compress_data(字节集数据);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(dp1, 0, dp1_fnCompress, fnCompress,
    (edk::command_desc{"压缩数据", "Compress",
        "压缩一段字节集数据，返回被压缩后的结果字节集。如果压缩失败，返回空字节集", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("字节集数据", "为命令提供所需的字节集数据"))
