// EXMLParser 节点/属性增删改、通配符批量匹配与 Base64 编解码命令（编号 11..23）。
#include "library.hpp"
#include "exml_internal.hpp"

#include <array>

namespace edk_lib::exml_lib {

namespace detail {

bool set_node_value_utf8(xml_node node, std::string_view val_utf8, bool use_cdata) {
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

namespace {

// 迭代 O(N*M) 通配符匹配（避免原版递归指数复杂度及 "**" 匹配空串越界）
[[nodiscard]] bool blur_match_bytes(std::string_view pat, std::string_view text) noexcept {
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

[[nodiscard]] bool blur_match_utf8_cp(std::string_view pat, std::string_view text) noexcept {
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

[[nodiscard]] bool match_segment_against_node(
    std::string_view seg_host, std::string_view node_name_utf8) {
    if (edk::os::is_utf8_runtime()) {
        return blur_match_utf8_cp(seg_host, node_name_utf8);
    }
    const std::string node_host = utf8_to_host(node_name_utf8);
    return blur_match_bytes(seg_host, node_host);
}

void collect_wildcard_nodes_rec(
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

} // namespace

bool blur_match_host(std::string_view pat_host, std::string_view text_host) noexcept {
    if (edk::os::is_utf8_runtime()) {
        return blur_match_utf8_cp(pat_host, text_host);
    }
    return blur_match_bytes(pat_host, text_host);
}

bool collect_wildcard_nodes(
    const xml_document& doc,
    std::string_view path_host,
    std::vector<xml_node>& matched,
    std::size_t* out_depth) {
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

// RFC 4648 Base64 编解码
std::string base64_encode(std::span<const std::uint8_t> data) {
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

bool base64_decode(std::string_view input, std::vector<std::uint8_t>& out) {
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

} // namespace detail

// 11: 插入节点
void cmd_InsertNode(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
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
    using namespace detail;
    bool ok = false;
    try {
        auto tree = lookup_tree(get_receiver(args, argc));
        std::string_view path_host;
        std::string_view val_host;
        // 与原版 EXML.obj / EXMLParser.so 保持一致：新节点值为空文本时返回假。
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
    using namespace detail;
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

} // namespace edk_lib::exml_lib
