#include "eds_core.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>
#include <utility>

namespace edk_lib::edatastructure {

// EList（类型 1「链表」）

EList::EList() = default;

EList::EList(const EList& other)
    : nodes_(other.nodes_), cursor_(nodes_.begin()) {}

EList& EList::operator=(const EList& other) {
    if (this != &other) {
        nodes_ = other.nodes_;
        cursor_ = nodes_.begin();
    }
    return *this;
}

EList::EList(EList&& other) noexcept {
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

EList& EList::operator=(EList&& other) noexcept {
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

EList::~EList() = default;

bool EList::is_empty() const noexcept {
    return nodes_.empty();
}

std::int32_t EList::count() const noexcept {
    return static_cast<std::int32_t>(nodes_.size());
}

std::int32_t EList::add_node(const ENode& value, std::optional<std::int32_t> key_opt) {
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

std::int32_t EList::remove_head() noexcept {
    if (nodes_.empty()) {
        return err::invalid_param;
    }
    erase_iter(nodes_.begin());
    return err::ok;
}

std::int32_t EList::remove_tail() noexcept {
    if (nodes_.empty()) {
        return err::invalid_param;
    }
    erase_iter(std::prev(nodes_.end()));
    return err::ok;
}

std::int32_t EList::remove_cur() noexcept {
    if (nodes_.empty() || cursor_ == nodes_.end()) {
        return err::invalid_param;
    }
    erase_iter(cursor_);
    return err::ok;
}

std::int32_t EList::remove_all() noexcept {
    if (nodes_.empty()) {
        return err::invalid_param;
    }
    nodes_.clear();
    cursor_ = nodes_.end();
    return err::ok;
}

std::int32_t EList::remove_by_key(std::int32_t key) noexcept {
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

std::int32_t EList::update_cur(const ENode& value) {
    if (nodes_.empty() || cursor_ == nodes_.end()) {
        return err::invalid_param;
    }
    cursor_->second = value;
    return err::ok;
}

// 与原版 EDataStruct.cpp 的 UpdateFromKey 一致，按键修改不移动游标。
std::int32_t EList::update_by_key(const ENode& value, std::int32_t key) {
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

bool EList::go_next() noexcept {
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

bool EList::go_prev() noexcept {
    if (nodes_.empty() || cursor_ == nodes_.end() || cursor_ == nodes_.begin()) {
        return false;
    }
    --cursor_;
    return true;
}

void EList::go_head() noexcept {
    if (!nodes_.empty()) {
        cursor_ = nodes_.begin();
    }
}

void EList::go_tail() noexcept {
    if (!nodes_.empty()) {
        cursor_ = std::prev(nodes_.end());
    }
}

std::int32_t EList::search(std::int32_t key) noexcept {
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

std::int32_t EList::get_cur_key(std::int32_t& out_key) const noexcept {
    if (nodes_.empty() || cursor_ == nodes_.end()) {
        return err::invalid_param;
    }
    out_key = cursor_->first;
    return err::ok;
}

const ENode* EList::get_cur_node() const noexcept {
    return (nodes_.empty() || cursor_ == nodes_.end()) ? nullptr : &cursor_->second;
}

// 与原版 EDataStruct.cpp 的 GetNodeFromKey 一致，按键读取不移动游标。
std::int32_t EList::get_node_by_key(std::int32_t key, const ENode*& out_node) const noexcept {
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

void EList::erase_iter(MapType::iterator it) noexcept {
    if (cursor_ == it) {
        cursor_ = (it != nodes_.begin()) ? std::prev(it) : std::next(it);
    }
    nodes_.erase(it);
}

// EStack（类型 2「栈」）

EStack::EStack() = default;
EStack::EStack(const EStack&) = default;
EStack& EStack::operator=(const EStack&) = default;
EStack::EStack(EStack&&) noexcept = default;
EStack& EStack::operator=(EStack&&) noexcept = default;
EStack::~EStack() = default;

bool EStack::is_empty() const noexcept { return items_.empty(); }
std::int32_t EStack::count() const noexcept { return static_cast<std::int32_t>(items_.size()); }
void EStack::clear() noexcept { items_.clear(); }
void EStack::push(const ENode& value) { items_.push_back(value); }

const ENode* EStack::peek() const noexcept {
    return items_.empty() ? nullptr : &items_.back();
}

bool EStack::pop(ENode& out) noexcept {
    if (items_.empty()) {
        return false;
    }
    out = std::move(items_.back());
    items_.pop_back();
    return true;
}

// 与原版 EDataStructure.cpp 的 StackPeek / StackPop 一致（空栈或输出无效时返回错误码 200）。
std::int32_t EStack::peek_to_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const {
    if (items_.empty()) {
        return err::invalid_param;
    }
    return write_node_param(args, argc, idx, items_.back()) ? err::ok : err::invalid_param;
}

std::int32_t EStack::pop_to_param(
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

// EQueue（类型 3「队列」）

EQueue::EQueue() = default;
EQueue::EQueue(const EQueue&) = default;
EQueue& EQueue::operator=(const EQueue&) = default;
EQueue::EQueue(EQueue&&) noexcept = default;
EQueue& EQueue::operator=(EQueue&&) noexcept = default;
EQueue::~EQueue() = default;

bool EQueue::is_empty() const noexcept { return items_.empty(); }
std::int32_t EQueue::count() const noexcept { return static_cast<std::int32_t>(items_.size()); }
void EQueue::clear() noexcept { items_.clear(); }
void EQueue::push(const ENode& value) { items_.push_back(value); }

const ENode* EQueue::peek() const noexcept {
    return items_.empty() ? nullptr : &items_.front();
}

bool EQueue::pop(ENode& out) noexcept {
    if (items_.empty()) {
        return false;
    }
    out = std::move(items_.front());
    items_.pop_front();
    return true;
}

// 与原版 EDataStructure.cpp 的 QueuePeek / QueuePop 一致（空队列返回错误码 107）。
std::int32_t EQueue::peek_to_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) const {
    if (items_.empty()) {
        return err::queue_empty;
    }
    return write_node_param(args, argc, idx, items_.front()) ? err::ok : err::invalid_param;
}

std::int32_t EQueue::pop_to_param(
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

// Map（类型 6「表」）

Map::Map() = default;
Map::Map(const Map&) = default;
Map& Map::operator=(const Map&) = default;
Map::Map(Map&&) noexcept = default;
Map& Map::operator=(Map&&) noexcept = default;
Map::~Map() = default;

bool Map::add_key_value(edk::bytes_view key, const ENode& value) {
    const std::string_view sv = to_sv(key);
    auto it = entries_.find(sv);
    if (it != entries_.end()) {
        it->second = value;
    } else {
        entries_.emplace(std::string(sv), value);
    }
    return true;
}

const ENode* Map::find(edk::bytes_view key) const noexcept {
    const auto it = entries_.find(to_sv(key));
    return (it != entries_.end()) ? &it->second : nullptr;
}

bool Map::del_key_value(edk::bytes_view key) noexcept {
    const auto it = entries_.find(to_sv(key));
    if (it == entries_.end()) {
        return false;
    }
    entries_.erase(it);
    return true;
}

bool Map::del_all() noexcept {
    entries_.clear();
    return true;
}

std::int32_t Map::size() const noexcept {
    return static_cast<std::int32_t>(entries_.size());
}

// 按原版 MyKey::operator< 顺序返回所有键：先按字节长度升序，再按无符号字节字典序升序。
std::vector<edk::bytes> Map::get_all_keys() const {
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

std::string_view Map::to_sv(edk::bytes_view key) noexcept {
    return key.empty()
        ? std::string_view{}
        : std::string_view(reinterpret_cast<const char*>(key.data()), key.size());
}

} // namespace edk_lib::edatastructure
