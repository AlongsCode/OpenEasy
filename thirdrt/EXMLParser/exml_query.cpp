// EXMLParser 路径解析与节点/属性读取查询命令（编号 4..10, 30..37, 39）。
#include "library.hpp"
#include "exml_internal.hpp"

#include <limits>

namespace edk_lib::exml_lib {

namespace detail {

bool split_node_path(std::string_view path, std::vector<std::string_view>& segments) {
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
        // 尾随单个 '/' 合法且被忽略（与原版 XMLParser 一致）
    }
    return !segments.empty();
}

bool parse_at_index(std::string_view seg, std::size_t& index_1based) noexcept {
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

xml_node resolve_node_path(const xml_document& doc, std::string_view path_utf8, std::size_t* out_depth) {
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

xml_attribute resolve_attr(xml_node node, std::string_view attr_utf8) noexcept {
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

std::string get_node_value_utf8(xml_node node) {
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

} // namespace detail

// 4: 取根节点名
void cmd_GetRootNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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

// 30: 取根节点名文本
void cmd_GetRootNodeCaption_2(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
                // 与原版 EXML.obj / EXMLParser.so 保持一致：0 个属性时执行结果为假且返回 0。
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
    using namespace detail;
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
    using namespace detail;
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

// 39: 取节点名文本
void cmd_GetNodeCaption(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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
