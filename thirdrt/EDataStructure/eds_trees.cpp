#include "eds_core.hpp"

#include <limits>
#include <utility>

namespace edk_lib::edatastructure {

// EBiTree（类型 4「二叉树」）

struct EBiTree::Node {
    std::int32_t key = 0;
    Node*        left = nullptr;
    Node*        right = nullptr;
    Node*        parent = nullptr;
    ENode        value;

    Node(std::int32_t k, const ENode& v, Node* p)
        : key(k), parent(p), value(v) {}
};

EBiTree::EBiTree() noexcept = default;

EBiTree::EBiTree(const EBiTree& other) {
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

EBiTree& EBiTree::operator=(const EBiTree& other) {
    if (this != &other) {
        EBiTree tmp(other);
        swap(tmp);
    }
    return *this;
}

EBiTree::EBiTree(EBiTree&& other) noexcept
    : root_(std::exchange(other.root_, nullptr)),
      cursor_(std::exchange(other.cursor_, nullptr)),
      count_(std::exchange(other.count_, 0)) {}

EBiTree& EBiTree::operator=(EBiTree&& other) noexcept {
    if (this != &other) {
        clear();
        root_ = std::exchange(other.root_, nullptr);
        cursor_ = std::exchange(other.cursor_, nullptr);
        count_ = std::exchange(other.count_, 0);
    }
    return *this;
}

EBiTree::~EBiTree() noexcept {
    clear();
}

void EBiTree::swap(EBiTree& other) noexcept {
    std::swap(root_, other.root_);
    std::swap(cursor_, other.cursor_);
    std::swap(count_, other.count_);
}

bool EBiTree::is_empty() const noexcept { return root_ == nullptr; }
std::int32_t EBiTree::count() const noexcept { return static_cast<std::int32_t>(count_); }

// 1-based 深度（空树返回 0，仅根节点返回 1），采用非递归迭代遍历。
std::int32_t EBiTree::depth() const {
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

void EBiTree::clear() noexcept {
    if (root_) {
        destroy_subtree(root_);
        root_ = nullptr;
        cursor_ = nullptr;
        count_ = 0;
    }
}

std::int32_t EBiTree::go_left() noexcept {
    if (!cursor_) return err::unknown;
    if (!cursor_->left) return err::bitree_no_left;
    cursor_ = cursor_->left;
    return err::ok;
}

std::int32_t EBiTree::go_right() noexcept {
    if (!cursor_) return err::unknown;
    if (!cursor_->right) return err::bitree_no_right;
    cursor_ = cursor_->right;
    return err::ok;
}

std::int32_t EBiTree::find(std::int32_t key) noexcept {
    if (!root_) return err::unknown;
    if (key < 0) return err::invalid_param;
    Node* found = find_node(key);
    if (!found) return err::bitree_not_found;
    cursor_ = found;
    return err::ok;
}

std::int32_t EBiTree::go_root() noexcept {
    if (!root_) return err::unknown;
    cursor_ = root_;
    return err::ok;
}

std::int32_t EBiTree::go_parent() noexcept {
    if (!root_) return err::unknown;
    if (!cursor_ || !cursor_->parent) return err::is_root_no_parent;
    cursor_ = cursor_->parent;
    return err::ok;
}

std::int32_t EBiTree::get_cur_node(const ENode*& out_node) const noexcept {
    if (!cursor_) return err::unknown;
    out_node = &cursor_->value;
    return err::ok;
}

std::int32_t EBiTree::get_cur_key(std::int32_t& out_key) const noexcept {
    if (!cursor_) return err::unknown;
    out_key = cursor_->key;
    return err::ok;
}

// 与原版 EDataStruct.cpp 的 CEBiTree_Insert 保持一致：
// 显式负键返回 150；空树省略键使用 -1（下一次省略键即为 0）；
// 非空树省略键在最右侧插入 max_key + 1；显式重复键返回 110；仅在空树首次插入时移动游标。
std::int32_t EBiTree::insert(const ENode& value, std::optional<std::int32_t> key_opt) {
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

std::int32_t EBiTree::update(const ENode& value, std::int32_t key) {
    if (!root_) return err::unknown;
    if (key < 0) return err::invalid_param;
    if (Node* found = find_node(key)) {
        found->value = value;
    }
    return err::ok;
}

std::int32_t EBiTree::update_cur(const ENode& value) {
    if (!cursor_) return err::unknown;
    cursor_->value = value;
    return err::ok;
}

std::int32_t EBiTree::remove_by_key(std::int32_t key, bool with_children) noexcept {
    if (!root_ || !cursor_) return err::unknown;
    if (key < 0) return err::invalid_param;
    Node* target = find_node(key);
    if (!target) return err::unknown;
    delete_node(target, with_children);
    cursor_ = root_;
    return err::ok;
}

std::int32_t EBiTree::remove_cur(bool with_children) noexcept {
    if (!root_ || !cursor_) return err::unknown;
    delete_node(cursor_, with_children);
    cursor_ = root_;
    return err::ok;
}

EBiTree::Node* EBiTree::find_node(std::int32_t key) const noexcept {
    Node* cur = root_;
    while (cur && cur->key != key) {
        cur = (key < cur->key) ? cur->left : cur->right;
    }
    return cur;
}

// 通过右链旋转按 O(1) 额外空间非递归释放子树，无内存分配。
std::size_t EBiTree::destroy_subtree(Node* sub) noexcept {
    std::size_t destroyed = 0;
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

void EBiTree::delete_node(Node* target, bool with_children) noexcept {
    Node* parent = target->parent;
    Node** link = !parent ? &root_
                          : (parent->left == target ? &parent->left : &parent->right);

    if (with_children || (!target->left && !target->right)) {
        *link = nullptr;
        count_ -= destroy_subtree(target);
        return;
    }

    if (target->left && target->right) {
        // 与原版 EDataStruct.cpp 的 FunBiTreeDeleteNode 一致：提升左子树的最右前驱节点。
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

// ETree（类型 5「树」）

struct ETree::Node {
    ENode       value;
    Node*       parent = nullptr;
    Node*       first_child = nullptr;
    Node*       last_child = nullptr;
    Node*       prev_sibling = nullptr;
    Node*       next_sibling = nullptr;
    std::size_t child_count = 0;

    explicit Node(const ENode& v) : value(v) {}
};

ETree::ETree() noexcept = default;

ETree::ETree(const ETree& other) {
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

ETree& ETree::operator=(const ETree& other) {
    if (this != &other) {
        ETree tmp(other);
        swap(tmp);
    }
    return *this;
}

ETree::ETree(ETree&& other) noexcept
    : root_(std::exchange(other.root_, nullptr)),
      cursor_(std::exchange(other.cursor_, nullptr)),
      count_(std::exchange(other.count_, 0)) {}

ETree& ETree::operator=(ETree&& other) noexcept {
    if (this != &other) {
        clear();
        root_ = std::exchange(other.root_, nullptr);
        cursor_ = std::exchange(other.cursor_, nullptr);
        count_ = std::exchange(other.count_, 0);
    }
    return *this;
}

ETree::~ETree() noexcept {
    clear();
}

void ETree::swap(ETree& other) noexcept {
    std::swap(root_, other.root_);
    std::swap(cursor_, other.cursor_);
    std::swap(count_, other.count_);
}

bool ETree::is_empty() const noexcept { return root_ == nullptr; }
std::int32_t ETree::count() const noexcept { return static_cast<std::int32_t>(count_); }

void ETree::clear() noexcept {
    if (root_) {
        destroy_subtree(root_);
        root_ = nullptr;
        cursor_ = nullptr;
        count_ = 0;
    }
}

std::int32_t ETree::go_child() noexcept {
    if (!cursor_) return err::unknown;
    if (!cursor_->first_child) return err::tree_no_child;
    cursor_ = cursor_->first_child;
    return err::ok;
}

std::int32_t ETree::go_sibling() noexcept {
    if (!cursor_) return err::unknown;
    if (!cursor_->next_sibling) return err::tree_no_sibling;
    cursor_ = cursor_->next_sibling;
    return err::ok;
}

std::int32_t ETree::go_root() noexcept {
    if (!cursor_) return err::unknown;
    cursor_ = root_;
    return err::ok;
}

std::int32_t ETree::go_parent() noexcept {
    if (!cursor_) return err::unknown;
    if (!cursor_->parent) return err::is_root_no_parent;
    cursor_ = cursor_->parent;
    return err::ok;
}

std::int32_t ETree::get_cur_node(const ENode*& out_node) const noexcept {
    if (!cursor_) return err::unknown;
    out_node = &cursor_->value;
    return err::ok;
}

std::int32_t ETree::get_child_count() const noexcept {
    return cursor_ ? static_cast<std::int32_t>(cursor_->child_count) : 0;
}

std::int32_t ETree::insert(const ENode& value) {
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

std::int32_t ETree::update_cur(const ENode& value) {
    if (!cursor_) return err::unknown;
    cursor_->value = value;
    return err::ok;
}

std::int32_t ETree::delete_cur(bool with_children) noexcept {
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

// 返回在父节点子列表中的 1-based 序号（根节点返回 1，空树或无效时返回 -1）。
std::int32_t ETree::get_cur_index() const noexcept {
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

ETree::Node* ETree::append_child_raw(Node* parent, const ENode& value) {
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

// 通过拼接兄弟链表按 O(1) 额外空间非递归释放子树。
std::size_t ETree::destroy_subtree(Node* sub) noexcept {
    if (!sub) {
        return 0;
    }
    std::size_t destroyed = 0;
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

} // namespace edk_lib::edatastructure
