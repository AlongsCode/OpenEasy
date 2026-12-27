#include "bars.hpp"
#include "../components.hpp"

namespace iext::units {
namespace {

class DcState {
public:
    explicit DcState(HDC dc) : dc_(dc), saved_(dc ? SaveDC(dc) : 0) {}
    ~DcState() { if (saved_) RestoreDC(dc_, saved_); }
    DcState(const DcState&) = delete;
    DcState& operator=(const DcState&) = delete;

    explicit operator bool() const { return saved_ != 0; }

private:
    HDC dc_;
    int saved_;
};

bool clip_to(HDC dc, const RECT& rect) {
    return IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom) > NULLREGION;
}

bool transparent(HWND window) {
    return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0;
}

struct Backdrop {
    HWND label;
    HDC dc;

    RECT client_bounds(HWND window) const {
        RECT rect{};
        GetClientRect(window, &rect);
        MapWindowPoints(window, label, reinterpret_cast<POINT*>(&rect), 2);
        return rect;
    }

    void paint_client(HWND window, const RECT& bounds) const {
        const DcState viewport(dc);
        if (!viewport) return;
        OffsetViewportOrgEx(dc, bounds.left, bounds.top, nullptr);
        if (!transparent(window))
            SendMessageW(window, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
        SendMessageW(window, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
    }

    void paint_siblings(HWND parent, HWND highest) const {
        // Win32 从上到下枚举同级窗口。快照后逆序合成，绘制回调可以销毁或移动控件。
        std::vector<HWND> siblings;
        for (HWND window = highest; window; window = GetWindow(window, GW_HWNDNEXT))
            siblings.push_back(window);

        for (auto it = siblings.rbegin(); it != siblings.rend(); ++it) {
            HWND window = *it;
            if (IsWindowVisible(window) && GetAncestor(window, GA_PARENT) == parent &&
                GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId())
                paint_control(window);
        }
    }

    void paint_control(HWND window) const {
        RECT bounds{};
        if (!GetWindowRect(window, &bounds)) return;
        MapWindowPoints(nullptr, label, reinterpret_cast<POINT*>(&bounds), 2);
        const DcState clipping(dc);
        if (!clipping || !clip_to(dc, bounds)) return;
        if (HRGN shape = CreateRectRgn(0, 0, 0, 0)) {
            int result = SIMPLEREGION;
            if (GetWindowRgn(window, shape) != ERROR) {
                OffsetRgn(shape, bounds.left, bounds.top);
                result = ExtSelectClipRgn(dc, shape, RGN_AND);
            }
            DeleteObject(shape);
            if (result <= NULLREGION) return;
        }

        const RECT client = client_bounds(window);
        if (!EqualRect(&bounds, &client)) {
            const DcState viewport(dc);
            if (viewport) {
                OffsetViewportOrgEx(dc, bounds.left, bounds.top, nullptr);
                SendMessageW(window, WM_PRINT, reinterpret_cast<WPARAM>(dc), PRF_NONCLIENT);
            }
        }
        if (!clip_to(dc, client)) return;
        paint_client(window, client);
        // 下方容器里只合成落进当前裁剪区的子控件。
        paint_siblings(window, GetWindow(window, GW_CHILD));
    }

    void paint_below(HWND child) const {
        HWND parent = GetAncestor(child, GA_PARENT);
        if (!parent || parent == GetDesktopWindow()) return;
        const DcState clipping(dc);
        const RECT client = client_bounds(parent);
        if (!clipping || !clip_to(dc, client)) return;

        // 无底色的隐藏选择夹先继承上一层的底图和层叠内容。
        if (transparent(parent))
            paint_below(parent);
        paint_client(parent, client);
        paint_siblings(parent, GetWindow(child, GW_HWNDNEXT));
    }
};

} // namespace

struct Label : Unit {
    enum Property { Caption, Effect, Font, Color, Horizontal, Wrap, Vertical };
    Label() : Unit({std::string{}, 0, edk::bytes{}, 0, 0, 0, 1}) {}
    LPCWSTR window_class() const override { return WC_STATICW; }
    DWORD style() override { return SS_NOTIFY | WS_CLIPSIBLINGS; }
    DWORD ex_style() override { return WS_EX_TRANSPARENT; }
    void archive(edk::archive_reader* in, edk::archive_writer* out) override {
        version_one(in, out);
        fields(in, out, {Effect, Color, Horizontal, Vertical, Wrap, Font, Caption});
    }
    void convert(abi::pfn_cnv_t fn, intptr_t arg) override {
        convert_font(blob(Font), fn, arg);
        convert_string(str(Caption), fn, arg);
    }
    void apply(int p) override {
        if (p < 0 || p == Font) set_font(Font);
        if (p < 0 || p == Caption) SetWindowTextW(window, edk::os::to_wide(str(Caption)).c_str());
        InvalidateRect(window, nullptr, FALSE);
    }

    void paint_text(HDC dc, RECT r) {
        int saved = SaveDC(dc);
        if (!saved) return;
        SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        UINT align = DT_NOCLIP | (num(Horizontal) == 1 ? DT_CENTER : num(Horizontal) == 2 ? DT_RIGHT : DT_LEFT);
        align |= num(Wrap) ? DT_WORDBREAK
                           : DT_SINGLELINE | (num(Vertical) == 1   ? DT_VCENTER
                                              : num(Vertical) == 2 ? DT_BOTTOM
                                                                   : DT_TOP);
        SetBkMode(dc, TRANSPARENT);
        auto caption = edk::os::to_wide(str(Caption));
        if (num(Effect)) {
            RECT shadow = r;
            int d = num(Effect) == 3 ? 2 : 1;
            if (num(Effect) == 2)
                OffsetRect(&r, 1, 1);
            else
                OffsetRect(&shadow, d, d);
            SetTextColor(dc, num(Effect) == 3 ? RGB(0, 0, 0) : RGB(255, 255, 255));
            DrawTextW(dc, caption.c_str(), -1, &shadow, align);
        }
        SetTextColor(dc, num(Color));
        DrawTextW(dc, caption.c_str(), -1, &r, align);
        RestoreDC(dc, saved);
    }

    void paint(HDC dc, const RECT& rect, const RECT& dirty) {
        std::unique_ptr<std::remove_pointer_t<HDC>, decltype(&DeleteDC)>
            buffer(CreateCompatibleDC(dc), DeleteDC);
        std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)>
            bitmap(buffer ? CreateCompatibleBitmap(dc, rect.right, rect.bottom) : nullptr, DeleteObject);
        const DcState selection(buffer.get());
        const bool buffered = bitmap && selection && SelectObject(buffer.get(), bitmap.get());
        const HDC surface = buffered ? buffer.get() : dc;
        if (buffered && !clip_to(surface, dirty)) return;

        FillRect(surface, &rect, GetSysColorBrush(COLOR_BTNFACE));
        Backdrop{window, surface}.paint_below(window);
        paint_text(surface, rect);

        if (buffered)
            BitBlt(dc, dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top,
                   buffer.get(), dirty.left, dirty.top, SRCCOPY);
    }

    bool reparent(HWND) override { return true; }
    Reply message(UINT msg, WPARAM wp, LPARAM) override {
        if (msg == WM_ERASEBKGND) return TRUE;
        if (msg == WM_PRINTCLIENT) {
            // 宿主合成或打印时，传入的 DC 已由调用方准备好底图。
            RECT rect{};
            GetClientRect(window, &rect);
            paint_text(reinterpret_cast<HDC>(wp), rect);
            return 0;
        }
        if (msg == WM_PAINT) {
            struct Paint {
                HWND hwnd;
                PAINTSTRUCT info{};
                ~Paint() { EndPaint(hwnd, &info); }
            } session{window};
            auto dc = BeginPaint(window, &session.info);
            RECT rect{};
            if (dc && GetClientRect(window, &rect) && !IsRectEmpty(&rect))
                paint(dc, rect, session.info.rcPaint);
            return 0;
        }
        return {};
    }
};
} // namespace iext::units

abi::hunit_t EDK_WINAPI support_components::TransLabel::iext_TransLabel_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x, int y,
    int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    using namespace iext::units;
    return create(make<Label>, data, size, style, static_cast<HWND>(parent), id, x, y, width, height, form, unit,
                  design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_TransLabel(abi::InterfaceId id) {
    using namespace iext::units;
    return interface_for(id, &support_components::TransLabel::iext_TransLabel_CreateUnit,
                         reinterpret_cast<abi::pfn_interface_t>(&convert_for<Label>));
}
