// EXMLParser 核心引擎：句柄注册表、跨平台编码解析、文件读写、序列化与文档生命周期命令。
#include "library.hpp"
#define EXML_COMPILE_PUGIXML_IMPL 1
#include "exml_internal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <unordered_map>
#include <utility>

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

namespace edk_lib::exml_lib {

namespace detail {

namespace {

// ============================================================================
// 1. 线程安全句柄注册表与紧密打包的 XML树 对象布局
//    Element 0: int32_t CreateFlag   (offset 0, 4B)
//    Element 1: uintptr pXMLRootNode (offset 4, 4B on x86 / 8B on x64, 紧密排列无填充)
// ============================================================================
struct TreeRegistry {
    std::mutex mtx;
    std::uintptr_t next_id = 1;
    std::unordered_map<std::uintptr_t, std::shared_ptr<XmlTree>> trees;
};

[[nodiscard]] TreeRegistry& registry() noexcept {
    static auto* reg = new TreeRegistry();
    return *reg;
}

void read_obj_state(const void* obj, std::int32_t& create_flag, std::uintptr_t& handle_id) noexcept {
    create_flag = 0;
    handle_id = 0;
    if (!obj) {
        return;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(obj);
    std::memcpy(&create_flag, bytes, sizeof(create_flag));
    std::memcpy(&handle_id, bytes + sizeof(std::int32_t), sizeof(handle_id));
}

void write_obj_state(void* obj, std::int32_t create_flag, std::uintptr_t handle_id) noexcept {
    if (!obj) {
        return;
    }
    auto* bytes = static_cast<std::uint8_t*>(obj);
    std::memcpy(bytes, &create_flag, sizeof(create_flag));
    std::memcpy(bytes + sizeof(std::int32_t), &handle_id, sizeof(handle_id));
}

} // namespace

void* get_receiver(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    if ((args[0].m_dtDataType & abi::dt_is_var) != 0u) {
        return (args[0].m_ppCompoundData != nullptr) ? *args[0].m_ppCompoundData : nullptr;
    }
    return args[0].m_pCompoundData;
}

std::shared_ptr<XmlTree> lookup_tree(const void* obj) noexcept {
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

void release_obj_tree(void* obj) noexcept {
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

bool install_obj_tree(void* obj, std::shared_ptr<XmlTree> tree) {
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

namespace {

// ============================================================================
// 2. 跨平台编码转换（CP936 / GB18030 / UTF-8 / UTF-16 / UTF-32 / Latin-1）
// ============================================================================
[[nodiscard]] bool is_pure_ascii(std::string_view sv) noexcept {
    for (const char ch : sv) {
        if (static_cast<std::uint8_t>(ch) >= 0x80u) {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
[[nodiscard]] bool win_cp_to_utf8(std::string_view src, UINT cp, std::string& dst) {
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
#endif

[[nodiscard]] bool gb18030_to_utf8(std::string_view raw, std::string& out) {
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

[[nodiscard]] char ascii_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] bool ascii_ieq(std::string_view a, std::string_view b) noexcept {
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

[[nodiscard]] std::string extract_xml_decl_encoding(std::string_view raw) {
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

[[nodiscard]] bool has_multibyte_3plus_utf8(std::string_view sv) noexcept {
    for (std::size_t i = 0; i < sv.size(); ++i) {
        const auto b = static_cast<std::uint8_t>(sv[i]);
        if (b >= 0xE0u) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool is_utf16_or_utf32_xml(std::span<const std::uint8_t> raw) noexcept {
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

[[nodiscard]] bool parse_xml_bytes(std::span<const std::uint8_t> raw, xml_document& doc) {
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

[[nodiscard]] bool read_entire_file(std::string_view path_host, std::vector<std::uint8_t>& out) {
    if (path_host.empty()) {
        return false;
    }
#ifdef _WIN32
    const std::filesystem::path fpath = edk::os::to_path(path_host);
    if (fpath.empty()) {
        return false;
    }
    // 使用共享访问标志，使外部仍持有读写句柄时导入依然成功。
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

[[nodiscard]] bool write_entire_file(std::string_view path_host, std::span<const std::uint8_t> data) {
    if (path_host.empty()) {
        return false;
    }
#ifdef _WIN32
    const std::filesystem::path fpath = edk::os::to_path(path_host);
    if (fpath.empty()) {
        return false;
    }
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
// 3. 兼容原版 EXMLParser 输出格式的 XML 序列化器
// ============================================================================
void append_xml_escaped(std::string& out, std::string_view sv) {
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

void append_cdata_safe(std::string& out, std::string_view sv) {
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

void append_indent(std::string& out, std::size_t level, std::string_view indent) {
    if (indent.empty() || level == 0) {
        return;
    }
    for (std::size_t i = 0; i < level; ++i) {
        out.append(indent);
    }
}

void serialize_element(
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

[[nodiscard]] bool serialize_document(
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

} // namespace detail

void shutdown_all_trees() noexcept {
    std::unordered_map<std::uintptr_t, std::shared_ptr<detail::XmlTree>> doomed;
    {
        auto& reg = detail::registry();
        std::lock_guard<std::mutex> lk(reg.mtx);
        doomed.swap(reg.trees);
    }
}

// 0: 创建
void cmd_CreateNewTree(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
        detail::release_obj_tree(detail::get_receiver(args, argc));
    } catch (...) {
    }
}

// 38: 取XML数据
void cmd_WriteTreeToBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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

} // namespace edk_lib::exml_lib
