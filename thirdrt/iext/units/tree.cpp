#include "tree.hpp"
#include "../components.hpp"
#include <windowsx.h>

namespace iext::units {
namespace {
constexpr unsigned bold = 1, expanded = 2;
std::vector<Node> read_nodes(const edk::bytes& bytes) {
    std::vector<Node> nodes;
    edk::archive_reader in(bytes);
    while (in.remaining()) {
        Node n;
        n.text = read_string(in);
        in >> n.image >> n.selected >> n.data >> n.flags >> n.level;
        nodes.push_back(std::move(n));
    }
    std::vector<std::string*> texts;
    texts.reserve(nodes.size());
    for (auto& n : nodes) texts.push_back(&n.text);
    normalize_text_batch(texts);
    return nodes;
}
void write_node(edk::archive_writer& out, const Node& n) {
    write_string(out, n.text);
    out << n.image << n.selected << n.data << n.flags << n.level;
}
} // namespace
Tree::Tree()
    : Unit({1, 0, 0xffffff, 1, 1, 0, 0, 0, 0, -1, edk::bytes{}, edk::bytes{}, edk::bytes{}, std::string{}, 0,
            edk::bytes{}, 2}) {}
Tree::~Tree() {
    if (images) ImageList_Destroy(images);
    if (states) ImageList_Destroy(states);
}
DWORD Tree::style() {
    return (num(Buttons) ? TVS_HASBUTTONS : 0) | (num(Lines) ? TVS_HASLINES : 0) |
           (num(RootLines) ? TVS_LINESATROOT : 0) | (num(Editable) ? TVS_EDITLABELS : 0) |
           (num(ShowSelected) ? TVS_SHOWSELALWAYS : 0);
}
void Tree::archive(edk::archive_reader* in, edk::archive_writer* out) {
    int version = 0, extension = 1;
    if (in) {
        *in >> version;
        if (version < 0 || version > 1) throw edk::archive_error("未知的树型框属性版本");
    } else
        *out << version;
    fields(in, out,
           {Border, TextColor, Background, Buttons, Lines, RootLines, Editable, ShowSelected, Current, Height, Font,
            Images, Items});
    if (version == 0) {
        if (in)
            *in >> extension;
        else
            *out << extension;
        if (extension) fields(in, out, {Checks, StateCount, StateImages});
    }
}
HTREEITEM Tree::next(HTREEITEM h, HTREEITEM boundary) const {
    if (auto child = TreeView_GetChild(window, h)) return child;
    while (h && h != boundary) {
        if (auto sibling = TreeView_GetNextSibling(window, h)) return sibling;
        h = TreeView_GetParent(window, h);
    }
    return nullptr;
}
HTREEITEM Tree::at(int i) const {
    if (i < 0) return nullptr;
    auto h = TreeView_GetRoot(window);
    while (h && i-- > 0)
        h = next(h);
    return h;
}
int Tree::index(HTREEITEM target) const {
    if (!target) return -1;
    int i = 0;
    for (auto h = TreeView_GetRoot(window); h; h = next(h), ++i)
        if (h == target) return i;
    return -1;
}
int Tree::depth(HTREEITEM h) const {
    int level = 0;
    for (; h; h = TreeView_GetParent(window, h))
        ++level;
    return level;
}
TVITEMW Tree::get(HTREEITEM h, UINT mask) const {
    TVITEMW t{};
    t.hItem = h;
    t.mask = mask;
    t.stateMask = ~0u;
    if (h) TreeView_GetItem(window, &t);
    return t;
}
std::string Tree::caption(HTREEITEM h) const {
    if (!h) return {};
    for (int size = 128;; size *= 2) {
        std::wstring text(size, L'\0');
        TVITEMW t{};
        t.mask = TVIF_TEXT;
        t.hItem = h;
        t.pszText = text.data();
        t.cchTextMax = size;
        if (!TreeView_GetItem(window, &t)) return {};
        text.resize(wcslen(text.c_str()));
        if (text.size() + 1 < static_cast<size_t>(size) || size > INT_MAX / 2) return edk::os::from_wide(text);
    }
}
HTREEITEM Tree::add(HTREEITEM parent, const Node& n) {
    auto text = edk::os::to_wide(n.text);
    TVINSERTSTRUCTW ins{};
    ins.hParent = parent;
    ins.hInsertAfter = TVI_LAST;
    auto& t = ins.item;
    t.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_STATE;
    t.pszText = text.data();
    t.iImage = n.image;
    t.iSelectedImage = n.selected;
    t.lParam = n.data;
    t.stateMask = TVIS_STATEIMAGEMASK | TVIS_BOLD;
    auto state = (n.flags >> 16) & TVIS_STATEIMAGEMASK;
    t.state = (n.flags & bold ? TVIS_BOLD : 0) | (num(Checks) && !state ? INDEXTOSTATEIMAGEMASK(1) : state);
    return TreeView_InsertItem(window, &ins);
}
void Tree::snapshot(int p) {
    if (p < 0 || p == Current) num(Current) = index(TreeView_GetSelection(window));
    if (p >= 0 && p != Items) return;
    edk::bytes data;
    edk::archive_writer out(data);
    for (auto h = TreeView_GetRoot(window); h; h = next(h)) {
        const auto t = get(h, TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_STATE);
        uint32_t f = ((t.state & TVIS_STATEIMAGEMASK) << 16) | (t.state & TVIS_BOLD ? bold : 0) |
                     (t.state & TVIS_EXPANDED ? expanded : 0);
        write_node(out, {caption(h), t.iImage, t.iSelectedImage, int(t.lParam), f, depth(h)});
    }
    blob(Items) = std::move(data);
}
void Tree::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    auto nodes = read_nodes(blob(Items));
    edk::bytes data;
    edk::archive_writer out(data);
    for (auto& n : nodes) {
        convert_string(n.text, fn, arg);
        write_node(out, n);
    }
    blob(Items) = std::move(data);
}
int Tree::check(HTREEITEM h) const {
    return h ? int((get(h, TVIF_STATE).state & TVIS_STATEIMAGEMASK) >> 12) - 1 : -1;
}
void Tree::set_check(int index, int value, bool children) {
    if (value < 0 || value > 14) return;
    auto root = at(index);
    auto h = (index == -1 && children) ? TreeView_GetRoot(window) : root;
    while (h) {
        TVITEMW t{};
        t.hItem = h;
        t.mask = TVIF_STATE;
        t.stateMask = TVIS_STATEIMAGEMASK;
        t.state = INDEXTOSTATEIMAGEMASK(value + 1);
        set(t);
        h = children ? next(h, root) : nullptr;
    }
}
void Tree::update_states() {
    HIMAGELIST result{};
    if (num(Checks)) {
        auto custom = load_images(blob(StateImages));
        int w = 13, h = 13;
        if (custom) ImageList_GetIconSize(custom, &w, &h);
        result = ImageList_Create(w, h, ILC_COLOR32 | ILC_MASK, 4, 1);
        HDC screen = GetDC(window), dc = CreateCompatibleDC(screen);
        auto bmp = CreateCompatibleBitmap(screen, w, h);
        auto old = SelectObject(dc, bmp);
        RECT r{0, 0, w, h};
        auto clear = [&] { FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH))); };
        clear();
        ImageList_AddMasked(result, bmp, RGB(255, 255, 255));
        if (custom) {
            for (int i = 0; i < ImageList_GetImageCount(custom) && i < 15; ++i) {
                auto icon = ImageList_GetIcon(custom, i, ILD_TRANSPARENT);
                if (icon) {
                    ImageList_AddIcon(result, icon);
                    DestroyIcon(icon);
                }
            }
            ImageList_Destroy(custom);
        } else
            for (int i = 0; i < 3; ++i) {
                clear();
                DrawFrameControl(dc, &r, DFC_BUTTON,
                                 i == 0   ? DFCS_BUTTONCHECK
                                 : i == 1 ? DFCS_BUTTONCHECK | DFCS_CHECKED
                                          : DFCS_BUTTON3STATE | DFCS_CHECKED);
                ImageList_AddMasked(result, bmp, RGB(255, 255, 255));
            }
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
        ReleaseDC(window, screen);
    }
    TreeView_SetImageList(window, result, TVSIL_STATE);
    if (auto old = std::exchange(states, result)) ImageList_Destroy(old);
}
void Tree::apply(int p) {
    if (p < 0) TreeView_SetUnicodeFormat(window, TRUE);
    if (p < 0 || p == Border) set_border(window, num(Border));
    if (p < 0 || p == Font) set_font(Font);
    if (p < 0 || p == Height) TreeView_SetItemHeight(window, num(Height));
    if (p < 0 || p == TextColor) TreeView_SetTextColor(window, num(TextColor));
    if (p < 0 || p == Background) TreeView_SetBkColor(window, num(Background));
    if (p >= Buttons && p <= ShowSelected)
        restyle(TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_EDITLABELS | TVS_SHOWSELALWAYS);
    if (p < 0 || p == Images) {
        auto list = load_images(blob(Images));
        TreeView_SetImageList(window, list, TVSIL_NORMAL);
        if (auto old = std::exchange(images, list)) ImageList_Destroy(old);
    }
    if (p < 0 || p == Checks || p == StateImages) {
        update_states();
        if (p == Checks && num(Checks))
            for (auto h = TreeView_GetRoot(window); h; h = next(h)) {
                if (check(h) < 0) TreeView_SetItemState(window, h, INDEXTOSTATEIMAGEMASK(1), TVIS_STATEIMAGEMASK);
            }
    }
    if (p < 0 || p == Items) {
        auto nodes = read_nodes(blob(Items));
        TreeView_DeleteAllItems(window);
        std::vector<HTREEITEM> path, open;
        for (const auto& n : nodes) {
            const auto parents = std::clamp(n.level, 1, int(path.size()) + 1) - 1;
            path.resize(parents);
            auto h = add(path.empty() ? TVI_ROOT : path.back(), n);
            path.push_back(h);
            if (n.flags & expanded) open.push_back(h);
        }
        for (auto h : open)
            TreeView_Expand(window, h, TVE_EXPAND);
    }
    if (p < 0 || p == Current || p == Items) TreeView_SelectItem(window, at(num(Current)));
}
Reply Tree::message(UINT msg, WPARAM wp, LPARAM lp) {
    HTREEITEM h{};
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
        TVHITTESTINFO hit{};
        hit.pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        h = TreeView_HitTest(window, &hit);
        if (msg == WM_RBUTTONDOWN && h && (hit.flags & TVHT_ONITEM)) {
            TreeView_SelectItem(window, h);
            if (IsWindow(window)) fire(6);
            return 0;
        }
        if (!(hit.flags & TVHT_ONITEMSTATEICON)) return {};
    } else if (msg == WM_KEYDOWN && wp == VK_SPACE)
        h = TreeView_GetSelection(window);
    else
        return {};
    if (h && num(Checks)) {
        int i = index(h), state = (check(h) + 1) % std::clamp(num(StateCount), 1, 15);
        set_check(i, state, false);
        TreeView_SelectItem(window, h);
        if (IsWindow(window)) fire(7, {i, state});
        return 0;
    }
    return {};
}
Reply Tree::parent(UINT msg, WPARAM, LPARAM lp) {
    if (msg != WM_NOTIFY) return {};
    auto code = reinterpret_cast<NMHDR*>(lp)->code;
    if (code == NM_DBLCLK) fire(1);
    if (code == TVN_SELCHANGEDW || code == TVN_ITEMEXPANDINGW) {
        const auto& n = *reinterpret_cast<NMTREEVIEWW*>(lp);
        if (code == TVN_SELCHANGEDW)
            fire(0, {n.action == TVC_BYKEYBOARD ? 0 : n.action == TVC_BYMOUSE ? 1 : 2});
        else
            return !fire(n.action & TVE_EXPAND ? 4 : 5, {index(n.itemNew.hItem)});
    }
    if (code == TVN_BEGINLABELEDITW || code == TVN_ENDLABELEDITW) {
        const auto& t = reinterpret_cast<NMTVDISPINFOW*>(lp)->item;
        int i = index(t.hItem);
        if (code == TVN_BEGINLABELEDITW) return !fire(2, {i});
        str(EditingText) = t.pszText ? edk::os::from_wide(t.pszText) : caption(t.hItem);
        bool accept = fire(3, {i});
        str(EditingText).clear();
        return accept;
    }
    return {};
}
} // namespace iext::units

abi::hunit_t EDK_WINAPI support_components::TreeBox::iext_TreeBox_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x, int y,
    int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    using namespace iext::units;
    return create(make<Tree>, data, size, style, static_cast<HWND>(parent), id, x, y, width, height, form, unit,
                  design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_TreeBox(abi::InterfaceId id) {
    using namespace iext::units;
    return interface_for(id, &support_components::TreeBox::iext_TreeBox_CreateUnit,
                         reinterpret_cast<abi::pfn_interface_t>(&convert_for<Tree>));
}
