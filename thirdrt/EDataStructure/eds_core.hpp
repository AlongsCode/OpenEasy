#pragma once

#include <edk.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace edk_lib::edatastructure {

namespace abi = edk::abi;

// ============================================================================
// 1. Error Codes, Thread-Local Last Error & ABI Result Helpers
// ============================================================================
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

[[nodiscard]] inline std::int32_t& last_error_slot() noexcept {
    thread_local std::int32_t code = 0;
    return code;
}

inline void set_last_error(std::int32_t code) noexcept {
    last_error_slot() = code;
}

[[nodiscard]] inline std::int32_t get_last_error() noexcept {
    return last_error_slot();
}

// Parity with original EDataStructure.cpp `commandResult`:
// only updates last_error_slot() on failure (code != 0); a successful call keeps the last error readable.
inline bool record_result(std::int32_t code) noexcept {
    if (code != err::ok) {
        last_error_slot() = code;
        return false;
    }
    return true;
}

inline bool set_bool_result(abi::mdata_inf* result, std::int32_t code) noexcept {
    const bool ok = record_result(code);
    if (result) {
        *result = {};
        result->m_bool = ok ? 1 : 0;
    }
    return ok;
}

inline void set_raw_bool(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

inline void set_raw_int(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

[[nodiscard]] inline std::string error_message(std::int32_t code) {
#ifdef _WIN32
#define EDS_ERR_STR(lit) ::edk::os::from_wide(L##lit)
#else
#define EDS_ERR_STR(lit) std::string(lit)
#endif
    switch (code) {
    case err::attr_exists:        return EDS_ERR_STR("节点中已经存在同名的属性");
    case err::attr_not_found:     return EDS_ERR_STR("节点中不存在该名称的属性");
    case err::attr_type_mismatch: return EDS_ERR_STR("要得到的节点属性值的数据类型不合乎要求");
    case err::attr_unsupported:   return EDS_ERR_STR("节点属性值不支持这种数据类型");
    case err::list_dup_key:       return EDS_ERR_STR("链表中存在相同键值的节点");
    case err::list_key_not_found: return EDS_ERR_STR("链表中不存在该键值的节点");
    case err::stack_empty:        return EDS_ERR_STR("当前栈为空栈，没有可用数据");
    case err::queue_empty:        return EDS_ERR_STR("当前队列为空队列，没有可用数据");
    case err::param_not_numeric:  return EDS_ERR_STR("参数的数据类型不是数值型的");
    case err::bitree_dup_key:     return EDS_ERR_STR("当前二叉树中已存在该键值的节点");
    case err::delete_failed:      return EDS_ERR_STR("无法删除节点");
    case err::has_children:       return EDS_ERR_STR("该节点拥有子节点，删除节点失败");
    case err::bitree_not_found:   return EDS_ERR_STR("指定键值的节点不存在");
    case err::is_root_no_parent:  return EDS_ERR_STR("该节点为根节点，不存在父节点");
    case err::bitree_no_left:     return EDS_ERR_STR("当前节点没有左子树");
    case err::bitree_no_right:    return EDS_ERR_STR("当前节点没有右子树");
    case err::tree_no_child:      return EDS_ERR_STR("当前节点没有子节点");
    case err::tree_no_sibling:    return EDS_ERR_STR("当前节点的下一个兄弟节点不存在");
    case err::negative_key:       return EDS_ERR_STR("插入的节点键值不能为负数");
    case err::invalid_param:      return EDS_ERR_STR("参数不正确");
    default:                      return EDS_ERR_STR("未知错误");
    }
#undef EDS_ERR_STR
}

[[nodiscard]] inline std::string last_error_message() {
    return error_message(get_last_error());
}

// ============================================================================
// 2. Transparent String Hash/Equal (Zero-Allocation std::string_view Lookup)
// ============================================================================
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

// ============================================================================
// 3. ENode (Type 0「节点」) — Adaptive Small/Large Ordered Attribute Map
// ============================================================================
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

[[nodiscard]] inline std::int32_t parse_attr_value(const abi::mdata_inf* slot, AttrValue& out) {
    if (!slot) {
        return err::attr_unsupported;
    }
    switch (slot->m_dtDataType) {
    case abi::sdt_byte:
        out = static_cast<double>(slot->m_byte);
        return err::ok;
    case abi::sdt_short:
        out = static_cast<double>(slot->m_short);
        return err::ok;
    case abi::sdt_int:
        out = static_cast<double>(slot->m_int);
        return err::ok;
    case abi::sdt_int64:
        out = static_cast<double>(slot->m_int64);
        return err::ok;
    case abi::sdt_float:
        out = static_cast<double>(slot->m_float);
        return err::ok;
    case abi::sdt_double:
        out = slot->m_double;
        return err::ok;
    case abi::sdt_bool:
        out = (slot->m_bool != 0);
        return err::ok;
    case abi::sdt_date_time:
        out = DateVal{ slot->m_date };
        return err::ok;
    case abi::sdt_text:
        out = slot->m_pText ? std::string(slot->m_pText) : std::string{};
        return err::ok;
    case abi::sdt_bin: {
        const auto sp = edk::bin_to_span(slot->m_pBin);
        out = std::vector<std::uint8_t>(sp.begin(), sp.end());
        return err::ok;
    }
    default:
        return err::attr_unsupported;
    }
}

[[nodiscard]] inline std::int32_t write_numeric_out(abi::mdata_inf& out, double value) noexcept {
    const auto dt = out.m_dtDataType & ~abi::dt_is_var;
    switch (dt) {
    case abi::sdt_byte:
        if (!out.m_pByte) return err::invalid_param;
        *out.m_pByte = static_cast<abi::byte_t>(static_cast<std::int64_t>(value));
        return err::ok;
    case abi::sdt_short:
        if (!out.m_pShort) return err::invalid_param;
        *out.m_pShort = static_cast<std::int16_t>(static_cast<std::int64_t>(value));
        return err::ok;
    case abi::sdt_int:
        if (!out.m_pInt) return err::invalid_param;
        *out.m_pInt = static_cast<std::int32_t>(static_cast<std::int64_t>(value));
        return err::ok;
    case abi::sdt_int64:
        if (!out.m_pInt64) return err::invalid_param;
        *out.m_pInt64 = static_cast<std::int64_t>(value);
        return err::ok;
    case abi::sdt_float:
        if (!out.m_pFloat) return err::invalid_param;
        *out.m_pFloat = static_cast<float>(value);
        return err::ok;
    case abi::sdt_double:
        if (!out.m_pDouble) return err::invalid_param;
        *out.m_pDouble = value;
        return err::ok;
    default:
        return err::param_not_numeric;
    }
}

class ENode {
public:
    struct Entry {
        std::string name;
        AttrValue   value;
    };

    ENode() noexcept = default;
    ENode(ENode&&) noexcept = default;
    ENode& operator=(ENode&&) noexcept = default;
    ~ENode() = default;

    ENode(const ENode& other) {
        if (!other.large_) {
            small_ = other.small_;
        } else {
            auto lg = std::make_unique<LargeStorage>();
            lg->index.reserve(other.large_->list.size());
            for (const auto& entry : other.large_->list) {
                lg->list.push_back(entry);
                auto it = std::prev(lg->list.end());
                lg->index.emplace(std::string_view(it->name), it);
            }
            large_ = std::move(lg);
        }
    }

    ENode& operator=(const ENode& other) {
        if (this != &other) {
            ENode tmp(other);
            swap(tmp);
        }
        return *this;
    }

    void swap(ENode& other) noexcept {
        small_.swap(other.small_);
        large_.swap(other.large_);
    }

    void clear() noexcept {
        small_.clear();
        large_.reset();
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return large_ ? large_->list.size() : small_.size();
    }

    [[nodiscard]] bool empty() const noexcept {
        return size() == 0;
    }

    std::int32_t add_attr(std::string_view name, AttrValue value) {
        if (!large_) {
            for (const auto& entry : small_) {
                if (entry.name == name) {
                    return err::attr_exists;
                }
            }
            if (small_.size() < kSmallThreshold) {
                small_.push_back(Entry{ std::string(name), std::move(value) });
                return err::ok;
            }
            promote_to_large();
        }
        if (large_->index.find(name) != large_->index.end()) {
            return err::attr_exists;
        }
        large_->list.push_back(Entry{ std::string(name), std::move(value) });
        auto it = std::prev(large_->list.end());
        large_->index.emplace(std::string_view(it->name), it);
        return err::ok;
    }

    // Parity with original EDataStruct.cpp: modifying unlinks the old entry and appends at the tail.
    std::int32_t modify_attr(std::string_view name, AttrValue value) {
        if (!large_) {
            for (auto it = small_.begin(); it != small_.end(); ++it) {
                if (it->name == name) {
                    it->value = std::move(value);
                    std::rotate(it, std::next(it), small_.end());
                    return err::ok;
                }
            }
            return err::attr_not_found;
        }
        auto map_it = large_->index.find(name);
        if (map_it == large_->index.end()) {
            return err::attr_not_found;
        }
        auto list_it = map_it->second;
        list_it->value = std::move(value);
        large_->list.splice(large_->list.end(), large_->list, list_it);
        return err::ok;
    }

    std::int32_t del_attr(std::string_view name) noexcept {
        if (!large_) {
            for (auto it = small_.begin(); it != small_.end(); ++it) {
                if (it->name == name) {
                    small_.erase(it);
                    return err::ok;
                }
            }
            return err::attr_not_found;
        }
        auto map_it = large_->index.find(name);
        if (map_it == large_->index.end()) {
            return err::attr_not_found;
        }
        auto list_it = map_it->second;
        large_->index.erase(map_it);
        large_->list.erase(list_it);
        return err::ok;
    }

    std::int32_t add_attr_any(std::string_view name, edk::any_arg arg) {
        AttrValue parsed;
        if (const auto status = parse_attr_value(arg.raw(), parsed); status != err::ok) {
            return status;
        }
        return add_attr(name, std::move(parsed));
    }

    std::int32_t modify_attr_any(std::string_view name, edk::any_arg arg) {
        AttrValue parsed;
        if (const auto status = parse_attr_value(arg.raw(), parsed); status != err::ok) {
            return status;
        }
        return modify_attr(name, std::move(parsed));
    }

    [[nodiscard]] std::int32_t get_attr_kind(std::string_view name, std::int32_t& out_kind) const noexcept {
        const Entry* entry = find_entry(name);
        if (!entry) {
            return err::attr_not_found;
        }
        out_kind = static_cast<std::int32_t>(entry->value.index());
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_double(std::string_view name, double& out) const noexcept {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<double>(&entry->value);
        if (!val) return err::attr_type_mismatch;
        out = *val;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_bool(std::string_view name, bool& out) const noexcept {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<bool>(&entry->value);
        if (!val) return err::attr_type_mismatch;
        out = *val;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_date(std::string_view name, double& out) const noexcept {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<DateVal>(&entry->value);
        if (!val) return err::attr_type_mismatch;
        out = val->value;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_text(std::string_view name, std::string& out) const {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<std::string>(&entry->value);
        if (!val) return err::attr_type_mismatch;
        out = *val;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_bin(std::string_view name, std::vector<std::uint8_t>& out) const {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<std::vector<std::uint8_t>>(&entry->value);
        if (!val) return err::attr_type_mismatch;
        out = *val;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_bin_bytes(std::string_view name, edk::bytes& out) const {
        const Entry* entry = find_entry(name);
        if (!entry) return err::attr_not_found;
        const auto* val = std::get_if<std::vector<std::uint8_t>>(&entry->value);
        if (!val) return err::attr_type_mismatch;
#if EDK_HAS_RICH_BYTES
        out.assign(val->data(), val->size());
#else
        out.assign(val->begin(), val->end());
#endif
        return err::ok;
    }

    [[nodiscard]] std::vector<std::string> get_all_attr_names() const {
        std::vector<std::string> names;
        if (!large_) {
            names.reserve(small_.size());
            for (const auto& entry : small_) {
                names.push_back(entry.name);
            }
        } else {
            names.reserve(large_->list.size());
            for (const auto& entry : large_->list) {
                names.push_back(entry.name);
            }
        }
        return names;
    }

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

    [[nodiscard]] const Entry* find_entry(std::string_view name) const noexcept {
        if (!large_) {
            for (const auto& entry : small_) {
                if (entry.name == name) {
                    return &entry;
                }
            }
            return nullptr;
        }
        const auto map_it = large_->index.find(name);
        return (map_it != large_->index.end()) ? &(*map_it->second) : nullptr;
    }

    void promote_to_large() {
        auto lg = std::make_unique<LargeStorage>();
        lg->index.reserve(small_.size() * 2);
        for (auto& entry : small_) {
            lg->list.push_back(std::move(entry));
            auto it = std::prev(lg->list.end());
            lg->index.emplace(std::string_view(it->name), it);
        }
        small_.clear();
        small_.shrink_to_fit();
        large_ = std::move(lg);
    }

    std::vector<Entry>            small_;
    std::unique_ptr<LargeStorage> large_;
};

// ============================================================================
// 4. ABI Parameter, Output Array & Object-Box Helpers
// ============================================================================

// Safe non-throwing receiver helper for typed EDK methods (`edk::self<T>`).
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

// Raw receiver access for `ENode` / `Map` (single-element `edk::object_box<T>` layout).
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

// Read an input `ENode` parameter (ArgState::None; supports both direct and dt_is_var,
// and tolerates callers that leave m_dtDataType == 0 while populating m_pCompoundData).
[[nodiscard]] inline const ENode* get_node_param(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    const auto* box = detail::get_required_compound_ptr<edk::object_box<ENode>>(args[idx]);
    return box ? box->ptr : nullptr;
}

// Access an output `ENode` parameter declared with `ArgState::ReceiveVar`.
// In Easy Language ABI, `AS_RECEIVE_VAR` on a compound parameter ALWAYS passes `void**`
// (`m_ppCompoundData = &var_ptr`) even when `DT_IS_VAR` is NOT set (or m_dtDataType == 0).
[[nodiscard]] inline edk::object_box<ENode>* get_node_out_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    if (!args[idx].m_ppCompoundData || !*args[idx].m_ppCompoundData) {
        return nullptr;
    }
    return static_cast<edk::object_box<ENode>*>(*args[idx].m_ppCompoundData);
}

[[nodiscard]] inline bool write_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, const ENode& value) {
    auto* box = get_node_out_box(args, argc, idx);
    if (!box) {
        return false;
    }
    if (box->ptr) {
        *box->ptr = value;
    } else {
        box->ptr = new ENode(value);
    }
    return true;
}

[[nodiscard]] inline bool write_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, ENode&& value) {
    auto* box = get_node_out_box(args, argc, idx);
    if (!box) {
        return false;
    }
    if (box->ptr) {
        *box->ptr = std::move(value);
    } else {
        box->ptr = new ENode(std::move(value));
    }
    return true;
}

[[nodiscard]] inline bool clear_node_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) {
    auto* box = get_node_out_box(args, argc, idx);
    if (!box) {
        return false;
    }
    if (box->ptr) {
        box->ptr->clear();
    } else {
        box->ptr = new ENode();
    }
    return true;
}

// Scalar / optional / out-array ABI parameter helpers for raw commands.
[[nodiscard]] inline std::optional<std::int32_t> get_opt_int(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return args[idx].m_int;
}

[[nodiscard]] inline bool get_opt_bool(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_bool != 0;
}

[[nodiscard]] inline bool get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t& out) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    out = args[idx].m_int;
    return true;
}

[[nodiscard]] inline bool write_int_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pInt) {
        return false;
    }
    *args[idx].m_pInt = value;
    return true;
}

[[nodiscard]] inline std::int32_t write_text_array_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    const std::vector<std::string>& items) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_ppAryData) {
        return err::invalid_param;
    }
    void** out = args[idx].m_ppAryData;
    if (*out) {
        edk::host::notify(
            abi::NotifySys::NrsFreeAry,
            static_cast<abi::notify_param_t>(abi::sdt_text),
            reinterpret_cast<abi::notify_param_t>(*out));
        *out = nullptr;
    }
    void* ary = edk::make_text_ary(items);
    if (!ary) {
        return err::unknown;
    }
    *out = ary;
    return err::ok;
}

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

// ============================================================================
// 6. EList (Type 1「链表」) — Key-Sorted Unique-Key Bidirectional Container
// ============================================================================
class EList {
public:
    EList() = default;

    EList(const EList& other)
        : nodes_(other.nodes_), cursor_(nodes_.begin()) {}

    EList& operator=(const EList& other) {
        if (this != &other) {
            nodes_ = other.nodes_;
            cursor_ = nodes_.begin();
        }
        return *this;
    }

    EList(EList&& other) noexcept {
        if (other.nodes_.empty()) {
            cursor_ = nodes_.end();
        } else {
            const bool has_cursor = (other.cursor_ != other.nodes_.end());
            auto saved = other.cursor_;
            nodes_ = std::move(other.nodes_);
            cursor_ = has_cursor ? saved : nodes_.end();
            other.cursor_ = other.nodes_.end();
        }
    }

    EList& operator=(EList&& other) noexcept {
        if (this != &other) {
            if (other.nodes_.empty()) {
                nodes_.clear();
                cursor_ = nodes_.end();
            } else {
                const bool has_cursor = (other.cursor_ != other.nodes_.end());
                auto saved = other.cursor_;
                nodes_ = std::move(other.nodes_);
                cursor_ = has_cursor ? saved : nodes_.end();
                other.cursor_ = other.nodes_.end();
            }
        }
        return *this;
    }

    ~EList() = default;

    [[nodiscard]] bool is_empty() const noexcept { return nodes_.empty(); }
    [[nodiscard]] std::int32_t count() const noexcept { return static_cast<std::int32_t>(nodes_.size()); }

    std::int32_t add_node(const ENode& value, std::optional<std::int32_t> key_opt) {
        if (key_opt.has_value()) {
            const std::int32_t key = *key_opt;
            if (key < 0) {
                return err::negative_key;
            }
            const bool was_empty = nodes_.empty();
            auto [it, inserted] = nodes_.try_emplace(key, value);
            if (!inserted) {
                return err::list_dup_key;
            }
            if (was_empty) {
                cursor_ = it;
            }
            return err::ok;
        }
        if (nodes_.empty()) {
            auto [it, inserted] = nodes_.emplace(0, value);
            (void)inserted;
            cursor_ = it;
            return err::ok;
        }
        const std::int32_t max_key = nodes_.rbegin()->first;
        if (max_key == (std::numeric_limits<std::int32_t>::max)()) {
            return err::unknown;
        }
        nodes_.emplace_hint(nodes_.end(), max_key + 1, value);
        return err::ok;
    }

    std::int32_t remove_head() noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        erase_iter(nodes_.begin());
        return err::ok;
    }

    std::int32_t remove_tail() noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        erase_iter(std::prev(nodes_.end()));
        return err::ok;
    }

    std::int32_t remove_cur() noexcept {
        if (nodes_.empty() || cursor_ == nodes_.end()) {
            return err::invalid_param;
        }
        erase_iter(cursor_);
        return err::ok;
    }

    std::int32_t remove_all() noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        nodes_.clear();
        cursor_ = nodes_.end();
        return err::ok;
    }

    std::int32_t remove_by_key(std::int32_t key) noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        const auto it = nodes_.find(key);
        if (it == nodes_.end()) {
            return err::list_key_not_found;
        }
        erase_iter(it);
        return err::ok;
    }

    std::int32_t update_cur(const ENode& value) {
        if (nodes_.empty() || cursor_ == nodes_.end()) {
            return err::invalid_param;
        }
        cursor_->second = value;
        return err::ok;
    }

    // Does NOT move cursor (exact parity with EDataStruct.cpp `UpdateFromKey`).
    std::int32_t update_by_key(const ENode& value, std::int32_t key) {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        const auto it = nodes_.find(key);
        if (it == nodes_.end()) {
            return err::list_key_not_found;
        }
        it->second = value;
        return err::ok;
    }

    bool go_next() noexcept {
        if (nodes_.empty() || cursor_ == nodes_.end()) {
            return false;
        }
        const auto next = std::next(cursor_);
        if (next == nodes_.end()) {
            return false;
        }
        cursor_ = next;
        return true;
    }

    bool go_prev() noexcept {
        if (nodes_.empty() || cursor_ == nodes_.end() || cursor_ == nodes_.begin()) {
            return false;
        }
        --cursor_;
        return true;
    }

    void go_head() noexcept {
        if (!nodes_.empty()) {
            cursor_ = nodes_.begin();
        }
    }

    void go_tail() noexcept {
        if (!nodes_.empty()) {
            cursor_ = std::prev(nodes_.end());
        }
    }

    std::int32_t search(std::int32_t key) noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        const auto it = nodes_.find(key);
        if (it == nodes_.end()) {
            return err::list_key_not_found;
        }
        cursor_ = it;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_cur_key(std::int32_t& out_key) const noexcept {
        if (nodes_.empty() || cursor_ == nodes_.end()) {
            return err::invalid_param;
        }
        out_key = cursor_->first;
        return err::ok;
    }

    [[nodiscard]] const ENode* get_cur_node() const noexcept {
        return (nodes_.empty() || cursor_ == nodes_.end()) ? nullptr : &cursor_->second;
    }

    // Does NOT move cursor (exact parity with EDataStruct.cpp `GetNodeFromKey`).
    [[nodiscard]] std::int32_t get_node_by_key(std::int32_t key, const ENode*& out_node) const noexcept {
        if (nodes_.empty()) {
            return err::invalid_param;
        }
        const auto it = nodes_.find(key);
        if (it == nodes_.end()) {
            return err::list_key_not_found;
        }
        out_node = &it->second;
        return err::ok;
    }

private:
    using MapType = std::map<std::int32_t, ENode>;

    void erase_iter(MapType::iterator it) noexcept {
        if (cursor_ == it) {
            cursor_ = (it != nodes_.begin()) ? std::prev(it) : std::next(it);
        }
        nodes_.erase(it);
    }

    MapType           nodes_{};
    MapType::iterator cursor_ = nodes_.end();
};

// ============================================================================
// 7. EStack (Type 2「栈」) — Contiguous Vector-Backed LIFO Stack
// ============================================================================
class EStack {
public:
    EStack() = default;
    EStack(const EStack&) = default;
    EStack& operator=(const EStack&) = default;
    EStack(EStack&&) noexcept = default;
    EStack& operator=(EStack&&) noexcept = default;
    ~EStack() = default;

    [[nodiscard]] bool is_empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::int32_t count() const noexcept { return static_cast<std::int32_t>(items_.size()); }
    void clear() noexcept { items_.clear(); }

    void push(const ENode& value) { items_.push_back(value); }

    [[nodiscard]] const ENode* peek() const noexcept {
        return items_.empty() ? nullptr : &items_.back();
    }

    [[nodiscard]] bool pop(ENode& out) noexcept {
        if (items_.empty()) {
            return false;
        }
        out = std::move(items_.back());
        items_.pop_back();
        return true;
    }

    // Exact parity with EDataStructure.cpp `StackPeek` / `StackPop` (error 200 on empty or null out).
    [[nodiscard]] std::int32_t peek_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const {
        if (items_.empty()) {
            return err::invalid_param;
        }
        return write_node_param(args, argc, idx, items_.back()) ? err::ok : err::invalid_param;
    }

    [[nodiscard]] std::int32_t pop_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) {
        if (items_.empty()) {
            return err::invalid_param;
        }
        if (!write_node_param(args, argc, idx, std::move(items_.back()))) {
            return err::invalid_param;
        }
        items_.pop_back();
        return err::ok;
    }

private:
    std::vector<ENode> items_;
};

// ============================================================================
// 8. EQueue (Type 3「队列」) — Deque-Backed FIFO Queue
// ============================================================================
class EQueue {
public:
    EQueue() = default;
    EQueue(const EQueue&) = default;
    EQueue& operator=(const EQueue&) = default;
    EQueue(EQueue&&) noexcept = default;
    EQueue& operator=(EQueue&&) noexcept = default;
    ~EQueue() = default;

    [[nodiscard]] bool is_empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::int32_t count() const noexcept { return static_cast<std::int32_t>(items_.size()); }
    void clear() noexcept { items_.clear(); }

    void push(const ENode& value) { items_.push_back(value); }

    [[nodiscard]] const ENode* peek() const noexcept {
        return items_.empty() ? nullptr : &items_.front();
    }

    [[nodiscard]] bool pop(ENode& out) noexcept {
        if (items_.empty()) {
            return false;
        }
        out = std::move(items_.front());
        items_.pop_front();
        return true;
    }

    // Exact parity with EDataStructure.cpp `QueuePeek` / `QueuePop` (error 107 on empty).
    [[nodiscard]] std::int32_t peek_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const {
        if (items_.empty()) {
            return err::queue_empty;
        }
        return write_node_param(args, argc, idx, items_.front()) ? err::ok : err::invalid_param;
    }

    [[nodiscard]] std::int32_t pop_to_param(
        abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) {
        if (items_.empty()) {
            return err::queue_empty;
        }
        if (!write_node_param(args, argc, idx, std::move(items_.front()))) {
            return err::invalid_param;
        }
        items_.pop_front();
        return err::ok;
    }

private:
    std::deque<ENode> items_;
};

// ============================================================================
// 9. EBiTree (Type 4「二叉树」) — Strictly Iterative BST with O(1) Parent/Count
// ============================================================================
class EBiTree {
public:
    EBiTree() noexcept = default;

    EBiTree(const EBiTree& other) {
        if (!other.root_) {
            return;
        }
        try {
            root_ = new Node(other.root_->key, other.root_->value, nullptr);
            count_ = 1;
            std::vector<std::pair<const Node*, Node*>> stack;
            stack.emplace_back(other.root_, root_);
            while (!stack.empty()) {
                const auto [src, dst] = stack.back();
                stack.pop_back();
                if (src->right) {
                    dst->right = new Node(src->right->key, src->right->value, dst);
                    ++count_;
                    stack.emplace_back(src->right, dst->right);
                }
                if (src->left) {
                    dst->left = new Node(src->left->key, src->left->value, dst);
                    ++count_;
                    stack.emplace_back(src->left, dst->left);
                }
            }
            cursor_ = root_;
        } catch (...) {
            clear();
            throw;
        }
    }

    EBiTree& operator=(const EBiTree& other) {
        if (this != &other) {
            EBiTree tmp(other);
            swap(tmp);
        }
        return *this;
    }

    EBiTree(EBiTree&& other) noexcept
        : root_(std::exchange(other.root_, nullptr)),
          cursor_(std::exchange(other.cursor_, nullptr)),
          count_(std::exchange(other.count_, 0)) {}

    EBiTree& operator=(EBiTree&& other) noexcept {
        if (this != &other) {
            clear();
            root_ = std::exchange(other.root_, nullptr);
            cursor_ = std::exchange(other.cursor_, nullptr);
            count_ = std::exchange(other.count_, 0);
        }
        return *this;
    }

    ~EBiTree() noexcept {
        clear();
    }

    void swap(EBiTree& other) noexcept {
        std::swap(root_, other.root_);
        std::swap(cursor_, other.cursor_);
        std::swap(count_, other.count_);
    }

    [[nodiscard]] bool is_empty() const noexcept { return root_ == nullptr; }
    [[nodiscard]] std::int32_t count() const noexcept { return static_cast<std::int32_t>(count_); }

    // 1-based depth (0 when empty, 1 for single root), strictly iterative.
    [[nodiscard]] std::int32_t depth() const {
        if (!root_) {
            return 0;
        }
        std::int32_t max_depth = 0;
        std::vector<std::pair<const Node*, std::int32_t>> stack;
        stack.emplace_back(root_, 1);
        while (!stack.empty()) {
            const auto [node, lvl] = stack.back();
            stack.pop_back();
            if (lvl > max_depth) {
                max_depth = lvl;
            }
            if (node->left) {
                stack.emplace_back(node->left, lvl + 1);
            }
            if (node->right) {
                stack.emplace_back(node->right, lvl + 1);
            }
        }
        return max_depth;
    }

    void clear() noexcept {
        if (root_) {
            destroy_subtree(root_);
            root_ = nullptr;
            cursor_ = nullptr;
            count_ = 0;
        }
    }

    std::int32_t go_left() noexcept {
        if (!cursor_) return err::unknown;
        if (!cursor_->left) return err::bitree_no_left;
        cursor_ = cursor_->left;
        return err::ok;
    }

    std::int32_t go_right() noexcept {
        if (!cursor_) return err::unknown;
        if (!cursor_->right) return err::bitree_no_right;
        cursor_ = cursor_->right;
        return err::ok;
    }

    std::int32_t find(std::int32_t key) noexcept {
        if (!root_) return err::unknown;
        if (key < 0) return err::invalid_param;
        Node* found = find_node(key);
        if (!found) return err::bitree_not_found;
        cursor_ = found;
        return err::ok;
    }

    std::int32_t go_root() noexcept {
        if (!root_) return err::unknown;
        cursor_ = root_;
        return err::ok;
    }

    std::int32_t go_parent() noexcept {
        if (!root_) return err::unknown;
        if (!cursor_ || !cursor_->parent) return err::is_root_no_parent;
        cursor_ = cursor_->parent;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_cur_node(const ENode*& out_node) const noexcept {
        if (!cursor_) return err::unknown;
        out_node = &cursor_->value;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_cur_key(std::int32_t& out_key) const noexcept {
        if (!cursor_) return err::unknown;
        out_key = cursor_->key;
        return err::ok;
    }

    // Exact parity with EDataStruct.cpp `CEBiTree_Insert`:
    // explicit negative key -> 150; omitted key on empty tree uses -1 (so next omitted key is 0);
    // omitted key on non-empty tree inserts max_key + 1 as rightmost child;
    // duplicate explicit key -> 110; cursor only set when inserting into empty tree.
    std::int32_t insert(const ENode& value, std::optional<std::int32_t> key_opt) {
        if (key_opt.has_value() && *key_opt < 0) {
            return err::negative_key;
        }
        if (!root_) {
            root_ = new Node(key_opt.value_or(-1), value, nullptr);
            cursor_ = root_;
            count_ = 1;
            return err::ok;
        }
        if (!key_opt.has_value()) {
            Node* cur = root_;
            while (cur->right) {
                cur = cur->right;
            }
            if (cur->key == (std::numeric_limits<std::int32_t>::max)()) {
                return err::unknown;
            }
            cur->right = new Node(cur->key + 1, value, cur);
            ++count_;
            return err::ok;
        }
        const std::int32_t key = *key_opt;
        Node* cur = root_;
        while (true) {
            if (cur->key == key) {
                return err::bitree_dup_key;
            }
            if (key < cur->key) {
                if (!cur->left) {
                    cur->left = new Node(key, value, cur);
                    ++count_;
                    return err::ok;
                }
                cur = cur->left;
            } else {
                if (!cur->right) {
                    cur->right = new Node(key, value, cur);
                    ++count_;
                    return err::ok;
                }
                cur = cur->right;
            }
        }
    }

    // Exact parity with EDataStructure.cpp `BiTreeUpdate` & EDataStruct.cpp `CEBiTree_Update`.
    std::int32_t update(const ENode& value, std::int32_t key) {
        if (!root_) return err::unknown;
        if (key < 0) return err::invalid_param;
        if (Node* found = find_node(key)) {
            found->value = value;
        }
        return err::ok;
    }

    std::int32_t update_cur(const ENode& value) {
        if (!cursor_) return err::unknown;
        cursor_->value = value;
        return err::ok;
    }

    std::int32_t remove_by_key(std::int32_t key, bool with_children) noexcept {
        if (!root_ || !cursor_) return err::unknown;
        if (key < 0) return err::invalid_param;
        Node* target = find_node(key);
        if (!target) return err::unknown;
        delete_node(target, with_children);
        cursor_ = root_;
        return err::ok;
    }

    std::int32_t remove_cur(bool with_children) noexcept {
        if (!root_ || !cursor_) return err::unknown;
        delete_node(cursor_, with_children);
        cursor_ = root_;
        return err::ok;
    }

private:
    struct Node {
        std::int32_t key = 0;
        Node*        left = nullptr;
        Node*        right = nullptr;
        Node*        parent = nullptr;
        ENode        value;

        Node(std::int32_t k, const ENode& v, Node* p)
            : key(k), parent(p), value(v) {}
    };

    [[nodiscard]] Node* find_node(std::int32_t key) const noexcept {
        Node* cur = root_;
        while (cur && cur->key != key) {
            cur = (key < cur->key) ? cur->left : cur->right;
        }
        return cur;
    }

    // Strictly iterative post-order/stackless-safe subtree destruction.
    static std::size_t destroy_subtree(Node* sub) noexcept {
        std::size_t destroyed = 0;
        // O(1) extra space via right-spine rotation (Day-Stout-Warren style) — never allocates!
        Node* cur = sub;
        while (cur) {
            if (cur->left) {
                Node* left = cur->left;
                cur->left = left->right;
                left->right = cur;
                cur = left;
            } else {
                Node* next = cur->right;
                delete cur;
                ++destroyed;
                cur = next;
            }
        }
        return destroyed;
    }

    void delete_node(Node* target, bool with_children) noexcept {
        Node* parent = target->parent;
        Node** link = !parent ? &root_
                              : (parent->left == target ? &parent->left : &parent->right);

        if (with_children || (!target->left && !target->right)) {
            *link = nullptr;
            count_ -= destroy_subtree(target);
            return;
        }

        if (target->left && target->right) {
            // Exact parity with EDataStruct.cpp `FunBiTreeDeleteNode`:
            // promote the in-order predecessor (rightmost node of target->left).
            Node* pred = target->left;
            while (pred->right) {
                pred = pred->right;
            }
            if (pred != target->left) {
                pred->parent->right = pred->left;
                if (pred->left) {
                    pred->left->parent = pred->parent;
                }
                pred->left = target->left;
                pred->left->parent = pred;
            }
            pred->right = target->right;
            pred->right->parent = pred;
            pred->parent = parent;
            *link = pred;
            delete target;
            --count_;
            return;
        }

        Node* child = target->left ? target->left : target->right;
        child->parent = parent;
        *link = child;
        delete target;
        --count_;
    }

    Node*       root_ = nullptr;
    Node*       cursor_ = nullptr;
    std::size_t count_ = 0;
};

// ============================================================================
// 10. ETree (Type 5「树」) — Strictly Iterative N-ary Tree with O(1) Ops
// ============================================================================
class ETree {
public:
    ETree() noexcept = default;

    ETree(const ETree& other) {
        if (!other.root_) {
            return;
        }
        try {
            root_ = new Node(other.root_->value);
            count_ = 1;
            std::vector<std::pair<const Node*, Node*>> stack;
            stack.emplace_back(other.root_, root_);
            while (!stack.empty()) {
                const auto [src, dst] = stack.back();
                stack.pop_back();
                for (const Node* sc = src->first_child; sc != nullptr; sc = sc->next_sibling) {
                    Node* dc = append_child_raw(dst, sc->value);
                    if (sc->first_child) {
                        stack.emplace_back(sc, dc);
                    }
                }
            }
            cursor_ = root_;
        } catch (...) {
            clear();
            throw;
        }
    }

    ETree& operator=(const ETree& other) {
        if (this != &other) {
            ETree tmp(other);
            swap(tmp);
        }
        return *this;
    }

    ETree(ETree&& other) noexcept
        : root_(std::exchange(other.root_, nullptr)),
          cursor_(std::exchange(other.cursor_, nullptr)),
          count_(std::exchange(other.count_, 0)) {}

    ETree& operator=(ETree&& other) noexcept {
        if (this != &other) {
            clear();
            root_ = std::exchange(other.root_, nullptr);
            cursor_ = std::exchange(other.cursor_, nullptr);
            count_ = std::exchange(other.count_, 0);
        }
        return *this;
    }

    ~ETree() noexcept {
        clear();
    }

    void swap(ETree& other) noexcept {
        std::swap(root_, other.root_);
        std::swap(cursor_, other.cursor_);
        std::swap(count_, other.count_);
    }

    [[nodiscard]] bool is_empty() const noexcept { return root_ == nullptr; }
    [[nodiscard]] std::int32_t count() const noexcept { return static_cast<std::int32_t>(count_); }

    void clear() noexcept {
        if (root_) {
            destroy_subtree(root_);
            root_ = nullptr;
            cursor_ = nullptr;
            count_ = 0;
        }
    }

    std::int32_t go_child() noexcept {
        if (!cursor_) return err::unknown;
        if (!cursor_->first_child) return err::tree_no_child;
        cursor_ = cursor_->first_child;
        return err::ok;
    }

    std::int32_t go_sibling() noexcept {
        if (!cursor_) return err::unknown;
        if (!cursor_->next_sibling) return err::tree_no_sibling;
        cursor_ = cursor_->next_sibling;
        return err::ok;
    }

    std::int32_t go_root() noexcept {
        if (!cursor_) return err::unknown;
        cursor_ = root_;
        return err::ok;
    }

    std::int32_t go_parent() noexcept {
        if (!cursor_) return err::unknown;
        if (!cursor_->parent) return err::is_root_no_parent;
        cursor_ = cursor_->parent;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_cur_node(const ENode*& out_node) const noexcept {
        if (!cursor_) return err::unknown;
        out_node = &cursor_->value;
        return err::ok;
    }

    [[nodiscard]] std::int32_t get_child_count() const noexcept {
        return cursor_ ? static_cast<std::int32_t>(cursor_->child_count) : 0;
    }

    std::int32_t insert(const ENode& value) {
        if (!root_) {
            root_ = new Node(value);
            cursor_ = root_;
            count_ = 1;
            return err::ok;
        }
        if (!cursor_) {
            return err::unknown;
        }
        append_child_raw(cursor_, value);
        return err::ok;
    }

    std::int32_t update_cur(const ENode& value) {
        if (!cursor_) return err::unknown;
        cursor_->value = value;
        return err::ok;
    }

    std::int32_t delete_cur(bool with_children) noexcept {
        if (!root_ || !cursor_) return err::unknown;
        if (!with_children && cursor_->first_child != nullptr) {
            return err::has_children;
        }
        if (cursor_ == root_) {
            clear();
            return err::ok;
        }
        Node* target = cursor_;
        Node* p = target->parent;
        if (target->prev_sibling) {
            target->prev_sibling->next_sibling = target->next_sibling;
        } else {
            p->first_child = target->next_sibling;
        }
        if (target->next_sibling) {
            target->next_sibling->prev_sibling = target->prev_sibling;
        } else {
            p->last_child = target->prev_sibling;
        }
        --p->child_count;
        target->parent = nullptr;
        target->prev_sibling = nullptr;
        target->next_sibling = nullptr;
        count_ -= destroy_subtree(target);
        cursor_ = root_;
        return err::ok;
    }

    // 1-based index among parent's children (root returns 1; empty/invalid returns -1).
    [[nodiscard]] std::int32_t get_cur_index() const noexcept {
        if (!root_ || !cursor_) {
            return -1;
        }
        if (cursor_ == root_) {
            return 1;
        }
        const Node* p = cursor_->parent;
        if (!p) {
            return -1;
        }
        std::int32_t index = 1;
        for (const Node* s = p->first_child; s != nullptr; s = s->next_sibling, ++index) {
            if (s == cursor_) {
                return index;
            }
        }
        return -1;
    }

private:
    struct Node {
        ENode       value;
        Node*       parent = nullptr;
        Node*       first_child = nullptr;
        Node*       last_child = nullptr;
        Node*       prev_sibling = nullptr;
        Node*       next_sibling = nullptr;
        std::size_t child_count = 0;

        explicit Node(const ENode& v) : value(v) {}
    };

    Node* append_child_raw(Node* parent, const ENode& value) {
        Node* child = new Node(value);
        child->parent = parent;
        if (parent->last_child) {
            child->prev_sibling = parent->last_child;
            parent->last_child->next_sibling = child;
            parent->last_child = child;
        } else {
            parent->first_child = child;
            parent->last_child = child;
        }
        ++parent->child_count;
        ++count_;
        return child;
    }

    // O(1)-extra-space strictly iterative subtree destruction (never allocates, never recurses).
    static std::size_t destroy_subtree(Node* sub) noexcept {
        if (!sub) {
            return 0;
        }
        std::size_t destroyed = 0;
        // Detach `sub`'s sibling links so only `sub` and its descendants are freed.
        sub->next_sibling = nullptr;
        Node* work_head = sub;
        while (work_head) {
            Node* cur = work_head;
            work_head = cur->next_sibling;
            if (cur->first_child) {
                cur->last_child->next_sibling = work_head;
                work_head = cur->first_child;
            }
            delete cur;
            ++destroyed;
        }
        return destroyed;
    }

    Node*       root_ = nullptr;
    Node*       cursor_ = nullptr;
    std::size_t count_ = 0;
};

// ============================================================================
// 11. Map (Type 6「表」) — Binary Key -> ENode with O(1) Transparent Lookup
// ============================================================================
class Map {
public:
    Map() = default;
    Map(const Map&) = default;
    Map& operator=(const Map&) = default;
    Map(Map&&) noexcept = default;
    Map& operator=(Map&&) noexcept = default;
    ~Map() = default;

    bool add_key_value(edk::bytes_view key, const ENode& value) {
        const std::string_view sv = to_sv(key);
        auto it = entries_.find(sv);
        if (it != entries_.end()) {
            it->second = value;
        } else {
            entries_.emplace(std::string(sv), value);
        }
        return true;
    }

    [[nodiscard]] const ENode* find(edk::bytes_view key) const noexcept {
        const auto it = entries_.find(to_sv(key));
        return (it != entries_.end()) ? &it->second : nullptr;
    }

    bool del_key_value(edk::bytes_view key) noexcept {
        const auto it = entries_.find(to_sv(key));
        if (it == entries_.end()) {
            return false;
        }
        entries_.erase(it);
        return true;
    }

    bool del_all() noexcept {
        entries_.clear();
        return true;
    }

    [[nodiscard]] std::int32_t size() const noexcept {
        return static_cast<std::int32_t>(entries_.size());
    }

    // Returns all keys sorted in exact original `MyKey::operator<` order:
    // byte length ascending first, then unsigned-byte lexicographical memcmp ascending.
    [[nodiscard]] std::vector<edk::bytes> get_all_keys() const {
        std::vector<std::string_view> sorted;
        sorted.reserve(entries_.size());
        for (const auto& [k, _] : entries_) {
            sorted.emplace_back(k);
        }
        std::sort(sorted.begin(), sorted.end(), [](std::string_view a, std::string_view b) noexcept {
            if (a.size() != b.size()) {
                return a.size() < b.size();
            }
            return !a.empty() && std::memcmp(a.data(), b.data(), a.size()) < 0;
        });
        std::vector<edk::bytes> out;
        out.reserve(sorted.size());
        for (const std::string_view k : sorted) {
#if EDK_HAS_RICH_BYTES
            out.emplace_back(k.data(), k.size());
#else
            const auto* bytes_ptr = reinterpret_cast<const std::uint8_t*>(k.data());
            out.emplace_back(bytes_ptr, bytes_ptr + k.size());
#endif
        }
        return out;
    }

private:
    [[nodiscard]] static std::string_view to_sv(edk::bytes_view key) noexcept {
        return key.empty()
            ? std::string_view{}
            : std::string_view(reinterpret_cast<const char*>(key.data()), key.size());
    }

    std::unordered_map<std::string, ENode, TransparentStringHash, TransparentStringEqual> entries_;
};

} // namespace edk_lib::edatastructure

namespace eds = edk_lib::edatastructure;
