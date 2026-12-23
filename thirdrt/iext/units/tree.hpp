#pragma once
#include "native.hpp"
namespace iext::units {
struct Node {
    std::string text;
    int image{}, selected{}, data{};
    uint32_t flags{};
    int level{1};
};
struct Tree : Unit {
    enum Property {
        Border,
        TextColor,
        Background,
        Buttons,
        Lines,
        RootLines,
        Editable,
        ShowSelected,
        Current,
        Height,
        Font,
        Images,
        Items,
        EditingText,
        Checks,
        StateImages,
        StateCount
    };
    HIMAGELIST images{}, states{};
    Tree();
    ~Tree();
    LPCWSTR window_class() const override { return WC_TREEVIEWW; }
    DWORD style() override;
    void apply(int) override;
    void snapshot(int) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    bool enabled(int p) override { return (p != StateImages && p != StateCount) || num(Checks); }
    Reply parent(UINT, WPARAM, LPARAM) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    HTREEITEM next(HTREEITEM h, HTREEITEM boundary = nullptr) const;
    HTREEITEM at(int index) const;
    int index(HTREEITEM) const;
    int depth(HTREEITEM) const;
    TVITEMW get(HTREEITEM, UINT mask) const;
    bool set(TVITEMW item) const { return item.hItem && TreeView_SetItem(window, &item); }
    std::string caption(HTREEITEM) const;
    HTREEITEM add(HTREEITEM parent, const Node&);
    int check(HTREEITEM) const;
    void set_check(int index, int value, bool children);
    void update_states();
};
} // namespace iext::units
