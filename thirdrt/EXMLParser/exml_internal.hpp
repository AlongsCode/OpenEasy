#pragma once

// EXMLParser 内部共享头：隔离命名空间封装 pugixml v1.16 与内部辅助接口。

#include "library.hpp"
#include "exml_api.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100 4127 4244 4267 4456 4457 4458 4459 4702 4706 4996)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif

// pugixml 以私有命名空间 edk_exml_pugi_internal 编译；实现部分只在 exml_engine.cpp
// 中编译一次（定义 EXML_COMPILE_PUGIXML_IMPL），其余编译单元只引用声明。
#define PUGIXML_NO_XPATH
#define PUGIXML_NO_STL
#define PUGIXML_NO_EXCEPTIONS
#if defined(__GNUC__) || defined(__clang__)
#define PUGIXML_API __attribute__((visibility("hidden")))
#endif
#define pugi edk_exml_pugi_internal
#include "third_party/pugixml/pugixml.hpp"
#ifdef EXML_COMPILE_PUGIXML_IMPL
#include "third_party/pugixml/pugixml.cpp"
#endif
#undef pugi

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace edk_lib::exml_lib::detail {

namespace pugi_ns = ::edk_exml_pugi_internal;
using pugi_ns::encoding_auto;
using pugi_ns::encoding_latin1;
using pugi_ns::encoding_utf8;
using pugi_ns::node_cdata;
using pugi_ns::node_element;
using pugi_ns::node_pcdata;
using pugi_ns::parse_cdata;
using pugi_ns::parse_escapes;
using pugi_ns::parse_trim_pcdata;
using pugi_ns::status_ok;
using pugi_ns::xml_attribute;
using pugi_ns::xml_document;
using pugi_ns::xml_node;
using pugi_ns::xml_node_type;
using pugi_ns::xml_parse_result;

struct XmlTree {
    std::mutex mtx;
    xml_document doc;
};

// 句柄注册表操作（定义于 exml_engine.cpp）
[[nodiscard]] void* get_receiver(abi::mdata_inf* args, std::int32_t argc) noexcept;
[[nodiscard]] std::shared_ptr<XmlTree> lookup_tree(const void* obj) noexcept;
void release_obj_tree(void* obj) noexcept;
bool install_obj_tree(void* obj, std::shared_ptr<XmlTree> tree);

// 节点路径、属性查询、通配符匹配与 Base64 辅助
[[nodiscard]] bool split_node_path(std::string_view path, std::vector<std::string_view>& segments);
[[nodiscard]] bool parse_at_index(std::string_view seg, std::size_t& index_1based) noexcept;
[[nodiscard]] xml_node resolve_node_path(const xml_document& doc, std::string_view path_utf8, std::size_t* out_depth = nullptr);
[[nodiscard]] xml_attribute resolve_attr(xml_node node, std::string_view attr_utf8) noexcept;
[[nodiscard]] std::string get_node_value_utf8(xml_node node);
bool set_node_value_utf8(xml_node node, std::string_view val_utf8, bool use_cdata);
[[nodiscard]] bool blur_match_host(std::string_view pat_host, std::string_view text_host) noexcept;
[[nodiscard]] bool collect_wildcard_nodes(
    const xml_document& doc,
    std::string_view path_host,
    std::vector<xml_node>& matched,
    std::size_t* out_depth = nullptr);
[[nodiscard]] std::string base64_encode(std::span<const std::uint8_t> data);
[[nodiscard]] bool base64_decode(std::string_view input, std::vector<std::uint8_t>& out);

[[nodiscard]] inline constexpr bool is_ascii_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

[[nodiscard]] inline std::string host_to_utf8(std::string_view sv) {
    // EXMLParser 声明 m_nLanguage = abi::lang::utf8，宿主字符串统一为 UTF-8。
    return std::string(sv);
}

[[nodiscard]] inline std::string utf8_to_host(std::string_view sv) {
    return std::string(sv);
}

// ABI 参数与返回值读写辅助（兼容动态宿主与静态编译）
inline void set_bool_ret(abi::mdata_inf* result, bool ok) noexcept {
    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
}

inline void set_int_ret(abi::mdata_inf* result, std::int32_t v) noexcept {
    if (result) {
        result->m_int = v;
    }
}

inline void set_text_ret(abi::mdata_inf* result, std::string_view text) noexcept {
    if (result) {
        result->m_pText = edk::host::clone_text(text);
    }
}

inline void set_bin_ret(abi::mdata_inf* result, std::span<const std::uint8_t> data) noexcept {
    if (result) {
        result->m_pBin = edk::host::clone_bin(data);
    }
}

inline void set_exec_result(abi::mdata_inf* args, std::int32_t argc, std::int32_t index, bool ok) noexcept {
    if (!args || index < 0 || index >= argc) {
        return;
    }
    const auto base = args[index].m_dtDataType & ~abi::dt_is_var;
    if (base == abi::sdt_bool && args[index].m_pBool != nullptr) {
        *args[index].m_pBool = ok ? 1 : 0;
    }
}

[[nodiscard]] inline bool read_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t index, std::string_view& out) noexcept {
    if (!args || index < 0 || index >= argc) {
        return false;
    }
    const auto& slot = args[index];
    const auto base = slot.m_dtDataType & ~abi::dt_is_var;
    if (base == abi::sdt_null) {
        return false;
    }
    const char* p = ((slot.m_dtDataType & abi::dt_is_var) != 0u)
        ? (slot.m_ppText ? *slot.m_ppText : nullptr)
        : slot.m_pText;
    out = p ? std::string_view(p) : std::string_view{};
    return true;
}

[[nodiscard]] inline bool read_optional_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t index, bool default_val) noexcept {
    if (!args || index < 0 || index >= argc) {
        return default_val;
    }
    const auto& slot = args[index];
    const auto base = slot.m_dtDataType & ~abi::dt_is_var;
    if (base == abi::sdt_null) {
        return default_val;
    }
    if ((slot.m_dtDataType & abi::dt_is_var) != 0u) {
        return (slot.m_pBool != nullptr) ? (*slot.m_pBool != 0) : default_val;
    }
    return slot.m_bool != 0;
}

inline bool write_out_text(abi::mdata_inf* args, std::int32_t argc, std::int32_t index, std::string_view text) noexcept {
    if (!args || index < 0 || index >= argc || args[index].m_ppText == nullptr) {
        return false;
    }
    char* cloned = edk::host::clone_text(text);
    if (!cloned) {
        return false;
    }
    if (*args[index].m_ppText != nullptr) {
        edk::host::free(*args[index].m_ppText);
    }
    *args[index].m_ppText = cloned;
    return true;
}

inline bool write_out_int(abi::mdata_inf* args, std::int32_t argc, std::int32_t index, std::int32_t value) noexcept {
    if (!args || index < 0 || index >= argc || args[index].m_pInt == nullptr) {
        return false;
    }
    *args[index].m_pInt = value;
    return true;
}

inline bool write_out_bin(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index, std::span<const std::uint8_t> data) noexcept {
    if (!args || index < 0 || index >= argc || args[index].m_ppBin == nullptr) {
        return false;
    }
    abi::byte_t* cloned = edk::host::clone_bin(data);
    if (!cloned) {
        return false;
    }
    if (*args[index].m_ppBin != nullptr) {
        edk::host::free(*args[index].m_ppBin);
    }
    *args[index].m_ppBin = cloned;
    return true;
}

inline bool write_out_text_ary(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index, const std::vector<std::string>& items) noexcept {
    if (!args || index < 0 || index >= argc || args[index].m_ppAryData == nullptr) {
        return false;
    }
    void* ary = edk::make_text_ary(items);
    if (!ary) {
        return false;
    }
    if (*args[index].m_ppAryData != nullptr) {
        edk::host::notify(
            abi::NotifySys::NrsFreeAry,
            abi::sdt_text,
            reinterpret_cast<abi::notify_param_t>(*args[index].m_ppAryData));
    }
    *args[index].m_ppAryData = ary;
    return true;
}

} // namespace edk_lib::exml_lib::detail
