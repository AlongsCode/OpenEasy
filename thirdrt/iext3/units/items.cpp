#include "controls.hpp"
namespace iext3 {
namespace {
struct Stream {
    edk::archive_reader *in;
    edk::archive_writer *out;
    void field(int &value) {
        if (in)
            *in >> value;
        else
            *out << value;
    }
    void field(std::string &text) {
        if (in) {
            edk::bytes s;
            *in >> s;
            text.assign(s.empty() ? "" : reinterpret_cast<const char *>(s.data()), s.size());
        } else
            *out << edk::bytes_view(reinterpret_cast<const abi::byte_t *>(text.data()), text.size());
    }
    template <class T, size_t N> void field(std::array<T, N> &group) {
        for (auto &v : group)
            field(v);
    }
    template <class T> void resize(std::vector<T> &v, int count, size_t minimum) {
        if (count < 0 || (in && size_t(count) > in->remaining() / minimum))
            throw edk::archive_error("Invalid legacy item count");
        if (in)
            v.resize(count);
    }
    template <class T> void list(std::vector<T> &v, size_t minimum) {
        int count = int(v.size());
        field(count);
        resize(v, count, minimum);
    }
};
void transfer(Stream s, Outlook &bar) {
    int n = bar.inner_marker < 0 ? bar.inner_marker : int(bar.folders.size());
    s.field(n);
    bar.inner_marker = n;
    bool tagged = n < 0;
    if (tagged)
        s.list(bar.folders, 12);
    else
        s.resize(bar.folders, n, 12);
    const bool images = tagged || (bar.version != 0xffffff && bar.version >= 3),
               tips = tagged || (bar.version != 0xffffff && bar.version >= 6);
    for (auto &f : bar.folders) {
        s.field(f.text);
        s.field(f.data);
        if (images) {
            s.field(f.icon);
            s.field(f.background);
            s.field(f.reserved);
        }
        if (tips)
            s.field(f.tip);
        s.list(f.items, 12);
        for (auto &i : f.items) {
            s.field(i.text);
            s.field(i.icon);
            s.field(i.data);
            if (tips)
                s.field(i.tip);
        }
    }
}
void transfer(Stream s, Tabs &tabs) {
    s.field(tabs.page_format);
    if (tabs.page_format < 1 || tabs.page_format > 3)
        throw edk::archive_error("Unknown page record version");
    s.list(tabs.pages, 88);
    for (auto &p : tabs.pages) {
        s.field(p.text);
        s.field(p.icons);
        s.field(p.data);
        s.field(p.images);
        s.field(p.colors);
        s.field(p.visible);
        s.field(p.enabled);
        for (int &v : p.reserved)
            s.field(v);
        if (tabs.page_format >= 2)
            s.field(p.tip);
        if (tabs.page_format >= 3)
            s.field(p.page_id);
        s.list(p.old_children, 16);
        for (auto &child : p.old_children)
            s.field(child);
    }
}
template <class T> void read_items(T &unit) {
    auto &b = unit.blob(T::Items);
    if (b.empty())
        return;
    edk::archive_reader in(b);
    transfer({&in, nullptr}, unit);
    if (in.remaining())
        throw edk::archive_error("Trailing item data");
}
template <class T> void write_items(T &unit) {
    edk::bytes b;
    edk::archive_writer out(b);
    transfer({nullptr, &out}, unit);
    unit.blob(T::Items) = std::move(b);
}
} // namespace
void Outlook::unpack() {
    folders.clear();
    read_items(*this);
}
void Tabs::unpack() {
    pages.clear();
    read_items(*this);
}
void Outlook::pack() {
    write_items(*this);
}
void Tabs::pack() {
    write_items(*this);
}
void Outlook::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    if (!blob(Items).empty()) {
        unpack();
        for (auto &f : folders) {
            convert_string(f.text, fn, arg);
            convert_string(f.tip, fn, arg);
            for (auto &i : f.items) {
                convert_string(i.text, fn, arg);
                convert_string(i.tip, fn, arg);
            }
        }
        pack();
    }
    convert_font(blob(FolderFont), fn, arg);
    convert_font(blob(ItemFont), fn, arg);
}
void Tabs::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    if (!blob(Items).empty()) {
        unpack();
        for (auto &p : pages) {
            convert_string(p.text, fn, arg);
            convert_string(p.tip, fn, arg);
        }
        pack();
    }
    convert_font(blob(Font), fn, arg);
}
} // namespace iext3