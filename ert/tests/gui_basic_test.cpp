// Build with C++20 and the project's edk/include. See the native window documentation.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <edk/gui.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace gui = edk::gui;
namespace abi = edk::abi;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
    std::exit(1); } } while (false)

static abi::pfn_notify_lib_t core;
static const gui::Table* api;
static gui::Id frame, button, label, edit;
static int clicks, closes;
static constexpr char greeting[] = "中文 & Easy";
static constexpr gui::Rect area{10, 10, 150, 35};

static std::uintptr_t EDK_WINAPI forward(abi::NotifySys msg, std::uintptr_t a, std::uintptr_t b) {
    return core(static_cast<abi::NotifyLib>(msg), a, b);
}

#ifndef _WIN32
extern "C" std::uintptr_t krnln_ProcessNotifyLib(abi::NotifyLib, std::uintptr_t, std::uintptr_t);
#endif

static void check_text(gui::Id id, const char* expected) {
    char buf[128] = "sentinel";
    auto n = api->copy_text(id, nullptr, 0);
    CHECK(n == std::strlen(expected) + 1 && n <= sizeof(buf));
    CHECK(api->copy_text(id, buf, n - 1) == n && std::strcmp(buf, "sentinel") == 0);
    CHECK(api->copy_text(id, buf, n) == n && std::strcmp(buf, expected) == 0);
}

static std::int32_t EDK_WINAPI event(void* user, gui::Id id, std::uint32_t kind) {
    CHECK(user == &clicks);
    if (kind == gui::Ready) {
        CHECK(!id && !api->run(event, user));
        CHECK(!api->create(gui::Button, 0, area, "") && !api->create(gui::Frame, 0, area, "\xff"));
        frame = api->create(gui::Frame, 0, {40, 40, 420, 250}, "EasyEDK");
        CHECK(frame && api->native(frame));
        std::thread([] {
            CHECK(!api->native(frame) && !api->destroy(frame) && !api->set_text(frame, "worker"));
            api->quit(); // Must not cancel the main thread's session.
        }).join();
        button = api->create(gui::Button, frame, area, "点击");
        label = api->create(gui::Label, frame, {10, 55, 260, 32}, "标签");
        edit = api->create(gui::Edit, frame, {10, 95, 260, 40}, greeting);
        CHECK(button && label && edit && api->native(button) && api->native(label) && api->native(edit));
        CHECK(!api->create(gui::Edit, button, area, "") && !api->set_text(edit, "\xff"));
        check_text(frame, "EasyEDK");
        check_text(button, "点击");
        check_text(label, "标签");
        check_text(edit, greeting);
        CHECK(api->set_bounds(button, area) && api->enable(button, 0) && api->enable(button, 1));
        CHECK(api->show(label, 0) && api->show(label, 1));
        auto temp = api->create(gui::Label, frame, area, "");
        CHECK(temp && api->destroy(temp) && !api->destroy(temp) && !api->native(temp));
        CHECK(api->show(frame, 1));
#ifdef _WIN32
        HWND hwnd = reinterpret_cast<HWND>(api->native(frame));
        HWND btn = reinterpret_cast<HWND>(api->native(button));
        CHECK(IsWindow(hwnd) && IsChild(hwnd, btn));
        CHECK(PostMessageW(btn, BM_CLICK, 0, 0));
        CHECK(PostMessageW(hwnd, WM_CLOSE, 0, 0) && PostMessageW(hwnd, WM_CLOSE, 0, 0));
#endif
    } else if (kind == gui::Click) {
        CHECK(id == button && ++clicks == 1);
        CHECK(api->set_text(edit, "已点击") && api->set_text(label, "完成"));
        check_text(edit, "已点击");
        check_text(label, "完成");
    } else {
        CHECK(kind == gui::Closing && id == frame && api->native(edit) && clicks == 1);
        return ++closes > 1;
    }
    return 1;
}

static std::int32_t EDK_WINAPI stop(void* user, gui::Id id, std::uint32_t kind) {
    CHECK(!id && kind == gui::Ready && !api->native(frame));
    if (user) {
        auto second = api->create(gui::Frame, 0, {20, 20, 300, 150}, "second");
        CHECK(second && second != frame && !api->native(edit));
        api->quit();
        CHECK(!api->create(gui::Frame, 0, area, ""));
    }
    return 1;
}

static gui::Table invalid{};
static std::uintptr_t EDK_WINAPI unsupported(abi::NotifySys, std::uintptr_t, std::uintptr_t) {
    return invalid.version ? reinterpret_cast<std::uintptr_t>(&invalid) : abi::nr_err;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    CHECK(argc == 2);
    wchar_t name[64];
    swprintf_s(name, L"EasyEDK%lu", GetCurrentProcessId());
    auto desk = CreateDesktopW(name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    CHECK(desk && SetThreadDesktop(desk));
    auto module = LoadLibraryA(argv[1]);
    CHECK(module);
    auto info = reinterpret_cast<abi::lib_info* (EDK_WINAPI *)()>(GetProcAddress(module, "GetNewInf"));
    CHECK(info && info()->m_pfnNotify);
    core = info()->m_pfnNotify;
    constexpr auto backend = gui::Win32;
#else
    core = krnln_ProcessNotifyLib;
#endif
    CHECK(!gui::query());
    edk::host::set_notify_sys(unsupported);
    CHECK(!gui::query());
    invalid.version = 1;
    invalid.size = sizeof(invalid) - 1;
    CHECK(!gui::query());
    invalid.version = 2;
    invalid.size = sizeof(invalid);
    CHECK(!gui::query());
    edk::host::set_notify_sys(forward);
    api = gui::query();
#ifndef _WIN32
    CHECK(!api);
    std::puts("PASS native GUI unavailable");
#else
    CHECK(api && api->backend == backend && gui::query() == api && !api->run(nullptr, nullptr));
    CHECK(api->run(event, &clicks) == 1);
    CHECK(clicks == 1 && closes == 2 && !api->native(frame) && !api->native(edit));
    CHECK(api->run(stop, &clicks) == 1);
    CHECK(api->run(stop, nullptr) == 1);
    std::printf("PASS backend=%u bits=%zu clicks=%d closes=%d\n", api->backend, 8 * sizeof(void*), clicks, closes);
#endif
}
