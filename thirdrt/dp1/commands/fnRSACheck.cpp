#include "../library.hpp"

// 命令 6「签名验证」

namespace {
    bool fnRSACheck(
        edk::bytes_view 待验证被签署字节集,
        std::string_view 签署结果文本,
        std::string_view 签署者公钥文本,
        std::string_view 签署者公共模数) {
        return edk_lib::dp1::rsa_verify(待验证被签署字节集, 签署结果文本, 签署者公钥文本, 签署者公共模数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(dp1, 6, dp1_fnRSACheck, fnRSACheck,
    (edk::command_desc{"签名验证", "RSACheck",
        "使用指定公钥和签署结果文本对被签署字节集数据进行验证，如验证通过则说明该字节集数据必定是此公钥拥有者（即签署者）所认可的，且签署后未经任何篡改。验证通过返回真，否则返回假", 2, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("待验证被签署字节集", nullptr),
    edk::arg("签署结果文本", "必须为“数字签名”命令所返回的结果"),
    edk::arg("签署者公钥文本", "为十六进制数值文本"),
    edk::arg("签署者公共模数", "为十六进制数值文本"))
