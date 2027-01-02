#include "eds_core.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace edk_lib::edatastructure {

std::int32_t& last_error_slot() noexcept {
    thread_local std::int32_t code = 0;
    return code;
}

void set_last_error(std::int32_t code) noexcept {
    last_error_slot() = code;
}

std::int32_t get_last_error() noexcept {
    return last_error_slot();
}

// 与原版 EDataStructure.cpp 的 commandResult 保持一致：
// 仅在失败（code != 0）时更新错误槽，成功调用不清空上次错误码。
bool record_result(std::int32_t code) noexcept {
    if (code != err::ok) {
        last_error_slot() = code;
        return false;
    }
    return true;
}

bool set_bool_result(abi::mdata_inf* result, std::int32_t code) noexcept {
    const bool ok = record_result(code);
    if (result) {
        *result = {};
        result->m_bool = ok ? 1 : 0;
    }
    return ok;
}

void set_raw_bool(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

void set_raw_int(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

std::string error_message(std::int32_t code) {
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

std::string last_error_message() {
    return error_message(get_last_error());
}

std::int32_t parse_attr_value(const abi::mdata_inf* slot, AttrValue& out) {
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

std::int32_t write_numeric_out(abi::mdata_inf& out, double value) noexcept {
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

ENode::ENode() noexcept = default;
ENode::ENode(ENode&&) noexcept = default;
ENode& ENode::operator=(ENode&&) noexcept = default;
ENode::~ENode() = default;

ENode::ENode(const ENode& other) {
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

ENode& ENode::operator=(const ENode& other) {
    if (this != &other) {
        ENode tmp(other);
        swap(tmp);
    }
    return *this;
}

void ENode::swap(ENode& other) noexcept {
    small_.swap(other.small_);
    large_.swap(other.large_);
}

void ENode::clear() noexcept {
    small_.clear();
    large_.reset();
}

std::size_t ENode::size() const noexcept {
    return large_ ? large_->list.size() : small_.size();
}

bool ENode::empty() const noexcept {
    return size() == 0;
}

std::int32_t ENode::add_attr(std::string_view name, AttrValue value) {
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

// 与原版 EDataStruct.cpp 保持一致：修改属性时先摘除旧项，再追加到末尾。
std::int32_t ENode::modify_attr(std::string_view name, AttrValue value) {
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

std::int32_t ENode::del_attr(std::string_view name) noexcept {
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

std::int32_t ENode::add_attr_any(std::string_view name, edk::any_arg arg) {
    AttrValue parsed;
    if (const auto status = parse_attr_value(arg.raw(), parsed); status != err::ok) {
        return status;
    }
    return add_attr(name, std::move(parsed));
}

std::int32_t ENode::modify_attr_any(std::string_view name, edk::any_arg arg) {
    AttrValue parsed;
    if (const auto status = parse_attr_value(arg.raw(), parsed); status != err::ok) {
        return status;
    }
    return modify_attr(name, std::move(parsed));
}

std::int32_t ENode::get_attr_kind(std::string_view name, std::int32_t& out_kind) const noexcept {
    const Entry* entry = find_entry(name);
    if (!entry) {
        return err::attr_not_found;
    }
    out_kind = static_cast<std::int32_t>(entry->value.index());
    return err::ok;
}

std::int32_t ENode::get_double(std::string_view name, double& out) const noexcept {
    const Entry* entry = find_entry(name);
    if (!entry) return err::attr_not_found;
    const auto* val = std::get_if<double>(&entry->value);
    if (!val) return err::attr_type_mismatch;
    out = *val;
    return err::ok;
}

std::int32_t ENode::get_bool(std::string_view name, bool& out) const noexcept {
    const Entry* entry = find_entry(name);
    if (!entry) return err::attr_not_found;
    const auto* val = std::get_if<bool>(&entry->value);
    if (!val) return err::attr_type_mismatch;
    out = *val;
    return err::ok;
}

std::int32_t ENode::get_date(std::string_view name, double& out) const noexcept {
    const Entry* entry = find_entry(name);
    if (!entry) return err::attr_not_found;
    const auto* val = std::get_if<DateVal>(&entry->value);
    if (!val) return err::attr_type_mismatch;
    out = val->value;
    return err::ok;
}

std::int32_t ENode::get_text(std::string_view name, std::string& out) const {
    const Entry* entry = find_entry(name);
    if (!entry) return err::attr_not_found;
    const auto* val = std::get_if<std::string>(&entry->value);
    if (!val) return err::attr_type_mismatch;
    out = *val;
    return err::ok;
}

std::int32_t ENode::get_bin(std::string_view name, std::vector<std::uint8_t>& out) const {
    const Entry* entry = find_entry(name);
    if (!entry) return err::attr_not_found;
    const auto* val = std::get_if<std::vector<std::uint8_t>>(&entry->value);
    if (!val) return err::attr_type_mismatch;
    out = *val;
    return err::ok;
}

std::int32_t ENode::get_bin_bytes(std::string_view name, edk::bytes& out) const {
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

std::vector<std::string> ENode::get_all_attr_names() const {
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

const ENode::Entry* ENode::find_entry(std::string_view name) const noexcept {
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

void ENode::promote_to_large() {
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

// 读取输入 ENode 参数（兼容直接传值与 dt_is_var 传址）。
const ENode* get_node_param(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    const auto* box = detail::get_required_compound_ptr<edk::object_box<ENode>>(args[idx]);
    return box ? box->ptr : nullptr;
}

// 访问声明为 ArgState::ReceiveVar 的输出 ENode 参数。
// 在易语言 ABI 中，复合类型的参考参数始终通过 m_ppCompoundData (void**) 传递。
edk::object_box<ENode>* get_node_out_box(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    if (!args[idx].m_ppCompoundData || !*args[idx].m_ppCompoundData) {
        return nullptr;
    }
    return static_cast<edk::object_box<ENode>*>(*args[idx].m_ppCompoundData);
}

bool write_node_param(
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

bool write_node_param(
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

bool clear_node_param(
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

std::optional<std::int32_t> get_opt_int(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return args[idx].m_int;
}

bool get_opt_bool(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_bool != 0;
}

bool get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t& out) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    out = args[idx].m_int;
    return true;
}

bool write_int_out(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pInt) {
        return false;
    }
    *args[idx].m_pInt = value;
    return true;
}

std::int32_t write_text_array_out(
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

} // namespace edk_lib::edatastructure
