#include "../library.hpp"

// 命令 3「加密数据」

namespace {
    edk::bytes fnEncrypt(
        edk::bytes_view 字节集数据,
        std::string_view 密码文本,
        std::optional<std::int32_t> 加密算法) {
        return edk_lib::dp1::encrypt_data(字节集数据, 密码文本, 加密算法);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(dp1, 3, dp1_fnEncrypt, fnEncrypt,
    (edk::command_desc{"加密数据", "Encrypt",
        "加密一段字节集数据，返回加密后的结果字节集。如果失败，返回空字节集", 3, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("字节集数据", "为命令提供所需的字节集数据"),
    edk::arg("密码文本", nullptr),
    edk::arg("加密算法", "指定具体使用的加密算法，可以为以下常量值之一：1: #DES算法； 2: #RC4算法。加密和解密必须使用相同的算法，有关算法的具体说明请参阅有关文献。如果本参数被省略，则默认值为1，即DES算法"))
