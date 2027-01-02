#include "../components.hpp"
#include "../list_view/properties.hpp"

#include <dwmapi.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <numeric>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern "C" abi::notify_ret_t EDK_WINAPI iext_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {
enum UnitType { Form = 0, PictureBox = 5, Tab = 20, ListView = 3, TransparentLabel = 4 };
constexpr RECT label_bounds{32, 48, 272, 80};

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

abi::pfn_notify_lib_t notify_core;

abi::notify_ret_t EDK_WINAPI host(abi::NotifySys msg, abi::notify_param_t a, abi::notify_param_t b) {
    switch (msg) {
    case abi::NotifySys::NasCreateCwndObjectFromHwnd:
    case abi::NotifySys::NasGetHwndOfCwndObject:
        return notify_core(static_cast<abi::NotifyLib>(msg), a, b);
    case abi::NotifySys::NrsMalloc:
        return reinterpret_cast<UINT_PTR>(std::malloc(a));
    case abi::NotifySys::NrsMfree:
        std::free(reinterpret_cast<void*>(a));
        return 1;
    case abi::NotifySys::NrsRuntimeErr:
        check(false, reinterpret_cast<const char*>(a));
        break;
    default:
        break;
    }
    return 0;
}

abi::lib_info& open_info(const wchar_t* path) {
    auto module = LoadLibraryW(path);
    check(module != nullptr, "LoadLibraryW");
    auto inf = reinterpret_cast<abi::lib_info* (EDK_WINAPI*)()>(GetProcAddress(module, "GetNewInf"));
    check(inf != nullptr, "GetNewInf");
    auto info = inf();
    check(info != nullptr, "library metadata");
    return *info;
}

struct Unit {
    abi::hunit_t id;
    HWND hwnd;
    abi::pfn_notify_property_changed_t change;
    void property(int index, abi::unit_property_value value) const {
        change(id, index, &value, nullptr);
    }
    void title(const char* text) const {
        abi::unit_property_value v{};
        v.m_szText = const_cast<char*>(text);
        property(0, v);
    }
};

Unit create(abi::lib_info& library, int typeIndex, HWND parent, RECT rect,
            unsigned id, edk::bytes_view data = {}) {
    const auto type = &library.m_pDataType[typeIndex];
    const auto create_unit = abi::GetInterface<abi::pfn_create_unit_t>(type, abi::InterfaceId::CreateUnit);
    const auto change = abi::GetInterface<abi::pfn_notify_property_changed_t>(type, abi::InterfaceId::NotifyPropertyChanged);
    check(create_unit != nullptr && change != nullptr, "EDK unit interfaces");
    auto unit = create_unit(const_cast<abi::byte_t*>(data.data()), static_cast<int>(data.size()),
        parent ? WS_VISIBLE : 0, parent, id, nullptr, rect.left, rect.top,
        rect.right - rect.left, rect.bottom - rect.top, 11, id, nullptr, FALSE);
    check(unit != 0, type->m_szEgName);
    auto hwnd = reinterpret_cast<HWND>(notify_core(abi::NotifyLib::NasGetHwndOfCwndObject, unit, 0));
    check(IsWindowUnicode(hwnd) != FALSE, "Unicode HWND from HUNIT");
    return {unit, hwnd, change};
}

std::vector<abi::byte_t> bitmap_fixture(abi::byte_t blue = 150) {
    constexpr int tile = 8;
    constexpr int stride = tile * 3;
    constexpr auto offset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    std::vector<abi::byte_t> bytes(offset + stride * tile);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4d42;
    file.bfSize = static_cast<DWORD>(bytes.size());
    file.bfOffBits = offset;
    BITMAPINFOHEADER image{};
    image.biSize = sizeof(image);
    image.biWidth = image.biHeight = tile;
    image.biPlanes = 1;
    image.biBitCount = 24;
    image.biSizeImage = stride * tile;
    memcpy(bytes.data(), &file, sizeof(file));
    memcpy(bytes.data() + sizeof(file), &image, sizeof(image));
    for (int y = 0; y < tile; ++y) {
        for (int x = 0; x < tile; ++x) {
            auto pixel = bytes.data() + offset + y * stride + 3 * x;
            pixel[0] = blue;
            pixel[1] = static_cast<abi::byte_t>(160 + 11 * y);
            pixel[2] = static_cast<abi::byte_t>(120 + 14 * x);
        }
    }
    return bytes;
}

void drain_paint() {
    for (int i = 0; i < 3; ++i) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message != WM_QUIT)
                DispatchMessageW(&msg);
        }
        GdiFlush();
        DwmFlush();
    }
}

std::vector<std::uint32_t> window_pixels(HWND origin, RECT bounds) {
    const HWND root = GetAncestor(origin, GA_ROOT);
    MapWindowPoints(origin, root, reinterpret_cast<POINT*>(&bounds), 2);
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    HDC source = GetDCEx(root, nullptr, DCX_CACHE);
    HDC dc = CreateCompatibleDC(source);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(source, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    check(source && dc && bitmap && bits, "window capture DIB");
    auto old = SelectObject(dc, bitmap);
    BOOL captured = BitBlt(dc, 0, 0, width, height, source, bounds.left, bounds.top, SRCCOPY);
    if (!captured)
        std::fprintf(stderr, "BitBlt error %lu\n", GetLastError());
    check(captured != FALSE, "window BitBlt");
    GdiFlush();
    auto first = static_cast<const std::uint32_t*>(bits);
    std::vector<std::uint32_t> pixels(first, first + width * height);
    for (auto& pixel : pixels)
        pixel &= 0xffffff;
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(root, source);
    return pixels;
}

std::size_t difference(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), std::size_t{0}, std::plus<>(), std::not_equal_to<>());
}

bool exercise_label(abi::lib_info& library, HWND parent, const char* scenario, bool bitmapExpected) {
    constexpr RECT box = label_bounds;
    drain_paint();
    auto background = window_pixels(parent, box);
    if (bitmapExpected && background[0] == background[3]) {
        POINT point{box.left, box.top};
        ClientToScreen(parent, &point);
        RECT rect{};
        GetWindowRect(parent, &rect);
        std::fprintf(stderr, "%s: bitmap sample %06x %06x %06x at %ld,%ld, window %p (expected %p) "
            "bounds=%ld,%ld,%ld,%ld visible=%d enabled=%d style=%lx ex=%lx fg=%p screen=%d,%d\n",
            scenario, background[0], background[3], background[95], point.x, point.y, WindowFromPoint(point), parent,
            rect.left, rect.top, rect.right, rect.bottom, IsWindowVisible(parent), IsWindowEnabled(parent),
            GetWindowLongW(parent, GWL_STYLE), GetWindowLongW(parent, GWL_EXSTYLE), GetForegroundWindow(),
            GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        check(false, "tiled bitmap is visible at the label position");
    }

    auto label = create(library, TransparentLabel, parent, box, 202);
    check(IsWindowVisible(label.hwnd) != FALSE, "label is visible in its parent's hierarchy");
    drain_paint();
    const auto initial = window_pixels(parent, box);

    label.title("I");
    drain_paint();
    const auto short_title = window_pixels(parent, box);
    label.title("MMMMMMMMMMMMMMMMMMMMMMMM");
    drain_paint();
    const auto long_title = window_pixels(parent, box);
    check(difference(long_title, short_title) > 100, "long title was painted before the change");

    label.title("I");
    drain_paint();
    auto shorter = window_pixels(parent, box);
    label.title("");
    drain_paint();
    auto cleared = window_pixels(parent, box);
    const auto initial_error = difference(background, initial);
    const auto stale = difference(short_title, shorter);
    const auto background_error = difference(background, cleared);
    std::printf("%s: initial_diff=%zu shorter_diff=%zu cleared_diff=%zu\n",
        scenario, initial_error, stale, background_error);
    check(notify_core(abi::NotifyLib::NasDeleteCwndObject, label.id, 0) != 0, "destroy label");
    drain_paint();
    return initial_error == 0 && stale == 0 && background_error == 0;
}

struct PaintCount {
    int paint{};
    int snapshot{};
};

LRESULT CALLBACK count_paint(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto& count = *reinterpret_cast<PaintCount*>(data);
    if (msg == WM_PAINT) ++count.paint;
    if (msg == WM_PRINTCLIENT) ++count.snapshot;
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool exercise_sibling_pictures(abi::lib_info& library, abi::lib_info& core, HWND form) {
    check(std::string_view(core.m_pDataType[PictureBox].m_szEgName) == "PicBox", "core picture box metadata");
    constexpr int picture_data = 2, picture_mode = 3, stretch = 1;
    const auto make_picture = [&](RECT bounds, unsigned id, abi::byte_t blue) {
        auto picture = create(core, PictureBox, form, bounds, id);
        auto bitmap = bitmap_fixture(blue);
        abi::unit_property_value value{};
        value.m_int = stretch;
        picture.property(picture_mode, value);
        value.m_data = {bitmap.data(), static_cast<int>(bitmap.size())};
        picture.property(picture_data, value);
        return picture;
    };
    const auto back = make_picture({45, 32, 182, 91}, 210, 42);
    const auto middle = make_picture({122, 38, 231, 93}, 211, 74);
    const auto above = make_picture({201, 44, 246, 85}, 212, 106);
    const auto apart = make_picture({280, 48, 322, 80}, 213, 138);
    const auto hidden = make_picture({37, 42, 269, 83}, 214, 32);
    ShowWindow(hidden.hwnd, SW_HIDE);
    const auto bring_to_front = [](const Unit& unit) {
        check(SetWindowPos(unit.hwnd, HWND_TOP, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE, "set fixture Z order");
    };
    for (const auto& picture : {back, middle, above})
        bring_to_front(picture);
    HRGN shape = CreateRectRgn(0, 0, 109, 55);
    HRGN hole = CreateRectRgn(10, 4, 22, 48);
    check(shape && hole && CombineRgn(shape, shape, hole, RGN_DIFF) != ERROR, "picture region");
    DeleteObject(hole);
    check(SetWindowRgn(middle.hwnd, shape, TRUE) != 0, "apply picture region");
    RedrawWindow(form, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    drain_paint();
    const auto expected = window_pixels(form, label_bounds);
    const auto at = [&](int x, int y) {
        const int width = label_bounds.right - label_bounds.left;
        return expected[(y - label_bounds.top) * width + x - label_bounds.left] & 0xff;
    };
    const auto samples = std::array{at(70, 65), at(160, 65), at(136, 65), at(215, 65)};
    if (samples != std::array<unsigned, 4>{42, 74, 42, 106})
        std::fprintf(stderr, "fixture samples (back, middle, hole, above)=%u,%u,%u,%u\n",
            samples[0], samples[1], samples[2], samples[3]);
    check(samples == std::array<unsigned, 4>{42, 74, 42, 106}, "picture Z order and region fixture");

    const auto label = create(library, TransparentLabel, form, label_bounds, 215);
    bring_to_front(label);
    bring_to_front(above);
    drain_paint();
    label.title("Long title across the pictures");
    drain_paint();
    check(difference(expected, window_pixels(form, label_bounds)) > 100, "paint title over pictures");

    const HWND watched[] = {form, back.hwnd, middle.hwnd, above.hwnd, apart.hwnd, hidden.hwnd};
    PaintCount counts[std::size(watched)]{};
    for (std::size_t i = 0; i < std::size(watched); ++i)
        check(SetWindowSubclass(watched[i], count_paint, 215, reinterpret_cast<DWORD_PTR>(&counts[i])) != FALSE,
            "attach repaint counter");
    label.title("");
    const bool synchronous = std::any_of(std::begin(counts), std::end(counts),
        [](const PaintCount& count) { return count.paint != 0; });
    drain_paint();
    const auto error = difference(expected, window_pixels(form, label_bounds));
    const bool scoped = counts[0].snapshot > 0 && counts[1].snapshot > 0 && counts[2].snapshot > 0 &&
        counts[3].snapshot == 0 && counts[4].snapshot == 0 && counts[5].snapshot == 0;
    std::printf("sibling pictures: diff=%zu synchronous_paint=%d snapshots(parent,back,middle,above,apart,hidden)="
        "%d,%d,%d,%d,%d,%d\n", error, synchronous, counts[0].snapshot, counts[1].snapshot, counts[2].snapshot,
        counts[3].snapshot, counts[4].snapshot, counts[5].snapshot);

    for (HWND window : watched) RemoveWindowSubclass(window, count_paint, 215);
    for (const auto& unit : {label, hidden, apart, above, middle, back})
        check(notify_core(abi::NotifyLib::NasDeleteCwndObject, unit.id, 0) != 0, "destroy picture fixture");
    drain_paint();
    return error == 0 && !synchronous && scoped;
}

bool exercise_list(abi::lib_info& library, HWND form) {
    auto list = create(library, ListView, form, {16, 125, 300, 205}, 203);
    const DWORD before = ListView_GetExtendedListViewStyle(list.hwnd);
    abi::unit_property_value v{};
    v.m_bool = TRUE;
    list.property(static_cast<int>(iext::list_view::Property::Grid), v);
    const DWORD after = ListView_GetExtendedListViewStyle(list.hwnd);
    const bool owns_data = (GetWindowLongW(list.hwnd, GWL_STYLE) & LVS_OWNERDATA) != 0;
    std::printf("list: extended_style=%08lx -> %08lx double_buffer=%d owner_data=%d\n",
        before, after, (after & LVS_EX_DOUBLEBUFFER) != 0, owns_data);
    check(notify_core(abi::NotifyLib::NasDeleteCwndObject, list.id, 0) != 0, "destroy list");
    return (before & after & LVS_EX_DOUBLEBUFFER) && !owns_data;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3 || argc > 4) {
        std::fputs("Usage: paint_basic_test iext.fne krnln.fne [--observe | --static-label]\n", stderr);
        return 2;
    }
    const std::wstring_view mode = argc == 4 ? argv[3] : L"";
    const bool observe = mode == L"--observe";
    const bool static_label = mode == L"--static-label";
    if (!mode.empty() && !observe && !static_label)
        return 2;
    SetProcessDPIAware();
    auto library = open_info(argv[1]);
    auto& core = open_info(argv[2]);
    notify_core = core.m_pfnNotify;
    const auto callback = abi::NotifyPtr(&host);
    notify_core(abi::NotifyLib::SysNotifyFunction, callback, 0);
    library.m_pfnNotify(abi::NotifyLib::SysNotifyFunction, callback, 0);
    std::vector<abi::lib_data_type_info> static_types;
    if (static_label) {
        iext_ProcessNotifyLib(abi::NotifyLib::SysNotifyFunction, callback, 0);
        static_types.assign(library.m_pDataType, library.m_pDataType + library.m_nDataTypeCount);
        static_types[TransparentLabel].m_pfnGetInterface = &iext_GetInterface_TransLabel;
        library.m_pDataType = static_types.data();
    }
    std::printf("label entry: %s\n", static_label ? "static" : "FNE");
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES};
    check(InitCommonControlsEx(&controls) != FALSE, "common controls initialized");

    const auto form = create(core, Form, nullptr, {60, 65, 465, 348}, 1);
    auto bitmap = bitmap_fixture();
    abi::unit_property_value v{};
    v.m_data = {bitmap.data(), static_cast<int>(bitmap.size())};
    form.property(3, v);
    v.m_int = 1;
    form.property(4, v);
    ShowWindow(form.hwnd, SW_SHOWNOACTIVATE);
    check(SetWindowPos(form.hwnd, nullptr, 60, 65, 0, 0,
            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW) != FALSE, "show test window");
    RedrawWindow(form.hwnd, nullptr, nullptr, RDW_UPDATENOW | RDW_INVALIDATE | RDW_ALLCHILDREN);
    drain_paint();
    const bool bitmap_ok = exercise_label(library, form.hwnd, "bitmap form", true);

    const auto tab = create(core, Tab, form.hwnd, {22, 20, 354, 119}, 8);
    auto tab_style = GetWindowLongPtrW(tab.hwnd, GWL_STYLE);
    const bool tab_ok = exercise_label(library, tab.hwnd, "native tab", false);
    SetWindowLongPtrW(tab.hwnd, GWL_STYLE, tab_style | WS_CLIPCHILDREN);
    const bool clipped_tab_ok = exercise_label(library, tab.hwnd, "native tab (clips children)", false);
    check(notify_core(abi::NotifyLib::NasDeleteCwndObject, tab.id, 0) != 0, "destroy tab");
    RedrawWindow(form.hwnd, nullptr, nullptr, RDW_UPDATENOW | RDW_INVALIDATE | RDW_ALLCHILDREN);

    // 选择夹 v3 存档，隐藏自身且保留父窗体底图。
    edk::bytes tab_data;
    edk::archive_writer archive(tab_data);
    archive << 3 << 0 << 0 << 0 << 1 << 0 << 0 << edk::bytes_view{} << std::uint16_t{0};
    const auto hidden = create(core, Tab, form.hwnd, {22, 20, 354, 119}, 9, tab_data);
    const bool hidden_tab_ok = exercise_label(library, hidden.hwnd, "hidden tab over bitmap", true);
    check(notify_core(abi::NotifyLib::NasDeleteCwndObject, hidden.id, 0) != 0, "destroy hidden tab");

    const bool siblings_ok = exercise_sibling_pictures(library, core, form.hwnd);
    const bool list_ok = exercise_list(library, form.hwnd);
    check(notify_core(abi::NotifyLib::NasDeleteCwndObject, form.id, 0) != 0, "destroy form");

    return observe || (bitmap_ok && tab_ok && clipped_tab_ok && hidden_tab_ok && siblings_ok && list_ok) ? 0 : 1;
}
