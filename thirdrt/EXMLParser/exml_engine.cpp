// EXMLParser 核心引擎：基于内联匿名命名空间隔离的官方 pugixml v1.16（零外部 pugi 符号泄漏）。
#include "library.hpp"
#include "exml_api.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if !defined(_WIN32) && defined(__has_include)
#if __has_include(<iconv.h>)
#define EXML_HAS_ICONV 1
#include <iconv.h>
#else
#define EXML_HAS_ICONV 0
#endif
#else
#define EXML_HAS_ICONV 0
#endif

// 内联 pugixml v1.16（仅内部可见，不导出 pugi::*）。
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

#define PUGIXML_NO_XPATH
#define PUGIXML_NO_STL
#define PUGIXML_NO_EXCEPTIONS
#define PUGIXML_HEADER_ONLY
#define pugi
#include "third_party/pugixml/pugixml.hpp"
#undef pugi

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace edk_lib::exml_lib {

namespace {

// ============================================================================
// 1. 线程安全句柄注册表与紧密打包的 XML树 对象布局
//    Element 0: int32_t CreateFlag   (offset 0, 4B)
//    Element 1: uintptr pXMLRootNode (offset 4, 4B on x86 / 8B on x64, 无填充对齐)
// ============================================================================
struct XmlTree {
    std::mutex mtx;
    xml_document doc;
};

struct TreeRegistry {
    std::mutex mtx;
    std::uintptr_t next_id = 1;
    std::unordered_map<std::uintptr_t, std::shared_ptr<XmlTree>> trees;
};

[[nodiscard]] TreeRegistry& registry() noexcept {
    static auto* reg = new TreeRegistry();
    return *reg;
}

inline void read_obj_state(const void* obj, std::int32_t& create_flag, std::uintptr_t& handle_id) noexcept {
    create_flag = 0;
    handle_id = 0;
    if (!obj) {
        return;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(obj);
    std::memcpy(&create_flag, bytes, sizeof(create_flag));
    std::memcpy(&handle_id, bytes + sizeof(std::int32_t), sizeof(handle_id));
}

inline void write_obj_state(void* obj, std::int32_t create_flag, std::uintptr_t handle_id) noexcept {
    if (!obj) {
        return;
    }
    auto* bytes = static_cast<std::uint8_t*>(obj);
    std::memcpy(bytes, &create_flag, sizeof(create_flag));
    std::memcpy(bytes + sizeof(std::int32_t), &handle_id, sizeof(handle_id));
}

[[nodiscard]] inline void* get_receiver(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    if ((args[0].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[0].m_ppCompoundData != nullptr) ? *args[0].m_ppCompoundData : nullptr;
    }
    return args[0].m_pCompoundData;
}

[[nodiscard]] inline std::shared_ptr<XmlTree> lookup_tree(const void* obj) noexcept {
    std::int32_t flag = 0;
    std::uintptr_t id = 0;
    read_obj_state(obj, flag, id);
    if (flag != 1 || id == 0) {
        return nullptr;
    }
    auto& reg = registry();
    std::lock_guard<std::mutex> lk(reg.mtx);
    const auto it = reg.trees.find(id);
    return (it != reg.trees.end()) ? it->second : nullptr;
}

inline void release_obj_tree(void* obj) noexcept {
    if (!obj) {
        return;
    }
    std::int32_t flag = 0;
    std::uintptr_t id = 0;
    read_obj_state(obj, flag, id);
    write_obj_state(obj, 0, 0);
    if (id == 0) {
        return;
    }
    std::shared_ptr<XmlTree> doomed;
    {
        auto& reg = registry();
        std::lock_guard<std::mutex> lk(reg.mtx);
        const auto it = reg.trees.find(id);
        if (it != reg.trees.end()) {
            doomed = std::move(it->second);
            reg.trees.erase(it);
        }
    }
}

inline bool install_obj_tree(void* obj, std::shared_ptr<XmlTree> tree) {
    if (!obj || !tree) {
        return false;
    }
    std::int32_t old_flag = 0;
    std::uintptr_t old_id = 0;
    read_obj_state(obj, old_flag, old_id);

    std::shared_ptr<XmlTree> doomed;
    std::uintptr_t new_id = 0;
    {
        auto& reg = registry();
        std::lock_guard<std::mutex> lk(reg.mtx);
        if (old_id != 0) {
            const auto it = reg.trees.find(old_id);
            if (it != reg.trees.end()) {
                doomed = std::move(it->second);
                reg.trees.erase(it);
            }
        }
        do {
            new_id = reg.next_id++;
            if (new_id == 0) {
                new_id = reg.next_id++;
            }
        } while (reg.trees.find(new_id) != reg.trees.end());
        reg.trees.emplace(new_id, std::move(tree));
    }
    write_obj_state(obj, 1, new_id);
    return true;
}

// ============================================================================
// 2. ABI 参数与输出槽辅助（不依赖 dt_is_var，安全兼容 krnln.fnr 与静态编译）
// ============================================================================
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

// ============================================================================
// 3. 跨平台编码转换（CP936 / GB18030 / UTF-8 / UTF-16 / UTF-32 / Latin-1）
// ============================================================================
[[nodiscard]] inline bool is_pure_ascii(std::string_view sv) noexcept {
    for (const char ch : sv) {
        if (static_cast<std::uint8_t>(ch) >= 0x80u) {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
[[nodiscard]] inline bool win_cp_to_utf8(std::string_view src, UINT cp, std::string& dst) {
    if (src.empty()) {
        dst.clear();
        return true;
    }
    if (src.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
        return false;
    }
    const int src_len = static_cast<int>(src.size());
    const int wlen = ::MultiByteToWideChar(cp, 0, src.data(), src_len, nullptr, 0);
    if (wlen <= 0) {
        return false;
    }
    std::wstring wide(static_cast<std::size_t>(wlen), L'\0');
    if (::MultiByteToWideChar(cp, 0, src.data(), src_len, wide.data(), wlen) != wlen) {
        return false;
    }
    const int ulen = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) {
        return false;
    }
    dst.assign(static_cast<std::size_t>(ulen), '\0');
    return ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, dst.data(), ulen, nullptr, nullptr) == ulen;
}

[[nodiscard]] inline bool win_utf8_to_cp(std::string_view src, UINT cp, std::string& dst) {
    if (src.empty()) {
        dst.clear();
        return true;
    }
    if (src.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
        return false;
    }
    const int src_len = static_cast<int>(src.size());
    const int wlen = ::MultiByteToWideChar(CP_UTF8, 0, src.data(), src_len, nullptr, 0);
    if (wlen <= 0) {
        return false;
    }
    std::wstring wide(static_cast<std::size_t>(wlen), L'\0');
    if (::MultiByteToWideChar(CP_UTF8, 0, src.data(), src_len, wide.data(), wlen) != wlen) {
        return false;
    }
    const int clen = ::WideCharToMultiByte(cp, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (clen <= 0) {
        return false;
    }
    dst.assign(static_cast<std::size_t>(clen), '\0');
    return ::WideCharToMultiByte(cp, 0, wide.data(), wlen, dst.data(), clen, nullptr, nullptr) == clen;
}
#endif

[[nodiscard]] inline std::string host_to_utf8(std::string_view sv) {
    // EXMLParser declares m_nLanguage = abi::lang::utf8; host strings are always UTF-8.
    return std::string(sv);
}

[[nodiscard]] inline std::string utf8_to_host(std::string_view sv) {
    return std::string(sv);
}

[[nodiscard]] inline bool gb18030_to_utf8(std::string_view raw, std::string& out) {
    if (raw.empty() || is_pure_ascii(raw)) {
        out.assign(raw);
        return true;
    }
#ifdef _WIN32
    if (win_cp_to_utf8(raw, 54936u, out)) {
        return true;
    }
    return win_cp_to_utf8(raw, 936u, out);
#elif EXML_HAS_ICONV
    const char* const candidates[] = {"GB18030", "GBK", "GB2312"};
    for (const char* enc : candidates) {
        iconv_t cd = ::iconv_open("UTF-8", enc);
        if (cd == reinterpret_cast<iconv_t>(-1)) {
            continue;
        }
        std::string buf(raw.size() * 2 + 16, '\0');
        char* in_ptr = const_cast<char*>(raw.data());
        std::size_t in_left = raw.size();
        std::size_t out_used = 0;
        bool ok = true;
        while (in_left > 0) {
            if (out_used == buf.size()) {
                buf.resize(buf.size() * 2);
            }
            char* out_ptr = buf.data() + out_used;
            std::size_t out_left = buf.size() - out_used;
            const std::size_t r = ::iconv(cd, &in_ptr, &in_left, &out_ptr, &out_left);
            out_used = static_cast<std::size_t>(out_ptr - buf.data());
            if (r == static_cast<std::size_t>(-1)) {
                if (errno == E2BIG) {
                    buf.resize(buf.size() * 2);
                    continue;
                }
                ok = false;
                break;
            }
        }
        ::iconv_close(cd);
        if (ok) {
            buf.resize(out_used);
            out = std::move(buf);
            return true;
        }
    }
    return false;
#else
    return false;
#endif
}

[[nodiscard]] inline char ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] inline bool ascii_ieq(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower(a[i]) != ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool is_ascii_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

[[nodiscard]] inline std::string extract_xml_decl_encoding(std::string_view raw) {
    std::size_t pos = 0;
    if (raw.size() >= 3 &&
        static_cast<std::uint8_t>(raw[0]) == 0xEFu &&
        static_cast<std::uint8_t>(raw[1]) == 0xBBu &&
        static_cast<std::uint8_t>(raw[2]) == 0xBFu) {
        pos = 3;
    }
    while (pos < raw.size() && is_ascii_ws(raw[pos])) {
        ++pos;
    }
    if (pos + 6 > raw.size() ||
        raw[pos] != '<' || raw[pos + 1] != '?' ||
        ascii_lower(raw[pos + 2]) != 'x' ||
        ascii_lower(raw[pos + 3]) != 'm' ||
        ascii_lower(raw[pos + 4]) != 'l' ||
        !is_ascii_ws(raw[pos + 5])) {
        return {};
    }
    const std::size_t limit = std::min<std::size_t>(raw.size(), pos + 512);
    const std::string_view head = raw.substr(pos, limit - pos);
    const std::size_t end = head.find("?>");
    if (end == std::string_view::npos) {
        return {};
    }
    const std::string_view decl = head.substr(5, end - 5);
    for (std::size_t i = 0; i + 8 < decl.size(); ++i) {
        if (i > 0 && !is_ascii_ws(decl[i - 1]) && decl[i - 1] != '"' && decl[i - 1] != '\'') {
            continue;
        }
        if (!ascii_ieq(decl.substr(i, 8), "encoding")) {
            continue;
        }
        std::size_t j = i + 8;
        while (j < decl.size() && is_ascii_ws(decl[j])) {
            ++j;
        }
        if (j >= decl.size() || decl[j] != '=') {
            continue;
        }
        ++j;
        while (j < decl.size() && is_ascii_ws(decl[j])) {
            ++j;
        }
        if (j >= decl.size() || (decl[j] != '"' && decl[j] != '\'')) {
            continue;
        }
        const char quote = decl[j++];
        const std::size_t val_start = j;
        while (j < decl.size() && decl[j] != quote) {
            ++j;
        }
        if (j < decl.size()) {
            std::string enc;
            enc.reserve(j - val_start);
            for (std::size_t k = val_start; k < j; ++k) {
                enc.push_back(ascii_lower(decl[k]));
            }
            return enc;
        }
    }
    return {};
}

[[nodiscard]] inline bool has_multibyte_3plus_utf8(std::string_view sv) noexcept {
    for (std::size_t i = 0; i < sv.size(); ++i) {
        const auto b = static_cast<std::uint8_t>(sv[i]);
        if (b >= 0xE0u) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline bool is_utf16_or_utf32_xml(std::span<const std::uint8_t> raw) noexcept {
    if (raw.size() >= 4) {
        if ((raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0xFEu && raw[3] == 0xFFu) ||
            (raw[0] == 0xFFu && raw[1] == 0xFEu && raw[2] == 0x00u && raw[3] == 0x00u) ||
            (raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0x00u && raw[3] == 0x3Cu) ||
            (raw[0] == 0x3Cu && raw[1] == 0x00u && raw[2] == 0x00u && raw[3] == 0x00u)) {
            return true;
        }
    }
    if (raw.size() >= 2) {
        if ((raw[0] == 0xFEu && raw[1] == 0xFFu) ||
            (raw[0] == 0xFFu && raw[1] == 0xFEu) ||
            (raw[0] == 0x00u && raw[1] == 0x3Cu) ||
            (raw[0] == 0x3Cu && raw[1] == 0x00u)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline bool parse_xml_bytes(std::span<const std::uint8_t> raw, xml_document& doc) {
    if (raw.empty()) {
        return false;
    }
    constexpr unsigned int kParseFlags = parse_cdata | parse_escapes | parse_trim_pcdata;

    xml_parse_result res{};
    if (is_utf16_or_utf32_xml(raw)) {
        res = doc.load_buffer(raw.data(), raw.size(), kParseFlags, encoding_auto);
    } else if (raw.size() >= 3 && raw[0] == 0xEFu && raw[1] == 0xBBu && raw[2] == 0xBFu) {
        res = doc.load_buffer(raw.data(), raw.size(), kParseFlags, encoding_utf8);
    } else {
        const std::string_view sv(reinterpret_cast<const char*>(raw.data()), raw.size());
        if (is_pure_ascii(sv)) {
            res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_utf8);
        } else {
            const std::string enc = extract_xml_decl_encoding(sv);
            const bool valid_u8 = edk::text::validate_utf8(sv).valid;
            std::string converted;

            if (enc == "iso-8859-1" || enc == "latin1" || enc == "latin-1") {
                res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_latin1);
            } else if (enc == "utf-8" || enc == "utf8") {
                if (valid_u8) {
                    res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_utf8);
                } else if (gb18030_to_utf8(sv, converted)) {
                    res = doc.load_buffer(converted.data(), converted.size(), kParseFlags, encoding_utf8);
                } else {
                    return false;
                }
            } else if (enc == "gb2312" || enc == "gbk" || enc == "gb18030" ||
                       enc == "cp936" || enc == "gb_2312-80" || enc == "ansi" || enc == "x-gbk") {
                if (edk::os::is_utf8_runtime() && valid_u8 && has_multibyte_3plus_utf8(sv)) {
                    res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_utf8);
                } else if (gb18030_to_utf8(sv, converted)) {
                    res = doc.load_buffer(converted.data(), converted.size(), kParseFlags, encoding_utf8);
                } else if (valid_u8) {
                    res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_utf8);
                } else {
                    return false;
                }
            } else {
                if (valid_u8) {
                    res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_utf8);
                } else if (gb18030_to_utf8(sv, converted)) {
                    res = doc.load_buffer(converted.data(), converted.size(), kParseFlags, encoding_utf8);
                } else {
                    res = doc.load_buffer(sv.data(), sv.size(), kParseFlags, encoding_latin1);
                }
            }
        }
    }

    if (res.status != status_ok) {
        return false;
    }
    const xml_node root = doc.document_element();
    if (!root) {
        return false;
    }
    // 文档必须仅包含单一根节点。
    if (root.previous_sibling() || root.next_sibling()) {
        return false;
    }
    return true;
}

[[nodiscard]] inline bool read_entire_file(std::string_view path_host, std::vector<std::uint8_t>& out) {
    if (path_host.empty()) {
        return false;
    }
#ifdef _WIN32
    const std::filesystem::path fpath = edk::os::to_path(path_host);
    if (fpath.empty()) {
        return false;
    }
    // Use shared access (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
    // instead of _wfopen_s (_SH_SECURE denies write sharing), matching legacy EXMLParser
    // so 导入() still succeeds when 打开文件() left an open #读写/#无限制 handle on the file.
    HANDLE h = ::CreateFileW(
        fpath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    struct HandleCloser {
        HANDLE handle = INVALID_HANDLE_VALUE;
        ~HandleCloser() {
            if (handle != INVALID_HANDLE_VALUE) {
                ::CloseHandle(handle);
            }
        }
    } closer{h};

    out.clear();
    std::array<std::uint8_t, 65536> chunk{};
    while (true) {
        DWORD n = 0;
        if (!::ReadFile(h, chunk.data(), static_cast<DWORD>(chunk.size()), &n, nullptr)) {
            return false;
        }
        if (n == 0) {
            return true;
        }
        out.insert(out.end(), chunk.data(), chunk.data() + n);
    }
#else
    const std::string path_str(path_host);
    std::FILE* fp = std::fopen(path_str.c_str(), "rb");
    if (!fp) {
        return false;
    }
    struct FileCloser {
        std::FILE* f = nullptr;
        ~FileCloser() {
            if (f) {
                std::fclose(f);
            }
        }
    } closer{fp};

    out.clear();
    std::array<std::uint8_t, 65536> chunk{};
    while (true) {
        const std::size_t n = std::fread(chunk.data(), 1, chunk.size(), fp);
        if (n > 0) {
            out.insert(out.end(), chunk.data(), chunk.data() + n);
        }
        if (n < chunk.size()) {
            return std::ferror(fp) == 0;
        }
    }
#endif
}

[[nodiscard]] inline bool write_entire_file(std::string_view path_host, std::span<const std::uint8_t> data) {
    if (path_host.empty()) {
        return false;
    }
#ifdef _WIN32
    const std::filesystem::path fpath = edk::os::to_path(path_host);
    if (fpath.empty()) {
        return false;
    }
    // Use shared access (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
    // instead of _wfopen_s (_SH_SECURE takes an exclusive lock), matching legacy EXMLParser
    // so 导出到文件() can overwrite files even if the program left an unclosed 打开文件() handle.
    HANDLE h = ::CreateFileW(
        fpath.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool ok = true;
    std::size_t offset = 0;
    while (offset < data.size()) {
        const std::size_t rem = data.size() - offset;
        const DWORD to_write = static_cast<DWORD>(std::min<std::size_t>(rem, 1u << 20));
        DWORD written = 0;
        if (!::WriteFile(h, data.data() + offset, to_write, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        offset += written;
    }
    if (!::CloseHandle(h)) {
        ok = false;
    }
    return ok;
#else
    const std::string path_str(path_host);
    std::FILE* fp = std::fopen(path_str.c_str(), "wb");
    if (!fp) {
        return false;
    }
    bool ok = true;
    if (!data.empty()) {
        ok = (std::fwrite(data.data(), 1, data.size(), fp) == data.size());
    }
    if (std::fclose(fp) != 0) {
        ok = false;
    }
    return ok;
#endif
}

// ============================================================================
// 4. 节点路径解析、属性解析、节点值读写、通配符匹配
// ============================================================================
[[nodiscard]] inline bool split_node_path(std::string_view path, std::vector<std::string_view>& segments) {
    segments.clear();
    if (path.empty() || path.front() == '/') {
        return false;
    }
    std::size_t start = 0;
    while (start < path.size()) {
        const std::size_t slash = path.find('/', start);
        if (slash == std::string_view::npos) {
            segments.push_back(path.substr(start));
            break;
        }
        if (slash == start) {
            // 连续 "//" 非法
            return false;
        }
        segments.push_back(path.substr(start, slash - start));
        start = slash + 1;
        // 尾随单个 '/' 合法且被忽略（对齐原版 XMLParser）
    }
    return !segments.empty();
}

[[nodiscard]] inline bool parse_at_index(std::string_view seg, std::size_t& index_1based) noexcept {
    if (seg.size() < 2 || seg[0] != '@') {
        return false;
    }
    std::size_t val = 0;
    for (std::size_t i = 1; i < seg.size(); ++i) {
        const char c = seg[i];
        if (c < '0' || c > '9') {
            return false;
        }
        const std::size_t digit = static_cast<std::size_t>(c - '0');
        if (val > ((std::numeric_limits<std::size_t>::max)() - digit) / 10u) {
            return false;
        }
        val = val * 10u + digit;
    }
    if (val == 0) {
        return false;
    }
    index_1based = val;
    return true;
}

[[nodiscard]] inline xml_node resolve_node_path(const xml_document& doc, std::string_view path_utf8, std::size_t* out_depth = nullptr) {
    std::vector<std::string_view> segs;
    if (!split_node_path(path_utf8, segs)) {
        return xml_node{};
    }
    if (out_depth) {
        *out_depth = segs.size();
    }
    xml_node cur = doc.document_element();
    if (!cur) {
        return xml_node{};
    }
    // 第 1 级（根节点）：若以 '@' 开头则仅精确接受 "@1"，否则精确匹配根节点名。
    if (segs[0].front() == '@') {
        if (segs[0] != "@1") {
            return xml_node{};
        }
    } else if (segs[0] != cur.name()) {
        return xml_node{};
    }

    for (std::size_t lvl = 1; lvl < segs.size(); ++lvl) {
        const std::string_view seg = segs[lvl];
        xml_node matched{};
        if (seg.front() == '@') {
            std::size_t target_idx = 0;
            if (!parse_at_index(seg, target_idx)) {
                return xml_node{};
            }
            std::size_t idx = 0;
            for (xml_node c = cur.first_child(); c; c = c.next_sibling()) {
                if (c.type() != node_element) {
                    continue;
                }
                ++idx;
                if (idx == target_idx) {
                    matched = c;
                    break;
                }
            }
        } else {
            for (xml_node c = cur.first_child(); c; c = c.next_sibling()) {
                if (c.type() == node_element && seg == c.name()) {
                    matched = c;
                    break;
                }
            }
        }
        if (!matched) {
            return xml_node{};
        }
        cur = matched;
    }
    return cur;
}

[[nodiscard]] inline xml_attribute resolve_attr(xml_node node, std::string_view attr_utf8) noexcept {
    if (!node || attr_utf8.empty()) {
        return xml_attribute{};
    }
    if (attr_utf8.front() == '@') {
        std::size_t target_idx = 0;
        if (!parse_at_index(attr_utf8, target_idx)) {
            return xml_attribute{};
        }
        std::size_t idx = 0;
        for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
            ++idx;
            if (idx == target_idx) {
                return a;
            }
        }
        return xml_attribute{};
    }
    for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
        if (attr_utf8 == a.name()) {
            return a;
        }
    }
    return xml_attribute{};
}

[[nodiscard]] inline std::string get_node_value_utf8(xml_node node) {
    if (!node) {
        return {};
    }
    std::string out;
    bool first = true;
    for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
        const xml_node_type t = c.type();
        if (t == node_pcdata || t == node_cdata) {
            const char* v = c.value();
            if (v && *v != '\0') {
                if (first) {
                    out.assign(v);
                    first = false;
                } else {
                    out.append(v);
                }
            }
        }
    }
    return out;
}

inline bool set_node_value_utf8(xml_node node, std::string_view val_utf8, bool use_cdata) {
    if (!node) {
        return false;
    }
    for (xml_node c = node.first_child(); c;) {
        xml_node next = c.next_sibling();
        const xml_node_type t = c.type();
        if (t == node_pcdata || t == node_cdata) {
            node.remove_child(c);
        }
        c = next;
    }
    if (val_utf8.empty()) {
        return true;
    }
    xml_node text_node = node.prepend_child(use_cdata ? node_cdata : node_pcdata);
    if (!text_node) {
        return false;
    }
    return text_node.set_value(val_utf8.data(), val_utf8.size());
}

// 迭代 O(N*M) 通配符匹配（消除原版指数级递归回溯 ReDoS 与 "**" 匹配 "" 的越界缺陷）
[[nodiscard]] inline bool blur_match_bytes(std::string_view pat, std::string_view text) noexcept {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star_p = std::string_view::npos;
    std::size_t star_t = 0;

    while (t < text.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == text[t])) {
            ++p;
            ++t;
        } else if (p < pat.size() && pat[p] == '*') {
            star_p = p++;
            star_t = t;
        } else if (star_p != std::string_view::npos) {
            p = star_p + 1;
            t = ++star_t;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') {
        ++p;
    }
    return p == pat.size();
}

[[nodiscard]] inline bool blur_match_utf8_cp(std::string_view pat, std::string_view text) noexcept {
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star_p = std::string_view::npos;
    std::size_t star_t = 0;

    while (t < text.size()) {
        const std::size_t tw = edk::text::utf8_char_bytes(text, t);
        if (p < pat.size() && pat[p] == '?') {
            ++p;
            t += tw;
        } else if (p < pat.size() && pat[p] == '*') {
            star_p = p++;
            star_t = t;
        } else if (p < pat.size()) {
            const std::size_t pw = edk::text::utf8_char_bytes(pat, p);
            if (pw == tw && std::memcmp(pat.data() + p, text.data() + t, pw) == 0) {
                p += pw;
                t += tw;
            } else if (star_p != std::string_view::npos) {
                p = star_p + 1;
                star_t += edk::text::utf8_char_bytes(text, star_t);
                t = star_t;
            } else {
                return false;
            }
        } else if (star_p != std::string_view::npos) {
            p = star_p + 1;
            star_t += edk::text::utf8_char_bytes(text, star_t);
            t = star_t;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') {
        ++p;
    }
    return p == pat.size();
}

[[nodiscard]] inline bool blur_match_host(std::string_view pat_host, std::string_view text_host) noexcept {
    if (edk::os::is_utf8_runtime()) {
        return blur_match_utf8_cp(pat_host, text_host);
    }
    return blur_match_bytes(pat_host, text_host);
}

[[nodiscard]] inline bool match_segment_against_node(
    std::string_view seg_host, std::string_view node_name_utf8) {
    if (edk::os::is_utf8_runtime()) {
        return blur_match_utf8_cp(seg_host, node_name_utf8);
    }
    const std::string node_host = utf8_to_host(node_name_utf8);
    return blur_match_bytes(seg_host, node_host);
}

inline void collect_wildcard_nodes_rec(
    xml_node cur,
    const std::vector<std::string_view>& segs_host,
    std::size_t lvl,
    std::vector<xml_node>& matched) {
    if (lvl == segs_host.size()) {
        matched.push_back(cur);
        return;
    }
    const std::string_view seg = segs_host[lvl];
    if (seg.front() == '@') {
        std::size_t target_idx = 0;
        if (!parse_at_index(seg, target_idx)) {
            return;
        }
        std::size_t idx = 0;
        for (xml_node c = cur.first_child(); c; c = c.next_sibling()) {
            if (c.type() != node_element) {
                continue;
            }
            ++idx;
            if (idx == target_idx) {
                collect_wildcard_nodes_rec(c, segs_host, lvl + 1, matched);
                break;
            }
        }
    } else {
        for (xml_node c = cur.first_child(); c; c = c.next_sibling()) {
            if (c.type() != node_element) {
                continue;
            }
            if (match_segment_against_node(seg, c.name())) {
                collect_wildcard_nodes_rec(c, segs_host, lvl + 1, matched);
            }
        }
    }
}

[[nodiscard]] inline bool collect_wildcard_nodes(
    const xml_document& doc,
    std::string_view path_host,
    std::vector<xml_node>& matched,
    std::size_t* out_depth = nullptr) {
    matched.clear();
    std::vector<std::string_view> segs;
    if (!split_node_path(path_host, segs)) {
        return false;
    }
    if (out_depth) {
        *out_depth = segs.size();
    }
    const xml_node root = doc.document_element();
    if (!root) {
        return false;
    }
    bool root_ok = false;
    if (segs[0].front() == '@') {
        root_ok = (segs[0] == "@1");
    } else {
        root_ok = match_segment_against_node(segs[0], root.name());
    }
    if (root_ok) {
        collect_wildcard_nodes_rec(root, segs, 1, matched);
    }
    return true;
}

// ============================================================================
// 5. RFC 4648 Base64 编解码（修复原版有符号 char 负索引与越界读缺陷）
// ============================================================================
[[nodiscard]] inline std::string base64_encode(std::span<const std::uint8_t> data) {
    static constexpr char kTable[65] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (data.empty()) {
        return {};
    }
    std::string out;
    out.reserve(((data.size() + 2u) / 3u) * 4u);
    std::size_t i = 0;
    while (i + 3u <= data.size()) {
        const std::uint32_t v =
            (static_cast<std::uint32_t>(data[i]) << 16) |
            (static_cast<std::uint32_t>(data[i + 1]) << 8) |
            static_cast<std::uint32_t>(data[i + 2]);
        out.push_back(kTable[(v >> 18) & 0x3Fu]);
        out.push_back(kTable[(v >> 12) & 0x3Fu]);
        out.push_back(kTable[(v >> 6) & 0x3Fu]);
        out.push_back(kTable[v & 0x3Fu]);
        i += 3u;
    }
    const std::size_t rem = data.size() - i;
    if (rem == 1u) {
        const std::uint32_t v = static_cast<std::uint32_t>(data[i]) << 16;
        out.push_back(kTable[(v >> 18) & 0x3Fu]);
        out.push_back(kTable[(v >> 12) & 0x3Fu]);
        out.push_back('=');
        out.push_back('=');
    } else if (rem == 2u) {
        const std::uint32_t v =
            (static_cast<std::uint32_t>(data[i]) << 16) |
            (static_cast<std::uint32_t>(data[i + 1]) << 8);
        out.push_back(kTable[(v >> 18) & 0x3Fu]);
        out.push_back(kTable[(v >> 12) & 0x3Fu]);
        out.push_back(kTable[(v >> 6) & 0x3Fu]);
        out.push_back('=');
    }
    return out;
}

[[nodiscard]] inline bool base64_decode(std::string_view input, std::vector<std::uint8_t>& out) {
    static constexpr std::array<std::int8_t, 256> kDec = []() constexpr {
        std::array<std::int8_t, 256> t{};
        t.fill(-1);
        for (int c = 'A'; c <= 'Z'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'A');
        for (int c = 'a'; c <= 'z'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'a' + 26);
        for (int c = '0'; c <= '9'; ++c) t[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - '0' + 52);
        t[static_cast<std::size_t>('+')] = 62;
        t[static_cast<std::size_t>('/')] = 63;
        return t;
    }();

    out.clear();
    if (input.empty()) {
        return false;
    }

    std::uint8_t quartet[4] = {};
    int qlen = 0;
    int pad = 0;
    bool seen_pad = false;
    std::size_t data_chars = 0;

    out.reserve((input.size() / 4u) * 3u + 3u);
    for (const char ch : input) {
        if (is_ascii_ws(ch)) {
            continue;
        }
        if (ch == '=') {
            if (qlen < 2 || pad >= 2) {
                return false;
            }
            seen_pad = true;
            ++pad;
            quartet[qlen++] = 0;
        } else {
            if (seen_pad) {
                return false;
            }
            const std::int8_t val = kDec[static_cast<std::uint8_t>(ch)];
            if (val < 0) {
                return false;
            }
            ++data_chars;
            quartet[qlen++] = static_cast<std::uint8_t>(val);
        }

        if (qlen == 4) {
            const std::uint32_t v =
                (static_cast<std::uint32_t>(quartet[0]) << 18) |
                (static_cast<std::uint32_t>(quartet[1]) << 12) |
                (static_cast<std::uint32_t>(quartet[2]) << 6) |
                static_cast<std::uint32_t>(quartet[3]);
            out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
            if (pad < 2) {
                out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
            }
            if (pad < 1) {
                out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
            }
            qlen = 0;
            pad = 0;
        }
    }

    if (data_chars == 0 || qlen == 1) {
        return false;
    }
    if (qlen == 2) {
        if (seen_pad) {
            return false;
        }
        const std::uint32_t v =
            (static_cast<std::uint32_t>(quartet[0]) << 18) |
            (static_cast<std::uint32_t>(quartet[1]) << 12);
        out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    } else if (qlen == 3) {
        if (seen_pad) {
            return false;
        }
        const std::uint32_t v =
            (static_cast<std::uint32_t>(quartet[0]) << 18) |
            (static_cast<std::uint32_t>(quartet[1]) << 12) |
            (static_cast<std::uint32_t>(quartet[2]) << 6);
        out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
        out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    }
    return true;
}

// ============================================================================
// 6. 与原版 EXMLParser 逐字节对齐的 XML 序列化器
// ============================================================================
inline void append_xml_escaped(std::string& out, std::string_view sv) {
    for (const char c : sv) {
        switch (c) {
        case '&':  out.append("&amp;");  break;
        case '<':  out.append("&lt;");   break;
        case '>':  out.append("&gt;");   break;
        case '"':  out.append("&quot;"); break;
        case '\'': out.append("&apos;"); break;
        default:   out.push_back(c);     break;
        }
    }
}

inline void append_cdata_safe(std::string& out, std::string_view sv) {
    out.append("<![CDATA[");
    std::size_t pos = 0;
    while (pos < sv.size()) {
        const std::size_t hit = sv.find("]]>", pos);
        if (hit == std::string_view::npos) {
            out.append(sv.data() + pos, sv.size() - pos);
            break;
        }
        out.append(sv.data() + pos, hit - pos);
        out.append("]]]]><![CDATA[>");
        pos = hit + 3u;
    }
    out.append("]]>");
}

inline void append_indent(std::string& out, std::size_t level, std::string_view indent) {
    if (indent.empty() || level == 0) {
        return;
    }
    for (std::size_t i = 0; i < level; ++i) {
        out.append(indent);
    }
}

inline void serialize_element(
    xml_node node,
    std::size_t level,
    std::string_view newline,
    std::string_view indent,
    std::string& out) {
    out.append(newline);
    append_indent(out, level, indent);
    out.push_back('<');
    const std::string name_host = utf8_to_host(node.name());
    out.append(name_host);

    for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
        out.push_back(' ');
        out.append(utf8_to_host(a.name()));
        out.append("=\"");
        append_xml_escaped(out, utf8_to_host(a.value()));
        out.push_back('"');
    }

    bool has_elem_children = false;
    bool has_text = false;
    for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
        const xml_node_type t = c.type();
        if (t == node_element) {
            has_elem_children = true;
        } else if (t == node_pcdata || t == node_cdata) {
            const char* v = c.value();
            if (v && *v != '\0') {
                has_text = true;
            }
        }
    }

    if (!has_elem_children && !has_text) {
        out.append("/>");
        return;
    }

    out.push_back('>');
    for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
        const xml_node_type t = c.type();
        if (t == node_pcdata) {
            const char* v = c.value();
            if (v && *v != '\0') {
                append_xml_escaped(out, utf8_to_host(v));
            }
        } else if (t == node_cdata) {
            const char* v = c.value();
            if (v && *v != '\0') {
                append_cdata_safe(out, utf8_to_host(v));
            }
        }
    }

    if (has_elem_children) {
        for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
            if (c.type() == node_element) {
                serialize_element(c, level + 1u, newline, indent, out);
            }
        }
        out.append(newline);
        append_indent(out, level, indent);
    }

    out.append("</");
    out.append(name_host);
    out.push_back('>');
}

[[nodiscard]] inline bool serialize_document(
    const xml_document& doc,
    std::string_view charset_host,
    std::string_view newline_host,
    std::string_view indent_host,
    std::string& out) {
    const xml_node root = doc.document_element();
    if (!root) {
        return false;
    }
    const std::string_view enc = charset_host.empty() ? std::string_view("gb18030") : charset_host;
    out.clear();
    out.reserve(256);
    out.append("<?xml version=\"1.0\" encoding=\"");
    out.append(enc);
    out.append("\"?>");
    serialize_element(root, 0u, newline_host, indent_host, out);
    return true;
}

} // namespace

// ============================================================================
// 7. 生命周期与 34 个命令实现
// ============================================================================
void shutdown_all_trees() noexcept {
    std::unordered_map<std::uintptr_t, std::shared_ptr<XmlTree>> doomed;
    {
        auto& reg = registry();
        std::lock_guard<std::mutex> lk(reg.mtx);
        doomed.swap(reg.trees);
    }
}

// 0: 创建
void cmd_CreateNewTree(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        void* obj = get_receiver(args, argc);
        std::string_view root_host;
        if (obj && read_text_arg(args, argc, 1, root_host) && !root_host.empty()) {
            const std::string root_utf8 = host_to_utf8(root_host);
            auto tree = std::make_shared<XmlTree>();
            xml_node root = tree->doc.append_child(node_element);
            if (root && root.set_name(root_utf8.c_str())) {
                ok = install_obj_tree(obj, std::move(tree));
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 1: 导入
void cmd_OpenTreeFrom(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        void* obj = get_receiver(args, argc);
        if (obj && args && argc >= 2) {
            const auto& src = args[1];
            const auto base = src.m_dtDataType & ~abi::dt_is_var;
            const bool is_var = (src.m_dtDataType & abi::dt_is_var) != 0u;
            if (base == abi::sdt_text) {
                const char* p = is_var ? (src.m_ppText ? *src.m_ppText : nullptr) : src.m_pText;
                if (p != nullptr) {
                    release_obj_tree(obj);
                    std::vector<std::uint8_t> bytes;
                    if (read_entire_file(std::string_view(p), bytes)) {
                        auto tree = std::make_shared<XmlTree>();
                        if (parse_xml_bytes(bytes, tree->doc)) {
                            ok = install_obj_tree(obj, std::move(tree));
                        }
                    }
                }
            } else if (base == abi::sdt_bin) {
                const abi::byte_t* raw_bin = is_var ? (src.m_ppBin ? *src.m_ppBin : nullptr) : src.m_pBin;
                release_obj_tree(obj);
                const auto span = edk::bin_to_span(raw_bin);
                if (!span.empty()) {
                    auto tree = std::make_shared<XmlTree>();
                    if (parse_xml_bytes(span, tree->doc)) {
                        ok = install_obj_tree(obj, std::move(tree));
                    }
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 2: 导出到文件
void cmd_WriteTreeToFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            std::string_view charset_host;
            if (!read_text_arg(args, argc, 2, charset_host)) {
                charset_host = {};
            }
            std::string_view newline_host = "\r\n";
            if (!read_text_arg(args, argc, 3, newline_host)) {
                newline_host = "\r\n";
            }
            std::string_view indent_host = "\t";
            if (!read_text_arg(args, argc, 4, indent_host)) {
                indent_host = "\t";
            }

            std::string xml_out;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                ok = serialize_document(tree->doc, charset_host, newline_host, indent_host, xml_out);
            }
            if (ok) {
                const std::span<const std::uint8_t> bytes(
                    reinterpret_cast<const std::uint8_t*>(xml_out.data()), xml_out.size());
                ok = write_entire_file(path_host, bytes);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 3: 释放
void cmd_Release(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) {
        *result = {};
    }
    try {
        release_obj_tree(get_receiver(args, argc));
    } catch (...) {
    }
}

// 4: 取根节点名
void cmd_GetRootNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        if (tree) {
            std::string name_host;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node root = tree->doc.document_element();
                if (root) {
                    name_host = utf8_to_host(root.name());
                    ok = true;
                }
            }
            if (ok) {
                ok = write_out_text(args, argc, 1, name_host);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 5: 取子节点数
void cmd_GetChildNodeNumber(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::int32_t count = 0;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
                        if (c.type() == node_element) {
                            ++count;
                        }
                    }
                    ok = true;
                }
            }
            if (ok) {
                ok = write_out_int(args, argc, 2, count);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 6: 取子节点名
void cmd_GetChildNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::vector<std::string> names;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
                        if (c.type() == node_element) {
                            names.push_back(utf8_to_host(c.name()));
                        }
                    }
                }
            }
            if (!names.empty()) {
                ok = write_out_text_ary(args, argc, 2, names);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 7: 取节点值
void cmd_GetChildNodeValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::string val_host;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    val_host = utf8_to_host(get_node_value_utf8(node));
                    ok = true;
                }
            }
            if (ok) {
                ok = write_out_text(args, argc, 2, val_host);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 8: 取二进制值
void cmd_GetBinaryValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::string b64_utf8;
            bool found = false;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    b64_utf8 = get_node_value_utf8(node);
                    found = true;
                }
            }
            if (found && !b64_utf8.empty()) {
                std::vector<std::uint8_t> decoded;
                if (base64_decode(b64_utf8, decoded)) {
                    ok = write_out_bin(args, argc, 2, decoded);
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 9: 取全部属性名
void cmd_GetNodeAttrName(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::vector<std::string> names;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
                        names.push_back(utf8_to_host(a.name()));
                    }
                }
            }
            if (!names.empty()) {
                ok = write_out_text_ary(args, argc, 2, names);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 10: 取属性值
void cmd_GetNodeAttrValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view attr_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, attr_host) && !attr_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string attr_utf8 = host_to_utf8(attr_host);
            std::string val_host;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                const xml_attribute attr = resolve_attr(node, attr_utf8);
                if (attr) {
                    val_host = utf8_to_host(attr.value());
                    ok = true;
                }
            }
            if (ok) {
                ok = write_out_text(args, argc, 3, val_host);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 11: 插入节点
void cmd_InsertNode(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view parent_host;
        std::string_view name_host;
        std::string_view val_host;
        if (tree &&
            read_text_arg(args, argc, 1, parent_host) && !parent_host.empty() &&
            read_text_arg(args, argc, 2, name_host) && !name_host.empty() &&
            read_text_arg(args, argc, 3, val_host)) {
            const bool use_cdata = read_optional_bool_arg(args, argc, 4, false);
            const std::string parent_utf8 = host_to_utf8(parent_host);
            const std::string name_utf8 = host_to_utf8(name_host);
            const std::string val_utf8 = host_to_utf8(val_host);

            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node parent = resolve_node_path(tree->doc, parent_utf8);
            if (parent) {
                xml_node child = parent.append_child(node_element);
                if (child && child.set_name(name_utf8.c_str()) &&
                    set_node_value_utf8(child, val_utf8, use_cdata)) {
                    ok = true;
                } else if (child) {
                    parent.remove_child(child);
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 12: 插入属性
void cmd_InsertAttr(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view name_host;
        std::string_view val_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, name_host) && !name_host.empty() &&
            read_text_arg(args, argc, 3, val_host)) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string name_utf8 = host_to_utf8(name_host);
            const std::string val_utf8 = host_to_utf8(val_host);

            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node && !node.attribute(name_utf8.c_str())) {
                xml_attribute attr = node.append_attribute(name_utf8.c_str());
                if (attr && attr.set_value(val_utf8.data(), val_utf8.size())) {
                    ok = true;
                } else if (attr) {
                    node.remove_attribute(attr);
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 13: 删除节点
void cmd_DelNode(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            std::size_t depth = 0;
            xml_node node = resolve_node_path(tree->doc, path_utf8, &depth);
            if (node && depth > 1u) {
                ok = node.parent().remove_child(node);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 14: 删除属性
void cmd_DelAttr(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view attr_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, attr_host) && !attr_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string attr_utf8 = host_to_utf8(attr_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            const xml_attribute attr = resolve_attr(node, attr_utf8);
            if (attr) {
                ok = node.remove_attribute(attr);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 15: 修改节点名
void cmd_ModifyNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view new_name_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, new_name_host) && !new_name_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string new_name_utf8 = host_to_utf8(new_name_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                ok = node.set_name(new_name_utf8.c_str());
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 16: 修改节点值
void cmd_ModifyNodeValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view val_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, val_host)) {
            const bool use_cdata = read_optional_bool_arg(args, argc, 3, false);
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string val_utf8 = host_to_utf8(val_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                ok = set_node_value_utf8(node, val_utf8, use_cdata);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 17: 修改二进制值
void cmd_ModifyNodeBinaryValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && argc >= 3 && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const auto& bin_arg = args[2];
            const abi::byte_t* raw_bin = ((bin_arg.m_dtDataType & abi::dt_is_var) != 0u)
                ? (bin_arg.m_ppBin ? *bin_arg.m_ppBin : nullptr)
                : bin_arg.m_pBin;
            const auto span = edk::bin_to_span(raw_bin);
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string b64 = base64_encode(span);

            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                ok = set_node_value_utf8(node, b64, false);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 18: 修改属性名
void cmd_ModifyNodeAttrCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view old_attr_host;
        std::string_view new_attr_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, old_attr_host) && !old_attr_host.empty() &&
            read_text_arg(args, argc, 3, new_attr_host) && !new_attr_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string old_attr_utf8 = host_to_utf8(old_attr_host);
            const std::string new_attr_utf8 = host_to_utf8(new_attr_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            xml_attribute attr = resolve_attr(node, old_attr_utf8);
            if (attr) {
                const xml_attribute dup = node.attribute(new_attr_utf8.c_str());
                if (!dup || dup == attr) {
                    ok = attr.set_name(new_attr_utf8.c_str());
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 19: 修改属性值
void cmd_ModifyNodeAttrValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view attr_host;
        std::string_view val_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, attr_host) && !attr_host.empty() &&
            read_text_arg(args, argc, 3, val_host)) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string attr_utf8 = host_to_utf8(attr_host);
            const std::string val_utf8 = host_to_utf8(val_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            xml_node node = resolve_node_path(tree->doc, path_utf8);
            xml_attribute attr = resolve_attr(node, attr_utf8);
            if (attr) {
                ok = attr.set_value(val_utf8.data(), val_utf8.size());
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 20: 批量删除节点
void cmd_BatchDeleteNode(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            std::lock_guard<std::mutex> lk(tree->mtx);
            std::vector<xml_node> matched;
            std::size_t depth = 0;
            if (collect_wildcard_nodes(tree->doc, path_host, matched, &depth) && depth > 1u) {
                for (xml_node n : matched) {
                    if (n.parent()) {
                        n.parent().remove_child(n);
                    }
                }
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 21: 批量取节点值
void cmd_BatchGetNodeValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            std::vector<std::string> values;
            bool valid_path = false;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                std::vector<xml_node> matched;
                if (collect_wildcard_nodes(tree->doc, path_host, matched)) {
                    valid_path = true;
                    values.reserve(matched.size());
                    for (xml_node n : matched) {
                        values.push_back(utf8_to_host(get_node_value_utf8(n)));
                    }
                }
            }
            if (valid_path) {
                ok = write_out_text_ary(args, argc, 2, values);
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 22: 批量修改节点值
void cmd_BatchModifyNodeValue(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view val_host;
        // 对齐原版 EXML.obj 与 EXMLParser.so：新节点值为空文本时返回假。
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, val_host) && !val_host.empty()) {
            const bool use_cdata = read_optional_bool_arg(args, argc, 3, false);
            const std::string val_utf8 = host_to_utf8(val_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            std::vector<xml_node> matched;
            if (collect_wildcard_nodes(tree->doc, path_host, matched)) {
                ok = true;
                for (xml_node n : matched) {
                    if (!set_node_value_utf8(n, val_utf8, use_cdata)) {
                        ok = false;
                        break;
                    }
                }
            }
        }
    } catch (...) {
        ok = false;
    }
    set_bool_ret(result, ok);
}

// 23: 匹配通配符（全局命令，无接收者对象）
void cmd_BlurMatch(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool matched = false;
    try {
        std::string_view pat_host;
        std::string_view text_host;
        if (read_text_arg(args, argc, 0, pat_host) && read_text_arg(args, argc, 1, text_host)) {
            matched = blur_match_host(pat_host, text_host);
        }
    } catch (...) {
        matched = false;
    }
    set_bool_ret(result, matched);
}

// 30: 取根节点名文本
void cmd_GetRootNodeCaption_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::string name_host;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        if (tree) {
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node root = tree->doc.document_element();
            if (root) {
                name_host = utf8_to_host(root.name());
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
        name_host.clear();
    }
    set_exec_result(args, argc, 1, ok);
    set_text_ret(result, ok ? std::string_view(name_host) : std::string_view{});
}

// 31: 取子节点个数
void cmd_GetChildNodeNumber_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::int32_t count = 0;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
                    if (c.type() == node_element) {
                        ++count;
                    }
                }
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
        count = 0;
    }
    set_exec_result(args, argc, 2, ok);
    set_int_ret(result, ok ? count : 0);
}

// 32: 取所有子节点名
void cmd_GetChildNodeCaption_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::vector<std::string> names;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                for (xml_node c = node.first_child(); c; c = c.next_sibling()) {
                    if (c.type() == node_element) {
                        names.push_back(utf8_to_host(c.name()));
                    }
                }
                ok = !names.empty();
            }
        }
    } catch (...) {
        ok = false;
        names.clear();
    }
    set_exec_result(args, argc, 2, ok);
    if (result) {
        result->m_pAryData = ok ? edk::make_text_ary(names) : edk::make_empty_ary();
    }
}

// 33: 取节点值文本
void cmd_GetChildNodeValue_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::string val_host;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                val_host = utf8_to_host(get_node_value_utf8(node));
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
        val_host.clear();
    }
    set_exec_result(args, argc, 2, ok);
    set_text_ret(result, ok ? std::string_view(val_host) : std::string_view{});
}

// 34: 取节点值字节集
void cmd_GetBinaryValue_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::vector<std::uint8_t> decoded;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::string b64_utf8;
            bool found = false;
            {
                std::lock_guard<std::mutex> lk(tree->mtx);
                const xml_node node = resolve_node_path(tree->doc, path_utf8);
                if (node) {
                    b64_utf8 = get_node_value_utf8(node);
                    found = true;
                }
            }
            if (found && !b64_utf8.empty()) {
                ok = base64_decode(b64_utf8, decoded);
            }
        }
    } catch (...) {
        ok = false;
        decoded.clear();
    }
    set_exec_result(args, argc, 2, ok);
    set_bin_ret(result, ok ? std::span<const std::uint8_t>(decoded) : std::span<const std::uint8_t>{});
}

// 35: 取属性个数
void cmd_GetNodeAttrCount(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::int32_t count = 0;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
                    ++count;
                }
                // 对齐原版 EXML.obj / EXMLParser.so：0 个属性时执行结果为假且返回 0（但修复原版数组泄漏）。
                ok = (count > 0);
            }
        }
    } catch (...) {
        ok = false;
        count = 0;
    }
    set_exec_result(args, argc, 2, ok);
    set_int_ret(result, ok ? count : 0);
}

// 36: 取所有属性名
void cmd_GetNodeAttrName_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::vector<std::string> names;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                for (xml_attribute a = node.first_attribute(); a; a = a.next_attribute()) {
                    names.push_back(utf8_to_host(a.name()));
                }
                ok = !names.empty();
            }
        }
    } catch (...) {
        ok = false;
        names.clear();
    }
    set_exec_result(args, argc, 2, ok);
    if (result) {
        result->m_pAryData = ok ? edk::make_text_ary(names) : edk::make_empty_ary();
    }
}

// 37: 取属性值文本
void cmd_GetNodeAttrValue_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::string val_host;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view attr_host;
        if (tree &&
            read_text_arg(args, argc, 1, path_host) && !path_host.empty() &&
            read_text_arg(args, argc, 2, attr_host) && !attr_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            const std::string attr_utf8 = host_to_utf8(attr_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            const xml_attribute attr = resolve_attr(node, attr_utf8);
            if (attr) {
                val_host = utf8_to_host(attr.value());
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
        val_host.clear();
    }
    set_exec_result(args, argc, 3, ok);
    set_text_ret(result, ok ? std::string_view(val_host) : std::string_view{});
}

// 38: 取XML数据
void cmd_WriteTreeToBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::string xml_out;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        if (tree) {
            std::string_view charset_host;
            if (!read_text_arg(args, argc, 1, charset_host)) {
                charset_host = {};
            }
            std::string_view newline_host = "\r\n";
            if (!read_text_arg(args, argc, 3, newline_host)) {
                newline_host = "\r\n";
            }
            std::string_view indent_host = "\t";
            if (!read_text_arg(args, argc, 4, indent_host)) {
                indent_host = "\t";
            }

            std::lock_guard<std::mutex> lk(tree->mtx);
            ok = serialize_document(tree->doc, charset_host, newline_host, indent_host, xml_out);
        }
    } catch (...) {
        ok = false;
        xml_out.clear();
    }
    set_exec_result(args, argc, 2, ok);
    if (ok) {
        const std::span<const std::uint8_t> bytes(
            reinterpret_cast<const std::uint8_t*>(xml_out.data()), xml_out.size());
        set_bin_ret(result, bytes);
    } else {
        set_bin_ret(result, {});
    }
}

// 39: 取节点名文本
void cmd_GetNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    bool ok = false;
    std::string name_host;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        if (tree && read_text_arg(args, argc, 1, path_host) && !path_host.empty()) {
            const std::string path_utf8 = host_to_utf8(path_host);
            std::lock_guard<std::mutex> lk(tree->mtx);
            const xml_node node = resolve_node_path(tree->doc, path_utf8);
            if (node) {
                name_host = utf8_to_host(node.name());
                ok = true;
            }
        }
    } catch (...) {
        ok = false;
        name_host.clear();
    }
    set_exec_result(args, argc, 2, ok);
    set_text_ret(result, ok ? std::string_view(name_host) : std::string_view{});
}

} // namespace edk_lib::exml_lib
