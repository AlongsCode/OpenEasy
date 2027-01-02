// Win32 GDI 图像与 PicPreviewWnd 独立编译单元测试（与 test_edk_image.cpp 联合链接，保持跨平台 TU 头文件隔离）
#include "edk/os/win32/image.hpp"
#include "test_edk_image_common.hpp"

#include <cstdint>
#include <memory>

namespace edk_image_test {

namespace {

namespace winui = edk::os::win32;

#define CHECK(expr, msg) edk_image_test::check((expr), (msg), __LINE__)

} // namespace

void test_layer2_win32_image() {
    const auto kPng2x2Alpha = png_2x2_alpha();
    const auto kGifAnim2x2 = gif_anim_2x2();

    edk::image::ImageRGBA png;
    CHECK(edk::image::decode(kPng2x2Alpha, png), "Win32 前置 PNG 解码");

    // 预乘与铺平 DIBSection 像素校验
    HBITMAP hPremul = winui::create_hbitmap_premul(png);
    BITMAP bm{};
    if (hPremul && ::GetObjectW(hPremul, sizeof(bm), &bm) && bm.bmBits) {
        const auto* px = static_cast<const std::uint8_t*>(bm.bmBits);
        CHECK(bm.bmWidth == 2 && bm.bmHeight == 2 &&
              px[4] == 0 && px[5] == 128 && px[6] == 0 && px[7] == 128 &&
              px[8] == 0 && px[9] == 0 && px[10] == 0 && px[11] == 0, "预乘 HBITMAP BGRA 像素");
        ::DeleteObject(hPremul);
    } else {
        CHECK(false, "create_hbitmap_premul 失败");
    }

    HBITMAP hFlat = winui::create_hbitmap_flattened(png, RGB(200, 100, 50));
    if (hFlat && ::GetObjectW(hFlat, sizeof(bm), &bm) && bm.bmBits) {
        const auto* px = static_cast<const std::uint8_t*>(bm.bmBits);
        CHECK(px[8] == 50 && px[9] == 100 && px[10] == 200 && px[11] == 255, "铺平 HBITMAP 背景色填充");
        ::DeleteObject(hFlat);
    } else {
        CHECK(false, "create_hbitmap_flattened 失败");
    }

    // NasGetHbitmap (1003) 与 ICO/PNG 转 HICON
    {
        bool handled = false;
        HBITMAP h = reinterpret_cast<HBITMAP>(winui::dispatch_notify_image_win32(
            edk::abi::NotifyLib::NasGetHbitmap, edk::abi::NotifyPtr(kPng2x2Alpha.data()), kPng2x2Alpha.size(), handled));
        CHECK(handled && h != nullptr, "1003 NasGetHbitmap(PNG)");
        if (h) ::DeleteObject(h);

        auto check_icon = [](HICON hi, const char* msg) {
            ICONINFO ii{};
            CHECK(hi && ::GetIconInfo(hi, &ii) && ii.fIcon, msg);
            if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
            if (ii.hbmMask) ::DeleteObject(ii.hbmMask);
            if (hi) ::DestroyIcon(hi);
        };
        check_icon(winui::create_hicon_from_bytes(make_ico_cur_dib(1u), 16), "ICO -> HICON");
        check_icon(winui::create_hicon_from_bytes(kPng2x2Alpha, 16), "PNG -> HICON");
    }

    // draw_image 四种模式 + 实际离屏 GdiAlphaBlend 混色校验
    {
        HBITMAP hSrc = winui::create_hbitmap_premul(png);
        void* dstBits = nullptr;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = 8; bmi.bmiHeader.biHeight = -8;
        bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
        HBITMAP hDst = ::CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &dstBits, nullptr, 0);
        HDC memDC = ::CreateCompatibleDC(nullptr);
        HGDIOBJ oldDst = ::SelectObject(memDC, hDst);
        const RECT rc{0, 0, 8, 8};
        const auto* outPx = static_cast<const std::uint8_t*>(dstBits);

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::TopLeft, RGB(0, 0, 200), true),
              "draw_image TopLeft");
        ::GdiFlush();
        const std::uint8_t* row1 = outPx + 8 * 4;
        CHECK(outPx[2] == 255 && outPx[5] >= 120 && outPx[5] <= 136 && outPx[4] >= 90 && outPx[4] <= 110 &&
              row1[0] == 200 && row1[2] == 0, "GdiAlphaBlend 混色与透明背景透出");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::Tile, RGB(10, 20, 30), true),
              "draw_image Tile");
        ::GdiFlush();
        CHECK(outPx[2 * 4 + 2] == 255, "Tile 平铺重复");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::CenterFit, RGB(10, 20, 30), true),
              "draw_image CenterFit");
        ::GdiFlush();
        CHECK(outPx[(3 * 8 + 3) * 4 + 2] == 255 && outPx[0] == 30, "CenterFit 居中偏移与边框填充");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::Stretch, RGB(10, 20, 30), true),
              "draw_image Stretch");

        ::SelectObject(memDC, oldDst);
        ::DeleteDC(memDC);
        ::DeleteObject(hDst);
        ::DeleteObject(hSrc);
    }

    // create_region_from_image（Alpha 剔除与色键剔除）
    {
        HRGN rgnAlpha = winui::create_region_from_image(png, CLR_INVALID);
        CHECK(rgnAlpha && ::PtInRegion(rgnAlpha, 0, 0) && ::PtInRegion(rgnAlpha, 1, 0) &&
              !::PtInRegion(rgnAlpha, 0, 1) && ::PtInRegion(rgnAlpha, 1, 1), "Alpha 区域裁剪");
        if (rgnAlpha) ::DeleteObject(rgnAlpha);

        HRGN rgnKey = winui::create_region_from_image(png, RGB(255, 0, 0));
        CHECK(rgnKey && !::PtInRegion(rgnKey, 0, 0) && ::PtInRegion(rgnKey, 1, 1), "色键区域裁剪");
        if (rgnKey) ::DeleteObject(rgnKey);
    }

    // PicPreviewWnd：PNG、WM_PRINTCLIENT、AutoSize、动画 GIF 定时器翻帧、empty_data、1008 清理
    {
        HWND hHost = winui::create_window(0, "STATIC", "PicHost", WS_POPUP, 0, 0, 200, 200, nullptr, nullptr);
        winui::WindowRegistry reg;
        auto preview = std::make_unique<winui::PicPreviewWnd>();
        auto* rawPreview = preview.get();
        CHECK(rawPreview->create(hHost, RECT{10, 10, 90, 90}, WS_CHILD | WS_VISIBLE | WS_BORDER, 114, RGB(255, 255, 255)) &&
              winui::get_class_name(rawPreview->m_hWnd) == "_EL_PicWnd", "创建 _EL_PicWnd");

        const auto hunit = reg.register_existing(std::move(preview));
        CHECK(hunit != 0 && reg.get_native(hunit) == rawPreview->m_hWnd, "WindowRegistry 注册预览窗");

        rawPreview->set_draw_way(2);
        CHECK(rawPreview->put_data(kPng2x2Alpha) &&
              rawPreview->packed_pic_size() == ((std::int64_t{2} << 32) | 2), "PNG 载入与尺寸打包");

        HDC screenDC = ::GetDC(nullptr), memDC = ::CreateCompatibleDC(screenDC);
        HBITMAP memBmp = ::CreateCompatibleBitmap(screenDC, 80, 80);
        HGDIOBJ old = ::SelectObject(memDC, memBmp);
        ::SendMessageW(rawPreview->m_hWnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(memDC), PRF_CLIENT);
        ::SelectObject(memDC, old); ::DeleteObject(memBmp); ::DeleteDC(memDC); ::ReleaseDC(nullptr, screenDC);

        rawPreview->set_draw_way(3);
        RECT clientRc{};
        ::GetClientRect(rawPreview->m_hWnd, &clientRc);
        CHECK((clientRc.right - clientRc.left) == 2 && (clientRc.bottom - clientRc.top) == 2, "draw_way=3 自动缩放到 2x2");

        CHECK(rawPreview->put_data(kGifAnim2x2) && rawPreview->is_gif() &&
              rawPreview->frame_count() == 2 && rawPreview->is_playing() && rawPreview->current_frame() == 0,
              "动画 GIF 载入播放");
        ::SendMessageW(rawPreview->m_hWnd, WM_TIMER, 0x45444B47u, 0);
        CHECK(rawPreview->current_frame() == 1, "GIF WM_TIMER 步进到帧 1");
        ::SendMessageW(rawPreview->m_hWnd, WM_TIMER, 0x45444B47u, 0);
        CHECK(rawPreview->current_frame() == 0, "GIF WM_TIMER 循环回帧 0");

        rawPreview->empty_data();
        CHECK(rawPreview->pic_size().cx == 0 && rawPreview->frame_count() == 0 && !rawPreview->is_playing(),
              "empty_data 清空状态与定时器");

        HWND picHwnd = rawPreview->m_hWnd;
        CHECK(reg.destroy(hunit, true) && !::IsWindow(picHwnd) && reg.empty(), "1008 销毁预览窗");
        ::DestroyWindow(hHost);
        CHECK(winui::active_parent_reflector_count() == 0, "无反射器泄漏");
    }
}

} // namespace edk_image_test
