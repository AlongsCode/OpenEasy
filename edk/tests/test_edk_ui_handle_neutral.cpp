// 平台无关 WindowHandleRegistry（1007..1011）与 edk.hpp + edk/os/ui_handle.hpp 头文件隔离测试
#include "edk.hpp"
#include "edk/os/ui_handle.hpp"

#if defined(_WINDOWS_) || defined(WINAPI) || defined(WM_USER) || defined(DECLARE_HANDLE) || defined(CP_UTF8)
#error "Header isolation violation: edk.hpp + edk/os/ui_handle.hpp must NOT include <windows.h>!"
#endif

#include <cstdint>
#include <iostream>

namespace {

struct MockWidget { int id = 0; bool alive = true; };

} // namespace

void run_os_neutral_registry_tests(int& pass_count, int& fail_count) {
    auto check = [&](bool cond, const char* name, int line) {
        if (cond) {
            ++pass_count;
        } else {
            ++fail_count;
            std::cerr << "[FAIL] line " << line << ": " << name << '\n';
        }
    };
#define NEUTRAL_CHECK(expr, msg) check((expr), (msg), __LINE__)

    int destroyCount = 0;
    auto isAlive = [](MockWidget* w) noexcept { return w && w->alive; };
    auto destroyW = [&destroyCount](MockWidget* w) noexcept {
        if (w && w->alive) { w->alive = false; ++destroyCount; }
    };
    edk::os::ui::WindowHandleRegistry<MockWidget*, decltype(isAlive), decltype(destroyW)> reg(isAlive, destroyW);

    MockWidget w1{1, true}, w2{2, true}, wDead{3, false};
    NEUTRAL_CHECK(reg.get_native(0) == nullptr && reg.create_from_native(nullptr) == 0 &&
                  reg.create_from_native(&wDead) == 0, "空句柄与失效对象被拒绝");

    bool handled = false;
    const auto h1 = static_cast<edk::abi::hunit_t>(reg.dispatch_notify_1007_1011(
        edk::abi::NotifyLib::NasCreateCwndObjectFromHwnd, edk::abi::NotifyPtr(&w1), 0, handled));
    NEUTRAL_CHECK(handled && h1 != 0 && h1 != edk::abi::nr_err, "1007 创建包装");
    NEUTRAL_CHECK(reg.dispatch_notify_1007_1011(
                      edk::abi::NotifyLib::NasCreateCwndObjectFromHwnd, edk::abi::NotifyPtr(&w1), 0, handled) == 0,
                  "1007 拒绝重复永久包装");
    NEUTRAL_CHECK(reinterpret_cast<MockWidget*>(reg.dispatch_notify_1007_1011(
                      edk::abi::NotifyLib::NasGetHwndOfCwndObject, h1, 0, handled)) == &w1,
                  "1010 反查原生句柄");

    // 1009 解绑保留原生控件；1011 绑定参数顺序为 (native, hunit)
    NEUTRAL_CHECK(reinterpret_cast<MockWidget*>(reg.dispatch_notify_1007_1011(
                      edk::abi::NotifyLib::NasDetachCwndObject, h1, 0, handled)) == &w1 &&
                  w1.alive && destroyCount == 0 && reg.get_native(h1) == nullptr && reg.contains(h1),
                  "1009 解绑不销毁原生对象");
    NEUTRAL_CHECK(reg.dispatch_notify_1007_1011(
                      edk::abi::NotifyLib::NasAttachCwndObject, edk::abi::NotifyPtr(&w2), h1, handled) == 1 &&
                  reg.get_native(h1) == &w2, "1011 重新绑定 w2");
    NEUTRAL_CHECK(reg.dispatch_notify_1007_1011(
                      edk::abi::NotifyLib::NasAttachCwndObject, edk::abi::NotifyPtr(&w1), h1, handled) == 0,
                  "1011 拒绝重复绑定已绑定包装");

    // 1008：dwParam2=1 仅删包装；dwParam2=0 同时销毁原生对象；悬空 hunit 不可 UAF
    const auto h2 = reg.create_from_native(&w1);
    NEUTRAL_CHECK(reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::NasDeleteCwndObject, h1, 1, handled) == 1 &&
                  w2.alive && destroyCount == 0 && reg.get_native(h1) == nullptr && !reg.destroy(h1),
                  "1008(p2=1) 仅删包装且防重复删除");
    NEUTRAL_CHECK(reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::NasDeleteCwndObject, h2, 0, handled) == 1 &&
                  !w1.alive && destroyCount == 1 && reg.empty(),
                  "1008(p2=0) 同时销毁原生对象");

    const auto other = reg.dispatch_notify_1007_1011(edk::abi::NotifyLib::GetCmdFuncNames, 0, 0, handled);
    NEUTRAL_CHECK(!handled && other == edk::abi::nr_ok, "非 1007..1011 消息不截胡");

    // 整数句柄（如 X11 Window ID）
    edk::os::ui::WindowHandleRegistry<std::uintptr_t> intReg;
    const auto hi = intReg.create_from_native(0x12345u);
    NEUTRAL_CHECK(intReg.get_native(hi) == 0x12345u && intReg.detach(hi) == 0x12345u && intReg.destroy(hi),
                  "整数句柄表 1007..1010");

#undef NEUTRAL_CHECK
}
