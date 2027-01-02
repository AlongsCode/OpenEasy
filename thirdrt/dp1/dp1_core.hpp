#pragma once

#include <edk.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace edk_lib::dp1 {

inline constexpr std::uint32_t kZipFileMark = 54398733u; // 0x033E0F0D (MY_ZIPFILE_MARK)

// 1. Zlib 数据压缩 / 解压（命令 0、1 及传统导出 Compress）
[[nodiscard]] std::int32_t compress_to_buffer(
    std::uint8_t* dest,
    std::uint32_t dest_len,
    const std::uint8_t* src,
    std::int32_t src_len) noexcept;

[[nodiscard]] edk::bytes compress_data(edk::bytes_view input) noexcept;
[[nodiscard]] edk::bytes uncompress_data(edk::bytes_view input) noexcept;

// 2. MD5 数据摘要（RFC 1321，命令 2 及传统导出 MGetMD5）
[[nodiscard]] std::array<std::uint8_t, 16> md5_digest(edk::bytes_view input) noexcept;
void md5_hex_to_buffer(edk::bytes_view input, char* out) noexcept;
[[nodiscard]] std::string md5_hex(edk::bytes_view input);

// 3. DES（VNC D3DES V5.09 兼容实现）与 RC4 加解密（命令 3、4）
[[nodiscard]] edk::bytes encrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo);

[[nodiscard]] edk::bytes decrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo);

// 4. RSA 数字签名与签名验证（命令 5、6）
[[nodiscard]] std::string rsa_sign(
    edk::bytes_view data,
    std::string_view priv_key_hex,
    std::string_view modulus_hex) noexcept;

[[nodiscard]] bool rsa_verify(
    edk::bytes_view data,
    std::string_view signature_hex,
    std::string_view pub_key_hex,
    std::string_view modulus_hex) noexcept;

} // namespace edk_lib::dp1
