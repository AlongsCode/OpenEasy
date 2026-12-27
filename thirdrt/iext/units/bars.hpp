#pragma once
#include "native.hpp"

namespace iext::units {
struct Part {
    int width{}, style{}, image{};
    std::string text, tip;
};
struct Button {
    int image{};
    BYTE state{}, style{};
    std::string text, tip;
};
struct Status : Unit {
    enum Property { Background, Position, Grip, Font, Images, Parts };
    std::vector<Part> parts;
    std::vector<HICON> icons;
    HIMAGELIST images{};
    Status();
    ~Status();
    LPCWSTR window_class() const override { return STATUSCLASSNAMEW; }
    DWORD style() override;
    void apply(int) override;
    void snapshot(int) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    bool reparent(HWND) override { return true; }
    void render();
    bool valid(int i) const { return static_cast<size_t>(i) < parts.size(); }
    RECT rect(int i) const;
};
struct Toolbar : Unit {
    enum Property { Background, Position, Flat, Divider, List, Wrap, Indent, Font, Images, Hot, Disabled, Buttons };
    std::vector<Button> buttons;
    HIMAGELIST images[3]{};
    std::wstring tip;
    Toolbar();
    ~Toolbar();
    LPCWSTR window_class() const override { return TOOLBARCLASSNAMEW; }
    DWORD style() override;
    void apply(int) override;
    void snapshot(int) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    bool reparent(HWND) override;
    void render();
    void sync();
    bool valid(int i) const { return static_cast<size_t>(i) < buttons.size(); }
};
inline constexpr int part_styles[] = {0, SBT_NOBORDERS, SBT_POPOUT};
inline constexpr BYTE button_styles[] = {BTNS_BUTTON, BTNS_CHECK, BTNS_CHECKGROUP, BTNS_DROPDOWN, BTNS_SEP};
template <class T> std::vector<T> read_entries(const edk::bytes& bytes) {
    std::vector<T> entries;
    if (bytes.empty()) return entries;
    edk::archive_reader in(bytes);
    int count;
    in >> count;
    for (int i = 0; i < count; ++i) {
        T item{};
        if constexpr (std::is_same_v<T, Part>)
            in >> item.width >> item.style >> item.image;
        else
            in >> item.image >> item.state >> item.style;
        item.text = read_string(in);
        item.tip = read_string(in);
        entries.push_back(std::move(item));
    }
    std::vector<std::string*> texts;
    texts.reserve(entries.size() * 2);
    for (auto& e : entries) {
        texts.push_back(&e.text);
        texts.push_back(&e.tip);
    }
    normalize_text_batch(texts);
    return entries;
}
template <class T> edk::bytes write_entries(const std::vector<T>& entries) {
    edk::bytes bytes;
    edk::archive_writer out(bytes);
    out << static_cast<int>(entries.size());
    for (const auto& item : entries) {
        if constexpr (std::is_same_v<T, Part>)
            out << item.width << item.style << item.image;
        else
            out << item.image << item.state << item.style;
        write_string(out, item.text);
        write_string(out, item.tip);
    }
    return bytes;
}
inline void version_one(edk::archive_reader* in, edk::archive_writer* out) {
    int version = 1;
    if (in) {
        *in >> version;
        if (version < 0 || version > 1) throw edk::archive_error("未知的组件属性版本");
    } else
        *out << version;
}
} // namespace iext::units
