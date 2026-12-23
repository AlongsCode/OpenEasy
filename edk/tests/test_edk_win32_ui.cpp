// 跨平台 WindowHandleRegistry 与 Win32 UI（1007..1011、自适应反射、UTF-8 *W、回调分发）测试
#include "edk.hpp"
#include "edk/os/ui_handle.hpp"

#if defined(_WINDOWS_) || defined(WINAPI) || defined(WM_USER) || defined(DECLARE_HANDLE) || defined(CP_UTF8)
#error "Header isolation violation: edk.hpp + edk/os/ui_handle.hpp must NOT include <windows.h>!"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name, int line) {
    if (cond) { ++g_pass; }
    else { ++g_fail; std::cerr << "[FAIL] line " << line << ": " << name << '\n'; }
}
#define CHECK(expr, msg) check((expr), (msg), __LINE__)

struct MockWidget { int id = 0; bool alive = true; };

// 在引入 <windows.h> 前验证头文件隔离与平台无关句柄表（1007..1011）
void test_os_neutral_registry() {
    int destroyCount = 0;
    auto isAlive = [](MockWidget* w) noexcept { return w && w->alive; };
    auto destroyW = [&destroyCount](MockWidget* w) noexcept {
        if (w && w->alive) { w->alive = false; ++destroyCount; }
    };
    edk::os::ui::WindowHandleRegistry<MockWidget*, decltype(isAlive), decltype(destroyW)> reg(isAlive, destroyW);

    MockWidget w1{1, true}, w2{2, true}, wDead{3, false};
    CHECK(reg.get_native(0) == nullptr && reg.create_from_native(nullptr) == 0 &&
          reg.create_from_native(&wDead) == 0, "空句柄与失效对象被拒绝");

    bool handled = false;
    const auto h1 = static_cast<edk::abi::hunit_t>(reg.dispatch_notify_1007_1011(
        edk::abi::NotifyLib::NasCreateCwndObjectFromHwnd, edk::abi::NotifyPtr(&w1), 0, handled));
    CHECK(handled && h1 != 0 && h1 != edk::abi::nr_err, "1007 创建包装");
    CHECK(reg.dispatch_notify_1007_1011(
              edk::abi::NotifyLib::NasCreateCwndObjectFromHwnd, edk::abi::NotifyPtr(&w1), 0, handled) == 0,
          "1007 拒绝重复永久包装");
    CHECK(reinterpret_cast<MockWidget*>(reg.dispatch_notify_1007_1011(
              edk::abi::NotifyLib::NasGetHwndOfCwndObject, h1, 0, handled)) == &w1,
          "1010 反查原生句柄");

    // 1009 解绑保留原生控件；1011 绑定参数顺序为 (native, hunit)
    CHECK(reinterpret_cast<MockWidget*>(reg.dispatch_notify_1007_1011(
              edk::abi::NotifyLib::NasDetachCwndObject, h1, 0, handled)) == &w1 &&
          w1.alive && destroyCount == 0 && reg.get_native(h1) == nullptr && reg.contains(h1),
          "1009 解绑不销毁原生对象");
    CHECK(reg.dispatch_notify_1007_1011(
              edk::abi::NotifyLib::NasAttachCwndObject, edk::abi::NotifyPtr(&w2), h1, handled) == 1 &&
          reg.get_native(h1) == &w2, "1011 重新绑定 w2");
    CHECK(reg.dispatch_notify_1007_1011(
              edk::abi::NotifyLib::NasAttachCwndObject, edk::abi::NotifyPtr(&w1), h1, handled) == 0,
          "1011 拒绝重复绑定已绑定包装");

    // 1008：dwParam2=1 仅删包装；dwParam2=0 同时销毁原生对象；悬空 hunit 不可 UAF
    const auto h2 = reg.create_from_native(&w1);
    CHECK(reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::NasDeleteCwndObject, h1, 1, handled) == 1 &&
          w2.alive && destroyCount == 0 && reg.get_native(h1) == nullptr && !reg.destroy(h1),
          "1008(p2=1) 仅删包装且防重复删除");
    CHECK(reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::NasDeleteCwndObject, h2, 0, handled) == 1 &&
          !w1.alive && destroyCount == 1 && reg.empty(),
          "1008(p2=0) 同时销毁原生对象");

    const auto other = reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::GetCmdFuncNames, 0, 0, handled);
    CHECK(!handled && other == edk::abi::nr_ok, "非 1007..1011 消息不截胡");

    // 整数句柄（如 X11 Window ID）
    edk::os::ui::WindowHandleRegistry<std::uintptr_t> intReg;
    const auto hi = intReg.create_from_native(0x12345u);
    CHECK(intReg.get_native(hi) == 0x12345u && intReg.detach(hi) == 0x12345u && intReg.destroy(hi),
          "整数句柄表 1007..1010");
}

} // namespace

#include "edk/os/win32/ui_help.hpp"

namespace {

namespace winui = edk::os::win32;
winui::WindowRegistry* g_testHostReg = nullptr;

edk::abi::notify_ret_t EDK_WINAPI mock_host_notify_sys(
    edk::abi::NotifySys msg, edk::abi::notify_param_t p1, edk::abi::notify_param_t p2)
{
    if (!g_testHostReg) return 0;
    bool handled = false;
    const auto r = g_testHostReg->dispatch_notify_lib(
        static_cast<edk::abi::NotifyLib>(edk::abi::Raw(msg)), p1, p2, handled);
    return handled ? r : 0;
}

void test_win32_window_registry() {
    winui::WindowRegistry reg;
    g_testHostReg = &reg;

    HWND hostParent = winui::create_window(0, "STATIC", "host", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr);
    HWND first  = winui::create_child_window(0, "STATIC", "1", 0, 0, 0, 20, 20, hostParent, 101);
    HWND second = winui::create_child_window(0, "STATIC", "2", 0, 25, 0, 20, 20, hostParent, 102);
    HWND third  = winui::create_child_window(0, "STATIC", "3", 0, 50, 0, 20, 20, hostParent, 103);

    const auto wrap = winui::wrap_hwnd(&mock_host_notify_sys, first);
    CHECK(wrap != 0 && winui::get_hwnd_from_hunit(&mock_host_notify_sys, wrap) == first, "Win32 1007/1010");

#if defined(_WIN32) && !defined(_WIN64)
    // x86 MFC42 CWnd::m_hWnd (+0x1C) 兼容偏移校验
    {
        const auto* basePtr = reinterpret_cast<const edk::os::ui::WindowHandleBase*>(wrap);
        const auto rawOffset =
            reinterpret_cast<const char*>(basePtr->native_slot_address()) - reinterpret_cast<const char*>(basePtr);
        unsigned char snap[32]{};
        SIZE_T bytesRead = 0;
        HWND probedHwnd = nullptr;
        const BOOL rpmOk = ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<LPCVOID>(wrap), snap, sizeof(snap), &bytesRead);
        std::memcpy(&probedHwnd, snap + 0x1C, sizeof(HWND));
        CHECK(rawOffset == 0x1C && rpmOk && bytesRead == 32 && probedHwnd == first, "x86 +0x1C == HWND");
    }
#endif

    // 解绑/删包装/销毁 HWND/不销毁 HWND
    CHECK(winui::detach_wrapped_hwnd(&mock_host_notify_sys, wrap) == first && ::IsWindow(first), "1009 保留 HWND");
    CHECK(winui::attach_wrapped_hwnd(&mock_host_notify_sys, second, wrap) &&
          winui::detach_wrapped_hwnd(&mock_host_notify_sys, wrap) == second &&
          winui::delete_wrapped_hwnd(&mock_host_notify_sys, wrap, true) && ::IsWindow(second),
          "解绑后 1008 不销毁原 HWND");

    const auto w1 = winui::wrap_hwnd(&mock_host_notify_sys, first);
    CHECK(winui::delete_wrapped_hwnd(&mock_host_notify_sys, w1, true) && !::IsWindow(first),
          "1008(destroyWindow=true) 销毁 HWND");

    const auto w2 = winui::wrap_hwnd(&mock_host_notify_sys, second);
    CHECK(winui::delete_wrapped_hwnd(&mock_host_notify_sys, w2, false) && ::IsWindow(second),
          "1008(destroyWindow=false) 保留 HWND");

    // 外部 DestroyWindow 后 1010 自动清理死句柄
    const auto w3 = winui::wrap_hwnd(&mock_host_notify_sys, third);
    ::DestroyWindow(third);
    CHECK(winui::get_hwnd_from_hunit(&mock_host_notify_sys, w3) == nullptr &&
          winui::delete_wrapped_hwnd(&mock_host_notify_sys, w3, true) && reg.empty(),
          "外部销毁 HWND 后 1010 自动剔除");

    ::DestroyWindow(second);
    ::DestroyWindow(hostParent);
    g_testHostReg = nullptr;
}

class TestButtonUnit : public winui::UnitBase {
public:
    int clickCount = 0, ctlColorCount = 0, ncDestroyCount = 0;
    HBRUSH customBrush = nullptr;
protected:
    bool on_message(HWND, UINT msg, WPARAM wp, LPARAM, LRESULT& r) override {
        if (msg == winui::reflect_msg(WM_COMMAND) && HIWORD(wp) == BN_CLICKED) { ++clickCount; r = 0; return true; }
        if (msg == winui::reflect_msg(WM_CTLCOLORBTN) && customBrush) { ++ctlColorCount; r = reinterpret_cast<LRESULT>(customBrush); return true; }
        return false;
    }
    void on_nc_destroy(HWND) override { ++ncDestroyCount; }
};

class TestEditUnit : public winui::UnitBase {
public:
    int changeCount = 0, ctlColorCount = 0;
    HBRUSH customBrush = nullptr;
protected:
    bool on_message(HWND, UINT msg, WPARAM wp, LPARAM, LRESULT& r) override {
        if (msg == winui::reflect_msg(WM_COMMAND) && HIWORD(wp) == EN_CHANGE) { ++changeCount; r = 0; return true; }
        if (msg == winui::reflect_msg(WM_CTLCOLOREDIT) && customBrush) { ++ctlColorCount; r = reinterpret_cast<LRESULT>(customBrush); return true; }
        return false;
    }
};

class TestListViewUnit : public winui::UnitBase {
public:
    int insertItemNotifyCount = 0, itemChangedCount = 0, ncDestroyCount = 0;
protected:
    bool on_message(HWND, UINT msg, WPARAM, LPARAM lp, LRESULT& r) override {
        if (msg == winui::reflect_msg(WM_NOTIFY) && lp) {
            const auto code = reinterpret_cast<const NMHDR*>(lp)->code;
            if (code == LVN_INSERTITEM) ++insertItemNotifyCount;
            if (code == LVN_ITEMCHANGED) ++itemChangedCount;
            r = 0; return true;
        }
        return false;
    }
    void on_nc_destroy(HWND) override { ++ncDestroyCount; }
};

class TestTreeViewUnit : public winui::UnitBase {
public:
    int selChangedCount = 0;
protected:
    bool on_message(HWND, UINT msg, WPARAM, LPARAM lp, LRESULT& r) override {
        if (msg == winui::reflect_msg(WM_NOTIFY) && lp) {
            const auto code = reinterpret_cast<const NMHDR*>(lp)->code;
            if (code == TVN_SELCHANGEDW || code == TVN_SELCHANGEDA) ++selChangedCount;
            r = 0; return true;
        }
        return false;
    }
};

LRESULT CALLBACK edk_container_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LRESULT lr = 0;
    if (winui::handle_container_reflect(hwnd, msg, wp, lp, &lr)) return lr;
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK legacy_plain_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

// 快速路径：支持 WM_EDK_QUERY_REFLECT 的容器不挂父窗口子类化
void test_fast_path_edk_container() {
    winui::CustomWindowClass containerCls;
    CHECK(containerCls.register_class("EdkTestFastContainer", &edk_container_wndproc), "注册快速路径容器类");
    HWND hContainer = winui::create_window(0, containerCls.utf8_name(), "EDK容器", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, nullptr, nullptr);
    CHECK(hContainer && winui::parent_supports_edk_reflect(hContainer), "容器响应 WM_EDK_QUERY_REFLECT");

    HBRUSH hBrush = ::CreateSolidBrush(RGB(250, 245, 220));
    TestButtonUnit btn;
    TestEditUnit edit; edit.customBrush = hBrush;
    TestListViewUnit list;
    TestTreeViewUnit tree;

    CHECK(btn.create_control(0, "Button", "确定", WS_VISIBLE | BS_PUSHBUTTON, 10, 10, 80, 28, hContainer, 1001) &&
          edit.create_control(WS_EX_CLIENTEDGE, "Edit", "", WS_VISIBLE | ES_AUTOHSCROLL, 10, 45, 160, 24, hContainer, 1002) &&
          list.create_control(WS_EX_CLIENTEDGE, "SysListView32", "", WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 10, 80, 180, 100, hContainer, 1003) &&
          tree.create_control(WS_EX_CLIENTEDGE, "SysTreeView32", "", WS_VISIBLE | TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT, 200, 80, 180, 100, hContainer, 1004),
          "创建 4 类原生控件");

    CHECK(winui::active_parent_reflector_count() == 0 && !winui::is_parent_reflector_attached(hContainer),
          "快速路径不挂载回退父子类化");

    ::SendMessageW(btn.m_hWnd, BM_CLICK, 0, 0);
    CHECK(btn.clickCount == 1, "Button 反射 BN_CLICKED");

    edit.set_text("hello");
    CHECK(edit.changeCount >= 1, "Edit 反射 EN_CHANGE");

    HDC hdc = ::GetDC(edit.m_hWnd);
    LRESULT brushRes = ::SendMessageW(hContainer, WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(edit.m_hWnd));
    edit.customBrush = nullptr;
    LRESULT defBrush = ::SendMessageW(hContainer, WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(edit.m_hWnd));
    ::ReleaseDC(edit.m_hWnd, hdc);
    CHECK(reinterpret_cast<HBRUSH>(brushRes) == hBrush && edit.ctlColorCount == 1 && defBrush != 0,
          "WM_CTLCOLOREDIT 自定义画刷与未处理时默认回退");

    winui::lv_insert_column(list.m_hWnd, 0, "列0", 100);
    winui::lv_insert_item(list.m_hWnd, 0, "项0");
    LVITEMW sel{}; sel.stateMask = sel.state = LVIS_SELECTED | LVIS_FOCUSED;
    ::SendMessageW(list.m_hWnd, LVM_SETITEMSTATE, 0, reinterpret_cast<LPARAM>(&sel));
    CHECK(list.insertItemNotifyCount >= 1 && list.itemChangedCount >= 1, "ListView 反射 LVN_*");

    HTREEITEM root = winui::tv_insert_item(tree.m_hWnd, TVI_ROOT, TVI_LAST, "根");
    HTREEITEM child = winui::tv_insert_item(tree.m_hWnd, root, TVI_LAST, "子");
    ::SendMessageW(tree.m_hWnd, TVM_SELECTITEM, TVGN_CARET, reinterpret_cast<LPARAM>(child));
    CHECK(tree.selChangedCount >= 1, "TreeView 反射 TVN_SELCHANGEDW");

    ::DestroyWindow(hContainer);
    ::DeleteObject(hBrush);
    CHECK(btn.m_hWnd == nullptr && btn.ncDestroyCount == 1 && list.ncDestroyCount == 1 &&
          winui::active_parent_reflector_count() == 0, "快速路径销毁清理");
}

// 回退路径 + 易语言 SetParent 重设父窗口（同时保留原父 WM_NOTIFY 与新父 WM_COMMAND/WM_CTLCOLOR）
void test_legacy_fallback_and_reparent() {
    winui::CustomWindowClass legacyCls;
    CHECK(legacyCls.register_class("EdkTestLegacyPlainWnd", &legacy_plain_wndproc), "注册普通旧宿主窗口类");
    HWND hTop = winui::create_window(0, legacyCls.utf8_name(), "Top", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, nullptr, nullptr);
    HWND hSub = winui::create_child_window(0, legacyCls.utf8_name(), "Sub", WS_VISIBLE | WS_CLIPCHILDREN, 10, 10, 360, 240, hTop, 2000);
    HBRUSH hBrush = ::CreateSolidBrush(RGB(220, 235, 255));

    // 先以隐藏状态建在 hTop 上（模拟易语言先创建再 SetParent 到分组框/选择夹）
    TestButtonUnit btn; btn.customBrush = hBrush;
    TestListViewUnit list;
    CHECK(btn.create_control(0, "Button", "旧按钮", BS_PUSHBUTTON, 10, 10, 100, 28, hTop, 2001) &&
          list.create_control(WS_EX_CLIENTEDGE, "SysListView32", "", LVS_REPORT | LVS_SINGLESEL, 10, 50, 200, 120, hTop, 2002),
          "在旧宿主顶层窗口创建控件");
    CHECK(winui::active_parent_reflector_count() == 1 && winui::parent_reflector_refcount(hTop) == 2,
          "两兄弟控件共用单层父反射器（refcount=2）");

    ::SetParent(btn.m_hWnd, hSub);
    ::SetParent(list.m_hWnd, hSub);
    ::ShowWindow(btn.m_hWnd, SW_SHOW);
    ::ShowWindow(list.m_hWnd, SW_SHOW);
    CHECK(winui::active_parent_reflector_count() == 2 &&
          winui::parent_reflector_refcount(hTop) == 2 &&
          winui::parent_reflector_refcount(hSub) == 2,
          "SetParent 后同时监听旧父与新父");

    ::SendMessageW(btn.m_hWnd, BM_CLICK, 0, 0);
    HDC hdc = ::GetDC(btn.m_hWnd);
    LRESULT brushRes = ::SendMessageW(hSub, WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(btn.m_hWnd));
    ::ReleaseDC(btn.m_hWnd, hdc);
    CHECK(btn.clickCount == 1 && reinterpret_cast<HBRUSH>(brushRes) == hBrush && btn.ctlColorCount == 1,
          "重设父窗口后 Button 通过 hSub 接收 WM_COMMAND / WM_CTLCOLORBTN");

    winui::lv_insert_column(list.m_hWnd, 0, "列", 100);
    winui::lv_insert_item(list.m_hWnd, 0, "项");
    CHECK(list.insertItemNotifyCount >= 1, "重设父窗口后 ListView 仍通过初父 hTop 接收 WM_NOTIFY");

    // 销毁其中一个兄弟后 refcount 降为 1，剩余兄弟继续工作
    ::DestroyWindow(btn.m_hWnd);
    CHECK(winui::parent_reflector_refcount(hTop) == 1 && winui::parent_reflector_refcount(hSub) == 1,
          "销毁单个兄弟后引用计数降为 1");
    const int before = list.insertItemNotifyCount;
    winui::lv_insert_item(list.m_hWnd, 1, "项2");
    CHECK(list.insertItemNotifyCount > before, "剩余兄弟继续收到反射通知");

    ::DestroyWindow(hTop);
    ::DeleteObject(hBrush);
    CHECK(list.ncDestroyCount == 1 && winui::active_parent_reflector_count() == 0 &&
          !winui::is_parent_reflector_attached(hTop) && !winui::is_parent_reflector_attached(hSub),
          "销毁顶层窗口后反射器完全卸载");
}

// 中文 + CJK Ext-B（𠀀𪚥）+ ZWJ Emoji（😀🚀🎉👨‍👩‍👧‍👦）跨 *W API 往返
void test_utf8_win32_roundtrip() {
    const std::string sample = "中文测试 𠀀𪚥 😀🚀🎉👨‍👩‍👧‍👦 EDK";
    const std::string alt = "子项：👨‍👩‍👧‍👦 🎉 𪚥";

    // WideBuf 栈缓冲区与堆回退
    winui::WideBuf<256> shortBuf(sample);
    std::string longStr;
    for (int i = 0; i < 20; ++i) longStr += sample;
    winui::WideBuf<64> longBuf(longStr);
    CHECK(!shortBuf.uses_heap() && winui::from_wide(shortBuf.view()) == sample &&
          longBuf.uses_heap() && winui::from_wide(longBuf.view()) == longStr, "WideBuf 栈/堆往返");

    winui::CustomWindowClass cls;
    cls.register_class("EdkTestUtf8Wnd", &edk_container_wndproc);
    HWND hWnd = winui::create_window(0, cls.utf8_name(), sample, WS_OVERLAPPEDWINDOW, 0, 0, 420, 320, nullptr, nullptr);
    CHECK(winui::get_window_text(hWnd) == sample && winui::set_window_text(hWnd, alt) && winui::get_window_text(hWnd) == alt,
          "Window UTF-8 文本往返");

    winui::UnitBase edit, list, tree;
    edit.create_control(WS_EX_CLIENTEDGE, "Edit", sample, WS_VISIBLE | ES_AUTOHSCROLL, 10, 10, 240, 24, hWnd, 3002);
    CHECK(edit.set_text(longStr) && edit.get_text() == longStr, "Edit 长 UTF-8 + Emoji 往返");

    list.create_control(WS_EX_CLIENTEDGE, "SysListView32", "", WS_VISIBLE | LVS_REPORT, 10, 50, 380, 90, hWnd, 3003);
    winui::lv_insert_column(list.m_hWnd, 0, sample, 160);
    winui::lv_insert_column(list.m_hWnd, 1, alt, 160);
    winui::lv_insert_item(list.m_hWnd, 0, sample);
    winui::lv_set_item_text(list.m_hWnd, 0, 1, alt);
    CHECK(winui::lv_get_column_text(list.m_hWnd, 1) == alt &&
          winui::lv_get_item_text(list.m_hWnd, 0, 0) == sample &&
          winui::lv_get_item_text(list.m_hWnd, 0, 1) == alt, "ListView 列与子项往返");

    tree.create_control(WS_EX_CLIENTEDGE, "SysTreeView32", "", WS_VISIBLE | TVS_HASLINES, 10, 150, 380, 90, hWnd, 3004);
    HTREEITEM hRoot = winui::tv_insert_item(tree.m_hWnd, TVI_ROOT, TVI_LAST, sample);
    CHECK(winui::tv_get_item_text(tree.m_hWnd, hRoot) == sample &&
          winui::tv_set_item_text(tree.m_hWnd, hRoot, alt) &&
          winui::tv_get_item_text(tree.m_hWnd, hRoot) == alt, "TreeView 节点往返");

    HMENU hMenu = ::CreatePopupMenu(), hSub = ::CreatePopupMenu();
    winui::menu_append(hMenu, 4001, sample);
    winui::menu_append(hSub, 4002, alt);
    winui::menu_append_popup(hMenu, hSub, alt);
    CHECK(winui::menu_get_text(hMenu, 4001, false) == sample &&
          winui::menu_get_text(hMenu, 1, true) == alt &&
          winui::menu_get_text(hSub, 4002, false) == alt, "Menu 项与子菜单往返");
    ::DestroyMenu(hMenu);
    ::DestroyWindow(hWnd);
}

class SemanticVirtualUnit : public winui::UnitBase {
public:
    using winui::UnitBase::on_self_command;
    int cmdCount = 0, notifyCount = 0, ctlColorCount = 0, measureCount = 0, scrollCount = 0;
    WORD lastNotify = 0, lastScrollCd = 0, lastScrollPos = 0;
    HBRUSH brush = nullptr;
protected:
    bool on_self_command(WORD notifyCode, WORD, LRESULT& r) override { ++cmdCount; lastNotify = notifyCode; r = 0; return true; }
    bool on_self_notify(const NMHDR*, LRESULT& r) override { ++notifyCount; r = 77; return true; }
    bool on_self_ctlcolor(UINT, HDC, LRESULT& r) override {
        if (!brush) return false;
        ++ctlColorCount; r = reinterpret_cast<LRESULT>(brush); return true;
    }
    bool on_self_measure_item(MEASUREITEMSTRUCT* mis, LRESULT& r) override {
        if (!mis) return false;
        ++measureCount; mis->itemHeight = 42; r = 1; return true;
    }
    bool on_self_scroll(UINT, WORD sc, WORD pos, LRESULT& r) override {
        ++scrollCount; lastScrollCd = sc; lastScrollPos = pos; r = 0; return true;
    }
};

// 语义虚函数分发、Lambda 优先/穿透、惰性分配、attach_hwnd 与延迟自动子类化
void test_semantic_virtuals_and_lazy_lambdas() {
    winui::CustomWindowClass cls;
    cls.register_class("EdkTestSemanticContainer", &edk_container_wndproc);
    HWND hContainer = winui::create_window(0, cls.utf8_name(), "Host", WS_OVERLAPPEDWINDOW, 0, 0, 420, 320, nullptr, nullptr);
    HBRUSH hBrushV = ::CreateSolidBrush(RGB(210, 240, 210));
    HBRUSH hBrushL = ::CreateSolidBrush(RGB(255, 230, 200));

    // A. 虚函数分发不分配回调表
    SemanticVirtualUnit vBtn;
    vBtn.brush = hBrushV;
    vBtn.create_control(0, "Button", "虚函数", WS_VISIBLE | BS_PUSHBUTTON, 10, 10, 100, 28, hContainer, 5001);
#if defined(_WIN32) && !defined(_WIN64)
    {
        HWND probed = nullptr;
        std::memcpy(&probed, reinterpret_cast<const char*>(&vBtn) + 0x1C, sizeof(HWND));
        CHECK(probed == vBtn.m_hWnd, "x86 UnitBase 派生类保持 +0x1C == HWND");
    }
#endif
    ::SendMessageW(vBtn.m_hWnd, BM_CLICK, 0, 0);
    HDC hdc = ::GetDC(vBtn.m_hWnd);
    LRESULT cr = ::SendMessageW(hContainer, WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(hdc), reinterpret_cast<LPARAM>(vBtn.m_hWnd));
    ::ReleaseDC(vBtn.m_hWnd, hdc);
    NMHDR nm{vBtn.m_hWnd, 5001, NM_CLICK};
    LRESULT nr = ::SendMessageW(hContainer, WM_NOTIFY, 5001, reinterpret_cast<LPARAM>(&nm));
    MEASUREITEMSTRUCT mis{}; mis.CtlType = ODT_BUTTON; mis.CtlID = 5001;
    LRESULT mr = ::SendMessageW(hContainer, WM_MEASUREITEM, 5001, reinterpret_cast<LPARAM>(&mis));
    ::SendMessageW(hContainer, WM_VSCROLL, MAKEWPARAM(SB_THUMBTRACK, 123), reinterpret_cast<LPARAM>(vBtn.m_hWnd));
    CHECK(vBtn.cmdCount == 1 && vBtn.lastNotify == BN_CLICKED &&
          reinterpret_cast<HBRUSH>(cr) == hBrushV && nr == 77 && mr == 1 && mis.itemHeight == 42 &&
          vBtn.scrollCount == 1 && vBtn.lastScrollCd == SB_THUMBTRACK && vBtn.lastScrollPos == 123 &&
          !vBtn.has_callbacks(), "纯虚函数反射分发且不分配回调表");

    // B. Lambda 优先、返回 false 穿透虚函数、clear_callbacks 释放回调表
    int lamHits = 0;
    vBtn.on_self_command(BN_CLICKED, [&lamHits]() -> bool { ++lamHits; return false; });
    CHECK(vBtn.has_callbacks(), "注册 lambda 后按需分配回调表");
    ::SendMessageW(vBtn.m_hWnd, BM_CLICK, 0, 0);
    CHECK(lamHits == 1 && vBtn.cmdCount == 2, "lambda 返回 false 穿透到虚函数");

    vBtn.on_self_command(BN_CLICKED, [&lamHits]() { ++lamHits; });
    ::SendMessageW(vBtn.m_hWnd, BM_CLICK, 0, 0);
    CHECK(lamHits == 2 && vBtn.cmdCount == 2, "void lambda 消费消息不穿透");

    vBtn.clear_callbacks();
    ::SendMessageW(vBtn.m_hWnd, BM_CLICK, 0, 0);
    CHECK(!vBtn.has_callbacks() && vBtn.cmdCount == 3, "clear_callbacks 后恢复虚函数分发");

    // C. 无派生 UnitBase 直接绑定 lambda + on_msg
    winui::UnitBase lamBtn;
    lamBtn.create_control(0, "Button", "Lam", WS_VISIBLE | BS_PUSHBUTTON, 10, 50, 100, 28, hContainer, 5010);
    int lamClicks = 0, lamNotifies = 0;
    constexpr UINT kCustomMsg = WM_USER + 0x124;
    lamBtn.on_self_command(BN_CLICKED, [&lamClicks]() { ++lamClicks; });
    lamBtn.on_self_notify(NM_CLICK, [&lamNotifies](const NMHDR*, LRESULT& r) { ++lamNotifies; r = 88; return true; });
    lamBtn.on_self_ctlcolor([hBrushL](HDC) { return hBrushL; });
    lamBtn.on_msg(kCustomMsg, [](HWND, WPARAM w, LPARAM l, LRESULT& r) { r = static_cast<LRESULT>(w) + l; return true; });

    ::SendMessageW(lamBtn.m_hWnd, BM_CLICK, 0, 0);
    NMHDR nm2{lamBtn.m_hWnd, 5010, NM_CLICK};
    HDC hdc2 = ::GetDC(lamBtn.m_hWnd);
    LRESULT cr2 = ::SendMessageW(hContainer, WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(hdc2), reinterpret_cast<LPARAM>(lamBtn.m_hWnd));
    ::ReleaseDC(lamBtn.m_hWnd, hdc2);
    CHECK(lamClicks == 1 &&
          ::SendMessageW(hContainer, WM_NOTIFY, 5010, reinterpret_cast<LPARAM>(&nm2)) == 88 && lamNotifies == 1 &&
          reinterpret_cast<HBRUSH>(cr2) == hBrushL &&
          ::SendMessageW(lamBtn.m_hWnd, kCustomMsg, 30, 12) == 42, "UnitBase lambda + on_msg 分发");

    // D. attach_hwnd 与设置 m_hWnd 后延迟自动子类化
    HWND hExt = winui::create_child_window(WS_EX_CLIENTEDGE, "Edit", "", WS_VISIBLE | ES_AUTOHSCROLL, 10, 90, 150, 24, hContainer, 5020);
    winui::UnitBase ext;
    int extChanges = 0;
    CHECK(ext.attach_hwnd(hExt, hContainer) && !ext.has_callbacks(), "attach_hwnd 保持无回调分配");
    ext.on_self_command(EN_CHANGE, [&extChanges]() { ++extChanges; });
    ext.set_text("hello-ext");
    CHECK(extChanges >= 1, "attach_hwnd 收到反射 EN_CHANGE");

    HWND hLazy = winui::create_child_window(0, "Button", "Lazy", WS_VISIBLE | BS_PUSHBUTTON, 170, 90, 80, 28, hContainer, 5021);
    winui::UnitBase lazyUnit;
    lazyUnit.m_hWnd = hLazy;
    int lazyClicks = 0;
    CHECK(!lazyUnit.subclass().attached(), "未注册回调前不挂子类化");
    lazyUnit.on_self_command(BN_CLICKED, [&lazyClicks]() { ++lazyClicks; });
    ::SendMessageW(hLazy, BM_CLICK, 0, 0);
    CHECK(lazyUnit.subclass().attached() && lazyClicks == 1, "注册 lambda 自动挂接子类化");

    ::DestroyWindow(hContainer);
    ::DeleteObject(hBrushV);
    ::DeleteObject(hBrushL);
    CHECK(winui::active_parent_reflector_count() == 0, "语义回调测试结束无反射器泄漏");
}

} // namespace

int main() {
    winui::ensure_common_controls();
    test_os_neutral_registry();
    test_win32_window_registry();
    test_fast_path_edk_container();
    test_legacy_fallback_and_reparent();
    test_utf8_win32_roundtrip();
    test_semantic_virtuals_and_lazy_lambdas();
    std::printf("=== test_edk_win32_ui: PASS=%d FAIL=%d ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
