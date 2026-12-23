#include "grid.hpp"
#include <edk/window_service.hpp>

#include <commdlg.h>
#include <numeric>

#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "comctl32.lib")

#if defined(__E_STATIC_LIB) && !defined(EASY_SUPPORT_ERT)
extern "C" {
void EDK_CDECL krnln_fnLoadPic(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnUnloadPic(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnPrtDrawPic(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnPrintStart(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnPrintEnd(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnNewPage(abi::mdata_inf*, int, abi::mdata_inf*);
}
#endif

namespace egrid {
namespace {

constexpr int page_width = 794, page_height = 1123;
constexpr int preview_previous = 1, preview_next = 2, preview_print = 3, preview_close = 4;

struct Sheet {
    Position start;
    int horizontal_offset{}, vertical_offset{};
};

struct Pages {
    Grid &grid;
    int width, height;
    int left, top, right, bottom;
    int heading;
    double scale;
    std::vector<Sheet> sheets;

    Pages(Grid &g, int width, int height) : grid(g), width(width), height(height) {
        auto margin = [](int tenth_mm, int fallback) {
            return tenth_mm > 0 ? std::clamp(MulDiv(tenth_mm, 96, 254), 0, 250) : fallback;
        };
        left = margin(grid.margins[2], 25);
        right = margin(grid.margins[3], 25);
        top = margin(grid.margins[4], 25);
        bottom = margin(grid.margins[5], 25);
        heading = grid.print_title.empty() ? 0 : std::max(25, grid.print_params[0] + margin(grid.margins[6], 12));
        const int content_width = std::max(1, width - left - right);
        const int total = std::accumulate(grid.widths.begin(), grid.widths.end(), 0);
        scale = grid.num(SizeToWidth) && total > content_width ? double(content_width) / total : 1.0;
        auto band_starts = [](std::span<const int> sizes, int fixed, int extent) {
            std::vector<int> starts{fixed};
            int fixed_extent = std::accumulate(sizes.begin(), sizes.begin() + fixed, 0);
            int end = extent - fixed_extent;
            int count = fixed;
            int used = 0;
            for (int i = fixed; i < static_cast<int>(sizes.size()); ++i) {
                if (i > count && used + sizes[i] > end) {
                    count = i;
                    starts.push_back(i);
                    used = 0;
                }
                used += sizes[i];
            }
            return starts;
        };
        const int logical_width = static_cast<int>(content_width / scale);
        const int logical_height = std::max(1, static_cast<int>((height - top - bottom - heading) / scale));
        for (int row : band_starts(grid.heights, grid.fixed_rows(), logical_height))
            for (int col : band_starts(grid.widths, grid.fixed_cols(), logical_width))
                sheets.push_back({{row, col}});
    }

    void draw(HDC dc, RECT page, size_t index) {
        const int saved = SaveDC(dc);
        SetMapMode(dc, MM_ANISOTROPIC);
        SetWindowExtEx(dc, width, height, nullptr);
        SetViewportExtEx(dc, page.right - page.left, page.bottom - page.top, nullptr);
        SetViewportOrgEx(dc, page.left, page.top, nullptr);
        RECT paper{0, 0, width, height};
        FillRect(dc, &paper, reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        SetBkMode(dc, TRANSPARENT);

        if (heading) {
            auto font = grid.default_font;
            font.lfHeight = -MulDiv(grid.print_params[0], 96, 72);
            if (!grid.print_font.empty())
                wcsncpy_s(font.lfFaceName, grid.print_font.c_str(), _TRUNCATE);
            auto heading_font = CreateFontIndirectW(&font);
            HGDIOBJ old = SelectObject(dc, heading_font ? heading_font : GetStockObject(DEFAULT_GUI_FONT));
            RECT title{left, top, width - right, top + heading};
            UINT alignment = grid.print_params[2] == 1 ? DT_LEFT : grid.print_params[2] == 3 ? DT_RIGHT : DT_CENTER;
            DrawTextW(dc, grid.print_title.data(), static_cast<int>(grid.print_title.size()), &title,
                      DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | alignment);
            SelectObject(dc, old);
            if (heading_font)
                DeleteObject(heading_font);
        }
        if (grid.num(PrintPageNo)) {
            auto page_number = std::to_wstring(index + 1);
            RECT footer{left, height - bottom, width - right, height};
            UINT alignment = grid.num(PrintPageNo) == 1 ? DT_LEFT : grid.num(PrintPageNo) == 2 ? DT_CENTER : DT_RIGHT;
            DrawTextW(dc, page_number.data(), static_cast<int>(page_number.size()), &footer,
                      DT_VCENTER | DT_SINGLELINE | alignment);
        }
        if (grid.num(PrintDate)) {
            SYSTEMTIME time{};
            GetLocalTime(&time);
            wchar_t date[80]{};
            const int length = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &time, nullptr, date, std::size(date), nullptr);
            RECT footer{left, height - bottom, width - right, height};
            UINT alignment = grid.num(PrintDate) == 1 ? DT_LEFT : grid.num(PrintDate) == 2 ? DT_CENTER : DT_RIGHT;
            if (length > 1)
                DrawTextW(dc, date, length - 1, &footer, DT_VCENTER | DT_SINGLELINE | alignment);
        }

        POINT origin{left, top + heading};
        LPtoDP(dc, &origin, 1);
        const int content_width = std::max(1, width - left - right);
        const int content_height = std::max(1, height - top - bottom - heading);
        const int window_width = std::max(1, static_cast<int>(content_width / scale)),
                  window_height = std::max(1, static_cast<int>(content_height / scale));
        SetWindowExtEx(dc, window_width, window_height, nullptr);
        SetViewportExtEx(dc, MulDiv(content_width, page.right - page.left, width),
                         MulDiv(content_height, page.bottom - page.top, height), nullptr);
        SetViewportOrgEx(dc, origin.x, origin.y, nullptr);
        const auto saved_origin = std::exchange(grid.first_visible, sheets[index].start);
        grid.paint(dc, {0, 0, window_width, window_height}, true);
        grid.first_visible = saved_origin;
        RestoreDC(dc, saved);
    }
};

Pages device_pages(Grid &grid, HDC printer) {
    int dpi_x = std::max(1, GetDeviceCaps(printer, LOGPIXELSX)), dpi_y = std::max(1, GetDeviceCaps(printer, LOGPIXELSY));
    return Pages(grid, MulDiv(GetDeviceCaps(printer, HORZRES), 96, dpi_x), MulDiv(GetDeviceCaps(printer, VERTRES), 96, dpi_y));
}

struct Preview {
    Pages pages;
    size_t index{};
};

LRESULT CALLBACK preview_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto state = static_cast<CREATESTRUCTW *>(reinterpret_cast<void *>(lp))->lpCreateParams;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        return TRUE;
    }
    auto *state = reinterpret_cast<Preview *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state)
        return DefWindowProcW(window, msg, wp, lp);
    if (msg == WM_CREATE) {
        const std::pair<int, LPCWSTR> buttons[] = {{preview_previous, L"上一页"}, {preview_next, L"下一页"},
                                                 {preview_print, L"打印"}, {preview_close, L"关闭"}};
        for (const auto &[id, title] : buttons) {
            if (id == preview_print && !state->pages.grid.num(ShowPrintButton))
                continue;
            CreateWindowExW(0, L"BUTTON", title, WS_TABSTOP | WS_VISIBLE | WS_CHILD, 8 + (id - 1) * 82,
                            6, 76, 25, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                            GetModuleHandleW(nullptr), nullptr);
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        switch (LOWORD(wp)) {
        case preview_previous: if (state->index) --state->index; break;
        case preview_next: if (state->index + 1 < state->pages.sheets.size()) ++state->index; break;
        case preview_print: state->pages.grid.print(false); break;
        case preview_close: DestroyWindow(window); return 0;
        }
        InvalidateRect(window, nullptr, TRUE);
        return 0;
    }
    if (msg == WM_SIZE) {
        InvalidateRect(window, nullptr, TRUE);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        RECT client{};
        GetClientRect(window, &client);
        FillRect(dc, &client, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
        const int height = std::max(1L, client.bottom - 49);
        const int width = std::max(1, std::min<int>(client.right - 24, MulDiv(height, page_width, page_height)));
        const int x = (client.right - width) / 2;
        const int displayed_height = std::max(1, MulDiv(width, page_height, page_width));
        RECT paper{x, 38, x + width, 38 + displayed_height};
        state->pages.draw(dc, paper, state->index);
        FrameRect(dc, &paper, reinterpret_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)));
        EndPaint(window, &ps);
        return 0;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

void show_preview(Grid &grid) {
    constexpr wchar_t class_name[] = L"EDKAdvancedGridPrintPreview";
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{.lpfnWndProc = &preview_proc, .hInstance = instance,
                 .hCursor = LoadCursorW(nullptr, IDC_ARROW), .lpszClassName = class_name};
    RegisterClassW(&wc);
    Preview preview{Pages(grid, page_width, page_height)};
    HWND owner = GetAncestor(grid.window, GA_ROOT);
    auto window = CreateWindowExW(WS_EX_TOOLWINDOW, class_name, L"高级表格打印预览", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 690, 860, owner, nullptr, instance, &preview);
    if (!window)
        return;
    ShowWindow(window, SW_SHOW);
    EnableWindow(owner, FALSE);
    MSG msg;
    BOOL status = TRUE;
    while (IsWindow(window) && (status = GetMessageW(&msg, nullptr, 0, 0)) > 0)
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    if (IsWindow(window))
        DestroyWindow(window);
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    if (!status)
        PostQuitMessage(static_cast<int>(msg.wParam));
}

struct LegacyPrinter {
    HDC dc{};
    POINT space{};
    int(EDK_CDECL *begin)(void*, int){};
    void(EDK_CDECL *finish)(void*){};
    void(EDK_CDECL *page)(void*){};
};
struct PrinterCommands {
    abi::pfn_execute_cmd_t load, unload, draw, start, finish, next;
};

PrinterCommands printer_commands() {
    auto address = edk::host::notify(edk::runtime::query_printer_service, 0, 0);
    if (auto service = edk::runtime::printer_service(address))
        return {service->load, service->unload, service->draw, service->start, service->finish, service->next};
#if defined(EASY_SUPPORT_ERT)
    return {};
#elif defined(__E_STATIC_LIB)
    return {&krnln_fnLoadPic, &krnln_fnUnloadPic, &krnln_fnPrtDrawPic, &krnln_fnPrintStart, &krnln_fnPrintEnd, &krnln_fnNewPage};
#else
    auto module = GetModuleHandleW(L"krnln.fne");
    auto get = module ? reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(module, "GetNewInf")) : nullptr;
    auto table = edk::runtime::legacy_printer_service(get ? get() : nullptr);
    return {table.load, table.unload, table.draw, table.start, table.finish, table.next};
#endif
}

void print_host(Grid &grid, abi::munit printer) {
#ifdef EASY_SUPPORT_ERT
    auto printer_type = static_cast<abi::data_type_t>(
        edk::host::notify(abi::NotifySys::NrsGetUnitDataType, printer.form_id, printer.unit_id));
    if ((printer_type & 0xffffu) != 0x21u)
        return;
#else
    constexpr abi::data_type_t printer_type = 0x00010021u;
    auto unit = edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, printer.form_id, printer.unit_id);
    auto hwnd = window_of(unit);
    if (!hwnd)
        return;
    LegacyPrinter legacy;
    constexpr UINT printer_dc_request = WM_APP + 0x99;
    if (SendMessageW(hwnd, printer_dc_request, reinterpret_cast<WPARAM>(&legacy), 0) &&
        legacy.dc && legacy.begin && legacy.finish && legacy.page) {
        auto target = reinterpret_cast<void *>(unit);
        if (!legacy.begin(target, 1))
            return;
        auto pages = device_pages(grid, legacy.dc);
        RECT page{0, 0, GetDeviceCaps(legacy.dc, HORZRES), GetDeviceCaps(legacy.dc, VERTRES)};
        for (size_t index = 0; index < pages.sheets.size(); ++index) {
            pages.draw(legacy.dc, page, index);
            legacy.page(target);
        }
        legacy.finish(target);
        return;
    }
#endif
    auto cmd = printer_commands();
    if (!cmd.load || !cmd.unload || !cmd.draw || !cmd.start || !cmd.finish || !cmd.next)
        return;

    auto pages = Pages(grid, page_width, page_height);
    BITMAPINFO image{};
    image.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    image.bmiHeader.biWidth = page_width;
    image.bmiHeader.biHeight = -page_height;
    image.bmiHeader.biPlanes = 1;
    image.bmiHeader.biBitCount = 32;
    image.bmiHeader.biSizeImage = page_width * page_height * 4;
    constexpr DWORD offset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    BITMAPFILEHEADER header{0x4d42, offset + image.bmiHeader.biSizeImage, 0, 0, offset};
    std::vector<abi::byte_t> bmp(header.bfSize);
    memcpy(bmp.data(), &header, sizeof(header));
    memcpy(bmp.data() + sizeof(header), &image, sizeof(BITMAPINFOHEADER));
    auto dc = CreateCompatibleDC(nullptr);
    void *data{};
    auto bitmap = CreateDIBSection(dc, &image, DIB_RGB_COLORS, &data, nullptr, 0);
    if (!dc || !bitmap || !data) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return;
    }
    auto old = SelectObject(dc, bitmap);
    abi::mdata_inf receiver{}, result{};
    receiver.m_unit = printer;
    receiver.m_dtDataType = printer_type;
    cmd.start(&result, 1, &receiver);
    if (result.m_bool) {
        for (size_t index = 0; index < pages.sheets.size(); ++index) {
            pages.draw(dc, {0, 0, page_width, page_height}, index);
            GdiFlush();
            memcpy(bmp.data() + offset, data, image.bmiHeader.biSizeImage);
            abi::mdata_inf input{}, picture{};
            input.m_dtDataType = abi::sdt_bin;
            input.m_pBin = edk::host::clone_bin(bmp);
            if (!input.m_pBin)
                break;
            cmd.load(&picture, 1, &input);
            edk::host::free(input.m_pBin);
            if (!picture.m_intptr)
                break;
            picture.m_dtDataType = abi::sdt_int_ptr;
            abi::mdata_inf args[]{receiver, picture, {}, {}, {}, {}};
            for (int i = 2; i < std::size(args); ++i)
                args[i].m_dtDataType = abi::sdt_int;
            args[4].m_int = 2100;
            args[5].m_int = 2970;
            cmd.draw(&result, std::size(args), args);
            cmd.unload(&result, 1, &picture);
            if (index + 1 < pages.sheets.size()) {
                cmd.next(&result, 1, &receiver);
                if (!result.m_bool)
                    break;
            }
        }
        cmd.finish(&result, 1, &receiver);
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

} // namespace

void Grid::print(bool preview, abi::munit printer) {
    if (printer.unit_id) {
        print_host(*this, printer);
        return;
    }
    if (preview) {
        show_preview(*this);
        return;
    }
    PRINTDLGW dialog{sizeof(dialog)};
    dialog.hwndOwner = GetAncestor(window, GA_ROOT);
    dialog.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | (num(IsShowDialog) ? 0 : PD_RETURNDEFAULT);
    const BOOL selected = PrintDlgW(&dialog);
    if (dialog.hDevMode)
        GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames)
        GlobalFree(dialog.hDevNames);
    std::unique_ptr<HDC__, decltype(&DeleteDC)> dc(dialog.hDC, DeleteDC);
    if (!selected || !dc)
        return;
    auto pages = device_pages(*this, dc.get());
    const DOCINFOW document{sizeof(DOCINFOW), L"高级表格"};
    if (StartDocW(dc.get(), &document) <= 0)
        return;
    RECT rect{0, 0, GetDeviceCaps(dc.get(), HORZRES), GetDeviceCaps(dc.get(), VERTRES)};
    for (size_t index = 0; index < pages.sheets.size(); ++index) {
        if (StartPage(dc.get()) <= 0) {
            AbortDoc(dc.get());
            return;
        }
        pages.draw(dc.get(), rect, index);
        if (EndPage(dc.get()) <= 0) {
            AbortDoc(dc.get());
            return;
        }
    }
    EndDoc(dc.get());
}

} // namespace egrid
