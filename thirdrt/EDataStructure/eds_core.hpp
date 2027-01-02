#pragma once

#include <edk.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace edk_lib::edatastructure {

namespace abi = edk::abi;

namespace err {

inline constexpr std::int32_t ok                 = 0;
inline constexpr std::int32_t unknown            = -1;
inline constexpr std::int32_t list_boundary      = -2;
inline constexpr std::int32_t attr_exists        = 100; // 节点中已经存在同名的属性
inline constexpr std::int32_t attr_not_found     = 101; // 节点中不存在该名称的属性
inline constexpr std::int32_t attr_type_mismatch = 102; // 要得到的节点属性值的数据类型不合乎要求
inline constexpr std::int32_t attr_unsupported   = 103; // 节点属性值不支持这种数据类型
inline constexpr std::int32_t list_dup_key       = 104; // 链表中存在相同键值的节点
inline constexpr std::int32_t list_key_not_found = 105; // 链表中不存在该键值的节点
inline constexpr std::int32_t stack_empty        = 106; // 当前栈为空栈，没有可用数据
inline constexpr std::int32_t queue_empty        = 107; // 当前队列为空队列，没有可用数据
inline constexpr std::int32_t param_not_numeric  = 108; // 参数的数据类型不是数值型的
inline constexpr std::int32_t bitree_dup_key     = 110; // 当前二叉树中已存在该键值的节点
inline constexpr std::int32_t delete_failed      = 112; // 无法删除节点
inline constexpr std::int32_t has_children       = 113; // 该节点拥有子节点，删除节点失败
inline constexpr std::int32_t bitree_not_found   = 121; // 指定键值的节点不存在
inline constexpr std::int32_t is_root_no_parent  = 123; // 该节点为根节点，不存在父节点
inline constexpr std::int32_t bitree_no_left     = 130; // 当前节点没有左子树
inline constexpr std::int32_t bitree_no_right    = 131; // 当前节点没有右子树
inline constexpr std::int32_t tree_no_child      = 135; // 当前节点没有子节点
inline constexpr std::int32_t tree_no_sibling    = 136; // 当前节点的下一个兄弟节点不存在
inline constexpr std::int32_t negative_key       = 150; // 插入的节点键值不能为负数
inline constexpr std::int32_t invalid_param      = 200; // 参数不正确

} // namespace err

[[nodiscard]] std::int32_t& last_error_slot() noexcept;
void set_last_error(std::int32_t code) noexcept;
[[nodiscard]] std::int32_t get_last_error() noexcept;
bool record_result(std::int32_t code) noexcept;
bool set_bool_result(abi::mdata_inf* result, std::int32_t code) noexcept;
void set_raw_bool(abi::mdata_inf* result, bool value) noexcept;
void set_raw_int(abi::mdata_inf* result, std::int32_t value) noexcept;
[[nodiscard]] std::string error_message(std::int32_t code);
[[nodiscard]] std::string last_error_message();

struct TransparentStringHash {
    using is_transparent = void;

    [[nodiscard]] std::size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    [[nodiscard]] std::size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

struct TransparentStringEqual {
    using is_transparent = void;

    [[nodiscard]] bool operator()(std::string_view a, std::string_view b) const noexcept {
        return a == b;
    }
};

// 类型 0「节点」
enum class AttrKind : std::int32_t {
    Number  = 0,
    Boolean = 1,
    Date    = 2,
    Text    = 3,
    Binary  = 4,
};

struct DateVal {
    double value = 0.0;
};

using AttrValue = std::variant<
    double,                   // index 0 -> AttrKind::Number
    bool,                     // index 1 -> AttrKind::Boolean
    DateVal,                  // index 2 -> AttrKind::Date
    std::string,              // index 3 -> AttrKind::Text
    std::vector<std::uint8_t> // index 4 -> AttrKind::Binary
>;

[[nodiscard]] std::int32_t parse_attr_value(const abi::mdata_inf* slot, AttrValue& out);
[[nodiscard]] std::int32_t write_numeric_out(abi::mdata_inf& out, double value) noexcept;

class ENode {
public:
    struct Entry {
        std::string name;
        AttrValue   value;
    };

    ENode() noexcept;
    ENode(ENode&&) noexcept;
    ENode& operator=(ENode&&) noexcept;
    ~ENode();

    ENode(const ENode& other);
    ENode& operator=(const ENode& other);

    void swap(ENode& other) noexcept;
    void clear() noexcept;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    std::int32_t add_attr(std::string_view name, AttrValue value);
    std::int32_t modify_attr(std::string_view name, AttrValue value);
    std::int32_t del_attr(std::string_view name) noexcept;
    std::int32_t add_attr_any(std::string_view name, edk::any_arg arg);
    std::int32_t modify_attr_any(std::string_view name, edk::any_arg arg);

    [[nodiscard]] std::int32_t get_attr_kind(std::string_view name, std::int32_t& out_kind) const noexcept;
    [[nodiscard]] std::int32_t get_double(std::string_view name, double& out) const noexcept;
    [[nodiscard]] std::int32_t get_bool(std::string_view name, bool& out) const noexcept;
    [[nodiscard]] std::int32_t get_date(std::string_view name, double& out) const noexcept;
    [[nodiscard]] std::int32_t get_text(std::string_view name, std::string& out) const;
    [[nodiscard]] std::int32_t get_bin(std::string_view name, std::vector<std::uint8_t>& out) const;
    [[nodiscard]] std::int32_t get_bin_bytes(std::string_view name, edk::bytes& out) const;
    [[nodiscard]] std::vector<std::string> get_all_attr_names() const;

private:
    static constexpr std::size_t kSmallThreshold = 32;

    using EntryList = std::list<Entry>;
    using EntryIndex = std::unordered_map<
        std::string_view,
        EntryList::iterator,
        TransparentStringHash,
        TransparentStringEqual>;

    struct LargeStorage {
        EntryList  list;
        EntryIndex index;
    };

    [[nodiscard]] const Entry* find_entry(std::string_view name) const noexcept;
    void promote_to_large();

    std::vector<Entry>            small_;
    std::unique_ptr<LargeStorage> large_;
};

// ABI 参数与对象盒包装辅助模板
template <typename T>
[[nodiscard]] inline T* self_ensure(edk::self<T> s) {
    auto* box = s.box();
    if (!box) {
        return nullptr;
    }
    if (!box->ptr) {
        box->ptr = new T();
    }
    return box->ptr;
}

template <typename T>
[[nodiscard]] inline T* self_get(edk::self<T> s) noexcept {
    return s.get();
}

template <typename T>
[[nodiscard]] inline T* object_box_get(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1 || !args[0].m_pCompoundData) {
        return nullptr;
    }
    auto* box = static_cast<edk::object_box<T>*>(args[0].m_pCompoundData);
    return box->ptr;
}

template <typename T>
[[nodiscard]] inline T* object_box_ensure(abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc < 1 || !args[0].m_pCompoundData) {
        return nullptr;
    }
    auto* box = static_cast<edk::object_box<T>*>(args[0].m_pCompoundData);
    if (!box->ptr) {
        box->ptr = new T();
    }
    return box->ptr;
}

namespace detail {

template <typename T>
[[nodiscard]] inline const T* get_required_compound_ptr(const abi::mdata_inf& arg) noexcept {
    if ((arg.m_dtDataType & abi::dt_is_var) != 0u) {
        return (arg.m_ppCompoundData && *arg.m_ppCompoundData)
            ? static_cast<const T*>(*arg.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<const T*>(arg.m_pCompoundData);
}

} // namespace detail

[[nodiscard]] const ENode* get_node_param(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] edk::object_box<ENode>* get_node_out_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] bool write_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, const ENode& value);
[[nodiscard]] bool write_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, ENode&& value);
[[nodiscard]] bool clear_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx);

[[nodiscard]] std::optional<std::int32_t> get_opt_int(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept;
[[nodiscard]] bool get_opt_bool(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept;
[[nodiscard]] bool get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t& out) noexcept;
[[nodiscard]] bool write_int_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept;
[[nodiscard]] std::int32_t write_text_array_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    const std::vector<std::string>& items) noexcept;

// 复合类型首成员：x86 为 sdt_int，x64 为 sdt_ptr（均对应 edk::object_box<T>）。
template <typename T>
inline void box_construct(abi::mdata_inf& self_arg) noexcept {
    auto* box = static_cast<edk::object_box<T>*>(self_arg.m_pCompoundData);
    if (!box) {
        return;
    }
    box->ptr = nullptr;
    try {
        box->ptr = new T();
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in container constructor");
    }
}

template <typename T>
inline void box_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 1) {
        box_construct<T>(args[0]);
    }
}

template <typename T>
inline void box_destroy(abi::mdata_inf& self_arg) noexcept {
    auto* box = static_cast<edk::object_box<T>*>(self_arg.m_pCompoundData);
    if (!box) {
        return;
    }
    delete box->ptr;
    box->ptr = nullptr;
}

template <typename T>
inline void box_destroy(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 1) {
        box_destroy<T>(args[0]);
    }
}

template <typename T>
inline void box_copy(abi::mdata_inf& dst_arg, const abi::mdata_inf& src_arg) noexcept {
    auto* dst = static_cast<edk::object_box<T>*>(dst_arg.m_pCompoundData);
    if (!dst) {
        return;
    }
    const auto* src = detail::get_required_compound_ptr<edk::object_box<T>>(src_arg);
    if (dst == src) {
        return;
    }
    dst->ptr = nullptr;
    try {
        dst->ptr = (src && src->ptr) ? new T(*src->ptr) : new T();
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in container copy constructor");
    }
}

template <typename T>
inline void box_copy(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 2) {
        box_copy<T>(args[0], args[1]);
    }
}

template <typename T>
[[nodiscard]] inline T* box_get(const abi::mdata_inf& self_arg) noexcept {
    const auto* box = static_cast<const edk::object_box<T>*>(self_arg.m_pCompoundData);
    return box ? box->ptr : nullptr;
}

template <typename T>
[[nodiscard]] inline T* box_get(const abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    return box_get<T>(args[0]);
}

template <typename T>
[[nodiscard]] inline T* box_ensure(abi::mdata_inf& self_arg) {
    auto* box = static_cast<edk::object_box<T>*>(self_arg.m_pCompoundData);
    if (!box) {
        return nullptr;
    }
    if (!box->ptr) {
        box->ptr = new T();
    }
    return box->ptr;
}

template <typename T>
[[nodiscard]] inline T* box_ensure(abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc < 1) {
        return nullptr;
    }
    return box_ensure<T>(args[0]);
}

// 类型 1「链表」
class EList {
public:
    EList();
    EList(const EList& other);
    EList& operator=(const EList& other);
    EList(EList&& other) noexcept;
    EList& operator=(EList&& other) noexcept;
    ~EList();

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] std::int32_t count() const noexcept;

    std::int32_t add_node(const ENode& value, std::optional<std::int32_t> key_opt);
    std::int32_t remove_head() noexcept;
    std::int32_t remove_tail() noexcept;
    std::int32_t remove_cur() noexcept;
    std::int32_t remove_all() noexcept;
    std::int32_t remove_by_key(std::int32_t key) noexcept;
    std::int32_t update_cur(const ENode& value);
    std::int32_t update_by_key(const ENode& value, std::int32_t key);

    bool go_next() noexcept;
    bool go_prev() noexcept;
    void go_head() noexcept;
    void go_tail() noexcept;
    std::int32_t search(std::int32_t key) noexcept;

    [[nodiscard]] std::int32_t get_cur_key(std::int32_t& out_key) const noexcept;
    [[nodiscard]] const ENode* get_cur_node() const noexcept;
    [[nodiscard]] std::int32_t get_node_by_key(std::int32_t key, const ENode*& out_node) const noexcept;

private:
    using MapType = std::map<std::int32_t, ENode>;

    void erase_iter(MapType::iterator it) noexcept;

    MapType           nodes_{};
    MapType::iterator cursor_ = nodes_.end();
};

// 类型 2「栈」
class EStack {
public:
    EStack();
    EStack(const EStack&);
    EStack& operator=(const EStack&);
    EStack(EStack&&) noexcept;
    EStack& operator=(EStack&&) noexcept;
    ~EStack();

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] std::int32_t count() const noexcept;
    void clear() noexcept;

    void push(const ENode& value);
    [[nodiscard]] const ENode* peek() const noexcept;
    [[nodiscard]] bool pop(ENode& out) noexcept;
    [[nodiscard]] std::int32_t peek_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const;
    [[nodiscard]] std::int32_t pop_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx);

private:
    std::vector<ENode> items_;
};

// 类型 3「队列」
class EQueue {
public:
    EQueue();
    EQueue(const EQueue&);
    EQueue& operator=(const EQueue&);
    EQueue(EQueue&&) noexcept;
    EQueue& operator=(EQueue&&) noexcept;
    ~EQueue();

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] std::int32_t count() const noexcept;
    void clear() noexcept;

    void push(const ENode& value);
    [[nodiscard]] const ENode* peek() const noexcept;
    [[nodiscard]] bool pop(ENode& out) noexcept;
    [[nodiscard]] std::int32_t peek_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const;
    [[nodiscard]] std::int32_t pop_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx);

private:
    std::deque<ENode> items_;
};

// 类型 4「二叉树」
class EBiTree {
public:
    EBiTree() noexcept;
    EBiTree(const EBiTree& other);
    EBiTree& operator=(const EBiTree& other);
    EBiTree(EBiTree&& other) noexcept;
    EBiTree& operator=(EBiTree&& other) noexcept;
    ~EBiTree() noexcept;

    void swap(EBiTree& other) noexcept;

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] std::int32_t count() const noexcept;
    [[nodiscard]] std::int32_t depth() const;
    void clear() noexcept;

    std::int32_t go_left() noexcept;
    std::int32_t go_right() noexcept;
    std::int32_t find(std::int32_t key) noexcept;
    std::int32_t go_root() noexcept;
    std::int32_t go_parent() noexcept;

    [[nodiscard]] std::int32_t get_cur_node(const ENode*& out_node) const noexcept;
    [[nodiscard]] std::int32_t get_cur_key(std::int32_t& out_key) const noexcept;

    std::int32_t insert(const ENode& value, std::optional<std::int32_t> key_opt);
    std::int32_t update(const ENode& value, std::int32_t key);
    std::int32_t update_cur(const ENode& value);
    std::int32_t remove_by_key(std::int32_t key, bool with_children) noexcept;
    std::int32_t remove_cur(bool with_children) noexcept;

private:
    struct Node;

    [[nodiscard]] Node* find_node(std::int32_t key) const noexcept;
    static std::size_t destroy_subtree(Node* sub) noexcept;
    void delete_node(Node* target, bool with_children) noexcept;

    Node*       root_ = nullptr;
    Node*       cursor_ = nullptr;
    std::size_t count_ = 0;
};

// 类型 5「树」
class ETree {
public:
    ETree() noexcept;
    ETree(const ETree& other);
    ETree& operator=(const ETree& other);
    ETree(ETree&& other) noexcept;
    ETree& operator=(ETree&& other) noexcept;
    ~ETree() noexcept;

    void swap(ETree& other) noexcept;

    [[nodiscard]] bool is_empty() const noexcept;
    [[nodiscard]] std::int32_t count() const noexcept;
    void clear() noexcept;

    std::int32_t go_child() noexcept;
    std::int32_t go_sibling() noexcept;
    std::int32_t go_root() noexcept;
    std::int32_t go_parent() noexcept;

    [[nodiscard]] std::int32_t get_cur_node(const ENode*& out_node) const noexcept;
    [[nodiscard]] std::int32_t get_child_count() const noexcept;

    std::int32_t insert(const ENode& value);
    std::int32_t update_cur(const ENode& value);
    std::int32_t delete_cur(bool with_children) noexcept;
    [[nodiscard]] std::int32_t get_cur_index() const noexcept;

private:
    struct Node;

    Node* append_child_raw(Node* parent, const ENode& value);
    static std::size_t destroy_subtree(Node* sub) noexcept;

    Node*       root_ = nullptr;
    Node*       cursor_ = nullptr;
    std::size_t count_ = 0;
};

// 类型 6「表」
class Map {
public:
    Map();
    Map(const Map&);
    Map& operator=(const Map&);
    Map(Map&&) noexcept;
    Map& operator=(Map&&) noexcept;
    ~Map();

    bool add_key_value(edk::bytes_view key, const ENode& value);
    [[nodiscard]] const ENode* find(edk::bytes_view key) const noexcept;
    bool del_key_value(edk::bytes_view key) noexcept;
    bool del_all() noexcept;
    [[nodiscard]] std::int32_t size() const noexcept;
    [[nodiscard]] std::vector<edk::bytes> get_all_keys() const;

private:
    [[nodiscard]] static std::string_view to_sv(edk::bytes_view key) noexcept;

    std::unordered_map<std::string, ENode, TransparentStringHash, TransparentStringEqual> entries_;
};

} // namespace edk_lib::edatastructure

namespace eds = edk_lib::edatastructure;
