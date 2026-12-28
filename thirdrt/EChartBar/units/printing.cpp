#include "chart.hpp"
#include <edk/window_service.hpp>

#if defined(__E_STATIC_LIB) && !defined(EASY_SUPPORT_ERT)
extern "C" {
void EDK_CDECL krnln_fnLoadPic(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnUnloadPic(abi::mdata_inf*, int, abi::mdata_inf*);
void EDK_CDECL krnln_fnPrtDrawPic(abi::mdata_inf*, int, abi::mdata_inf*);
}
#endif

namespace EChartBar {
namespace {

// 原版打印机组件返回绘图环境和开始、结束页面的回调。
struct PrintContext {
    HDC dc;
    WPARAM horizontal_units;
    WPARAM vertical_units;
    int(EDK_CDECL* begin)(void*, int);
    void(EDK_CDECL* end)(void*);
    WPARAM reserved;
};
constexpr UINT get_print_context = WM_APP + 0x99;

struct PrinterCommands {
    abi::pfn_execute_cmd_t load;
    abi::pfn_execute_cmd_t unload;
    abi::pfn_execute_cmd_t draw;
};

PrinterCommands printer_commands() {
    auto address = edk::host::notify(edk::runtime::query_printer_service, 0, 0);
    if (auto service = edk::runtime::printer_service(address))
        return {service->load, service->unload, service->draw};
#if defined(EASY_SUPPORT_ERT)
    return {};
#elif defined(__E_STATIC_LIB)
    return {&krnln_fnLoadPic, &krnln_fnUnloadPic, &krnln_fnPrtDrawPic};
#else
    auto module = GetModuleHandleW(L"krnln.fne");
    auto get = module ? reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(module, "GetNewInf")) : nullptr;
    auto table = edk::runtime::legacy_printer_service(get ? get() : nullptr);
    return {table.load, table.unload, table.draw};
#endif
}

abi::mdata_inf integer_arg(int value) {
    abi::mdata_inf data{};
    data.m_dtDataType = abi::sdt_int;
    data.m_int = value;
    return data;
}

void print_image(Chart& chart, abi::munit printer, RECT rect, int x, int y, int width, int height) {
#ifdef EASY_SUPPORT_ERT
    auto printer_type = static_cast<abi::data_type_t>(
        edk::host::notify(abi::NotifySys::NrsGetUnitDataType, printer.form_id, printer.unit_id));
    if ((printer_type & 0xffffu) != 0x21u)
        return;
#else
    constexpr abi::data_type_t printer_type = 0x00010021u;
#endif
    auto [load, unload, draw] = printer_commands();
    if (!load || !unload || !draw || rect.right <= 0 || rect.bottom <= 0)
        return;

    // 用图表窗口的尺寸生成 BMP。打印机命令负责设置页边距和绘画单位。
    BITMAPINFO info{};
    auto& image = info.bmiHeader;
    image.biSize = sizeof(image);
    image.biWidth = rect.right;
    image.biHeight = -rect.bottom;
    image.biPlanes = 1;
    image.biBitCount = 32;
    image.biCompression = BI_RGB;
    const uint64_t image_size = uint64_t(rect.right) * rect.bottom * sizeof(RGBQUAD);
    constexpr DWORD header_size = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    if (image_size > INT_MAX - header_size)
        return;
    image.biSizeImage = static_cast<DWORD>(image_size);

    std::unique_ptr<HDC__, decltype(&DeleteDC)> dc(CreateCompatibleDC(nullptr), DeleteDC);
    if (!dc)
        return;
    void* pixels{};
    std::unique_ptr<HBITMAP__, decltype(&DeleteObject)> bitmap(
        CreateDIBSection(dc.get(), &info, DIB_RGB_COLORS, &pixels, nullptr, 0), DeleteObject);
    if (!bitmap)
        return;
    struct Selection {
        HDC dc;
        HGDIOBJ old;
        ~Selection() { SelectObject(dc, old); }
    } selected{dc.get(), SelectObject(dc.get(), bitmap.get())};
    if (!selected.old)
        return;
    std::memset(pixels, 0xFF, static_cast<size_t>(image.biSizeImage));
    chart.render(dc.get(), rect, false, true);
    GdiFlush();

    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42; // BMP 文件签名。
    file.bfSize = header_size + image.biSizeImage;
    file.bfOffBits = header_size;
    std::vector<abi::byte_t> bmp(file.bfSize);
    std::memcpy(bmp.data(), &file, sizeof(file));
    std::memcpy(bmp.data() + sizeof(file), &image, sizeof(image));
    std::memcpy(bmp.data() + header_size, pixels, image.biSizeImage);
    std::unique_ptr<abi::byte_t, decltype(&edk::host::free)> binary(edk::host::clone_bin(bmp),
                                                                    edk::host::free);
    if (!binary)
        return;

    abi::mdata_inf picture{}, input{};
    input.m_dtDataType = abi::sdt_bin;
    input.m_pBin = binary.get();
    load(&picture, 1, &input);
    if (!picture.m_intptr)
        return;
    picture.m_dtDataType = abi::sdt_int_ptr;

    abi::mdata_inf receiver{};
    receiver.m_dtDataType = printer_type;
    receiver.m_unit = printer;
    abi::mdata_inf ignored{};
    abi::mdata_inf args[]{receiver,
                          picture,
                          integer_arg(x),
                          integer_arg(y),
                          width < 0 ? abi::mdata_inf{} : integer_arg(width),
                          height < 0 ? abi::mdata_inf{} : integer_arg(height)};
    draw(&ignored, static_cast<int>(std::size(args)), args);
    unload(&ignored, 1, &picture);
}

} // namespace

void Chart::print(abi::munit printer, int x, int y, int width, int height) {
    RECT rect{};
    GetClientRect(window, &rect);
#ifdef EASY_SUPPORT_ERT
    print_image(*this, printer, rect, x, y, width, height);
#else
    auto unit = edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, printer.form_id, printer.unit_id);
    auto hwnd = window_of(unit);
    if (!hwnd)
        return;

    PrintContext context{};
    if (!SendMessageW(hwnd, get_print_context, reinterpret_cast<WPARAM>(&context), 0) || !context.dc ||
        !context.begin || !context.end) {
        print_image(*this, printer, rect, x, y, width, height);
        return;
    }

    auto printer_object = reinterpret_cast<void*>(unit);
    if (!context.begin(printer_object, 1))
        return;
    struct Page {
        void* printer;
        PrintContext context;
        int saved;
        ~Page() {
            if (saved)
                RestoreDC(context.dc, saved);
            context.end(printer);
        }
    } page{printer_object, context, SaveDC(context.dc)};
    if (!page.saved)
        return;

    const auto scale_x = static_cast<int>(context.horizontal_units);
    const auto scale_y = static_cast<int>(context.vertical_units);
    POINT origin{x, y};
    SIZE extent{width < 0 ? rect.right : width, height < 0 ? rect.bottom : height};
    if (scale_x > 0 && scale_y > 0) {
        if (width < 0)
            extent.cx = MulDiv(extent.cx, scale_x, 96);
        if (height < 0)
            extent.cy = MulDiv(extent.cy, scale_y, 96);
    }
    POINT limit{origin.x + extent.cx, origin.y + extent.cy};
    LPtoDP(context.dc, &origin, 1);
    LPtoDP(context.dc, &limit, 1);
    SetMapMode(context.dc, MM_TEXT);
    SetViewportOrgEx(context.dc, 0, 0, nullptr);
    SetWindowOrgEx(context.dc, 0, 0, nullptr);
    render(context.dc,
           {std::min(origin.x, limit.x), std::min(origin.y, limit.y), std::max(origin.x, limit.x),
            std::max(origin.y, limit.y)},
           false, true);
#endif
}

} // namespace EChartBar
