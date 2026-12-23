#include "../library.hpp"

// 命令 2「取数据摘要」

namespace {
    std::string fnGetMD5(edk::bytes_view 字节集数据) {
        return edk_lib::dp1::md5_hex(字节集数据);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(dp1, 2, dp1_fnGetMD5, fnGetMD5,
    (edk::command_desc{"取数据摘要", "GetMD5",
        "返回一段字节集数据的MD5数据摘要编码文本。不同数据的MD5码都不一样，因此本命令可以用作保证重要数据不会被篡改", 2, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("字节集数据", "为命令提供所需的字节集数据"))
