#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <edk.hpp>
#include <vector>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace abi = edk::abi;
using Value = abi::mdata_inf;

namespace {
abi::hunit_t unit{};

abi::notify_ret_t EDK_WINAPI host(abi::NotifySys code, abi::notify_param_t a, abi::notify_param_t b) {
    switch (code) {
    case abi::NotifySys::NasCreateCwndObjectFromHwnd:
    case abi::NotifySys::NasGetHwndOfCwndObject:
        return a;
    case abi::NotifySys::NrsGetUnitPtr:
    case abi::NotifySys::NrsGetAndCheckUnitPtr:
        return b == 2 ? unit : 0;
    case abi::NotifySys::NrsMalloc:
        return reinterpret_cast<abi::notify_ret_t>(std::calloc(1, a));
    case abi::NotifySys::NrsMfree:
        std::free(reinterpret_cast<void *>(a));
        return 0;
    default:
        return 0;
    }
}

Value integer(int n) {
    Value out{};
    out.m_dtDataType = abi::sdt_int;
    out.m_int = n;
    return out;
}

Value text(const char *s) {
    Value v{};
    v.m_dtDataType = abi::sdt_text;
    v.m_pText = const_cast<char *>(s);
    return v;
}
std::string consume(Value v) {
    std::string s = v.m_pText ? v.m_pText : "";
    if (v.m_pText)
        edk::host::free(v.m_pText);
    return s;
}
} // namespace
#define VERIFY(x)                                                                                            \
    if (!(x)) {                                                                                              \
        std::cerr << "FAILED at " << __LINE__ << " " << #x << std::endl;                                     \
        return 11;                                                                                           \
    }
int WINAPI sample(INT_PTR a) { return (int)strlen((const char *)a); }
int wmain(int argc, wchar_t **argv) {
    if (argc < 2)
        return 1;
    std::cout << std::unitbuf;
    const auto module = LoadLibraryW(argv[1]);
    if (!module) {
        std::cerr << GetLastError() << '\n';
        return 2;
    }
    using LoadInfo = abi::lib_info *(WINAPI *)();
    const auto load_info = reinterpret_cast<LoadInfo>(GetProcAddress(module, "GetNewInf"));
    if (!load_info)
        return 3;
    const auto *info = load_info();
    if (!info || info->m_nCmdCount != 14)
        return 4;
    info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    edk::host::set_notify_sys(host);
    auto call = [&](int i, std::initializer_list<Value> args) {
        Value out{};
        std::vector<Value> v(args);
        info->m_pCmdsFunc[i](&out, (int)v.size(), v.data());
        return out;
    };

    static std::vector<std::string> files;
    static int id = 0;
    auto root =
        CreateWindowW(L"STATIC", L"Test", WS_POPUP, 0, 0, 200, 200, nullptr, nullptr, nullptr, nullptr);
    auto target = CreateWindowW(L"STATIC", L"test", WS_CHILD, 0, 0, 80, 30, root, nullptr, nullptr, nullptr);
    VERIFY(root && target);
    auto win = [](HWND h) { return integer((int)(INT_PTR)h); };
    SUBCLASSPROC receiver = [](HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) -> LRESULT {
        if (m == 32885) {
            if (!l)
                id = (int)w;
            else if (l == 2)
                files.reserve(2);
            else
                files.emplace_back((const char *)l);
            return 0;
        }
        return DefSubclassProc(h, m, w, l);
    };
    VERIFY(SetWindowSubclass(root, receiver, 12, 0));
    VERIFY(call(0, {win(target), text("中文提示"), integer(1), integer(0)}).m_bool);
    call(2, {win(target), text("替换提示")});
    call(3, {integer(0x123456)});
    call(4, {integer(0x222222)});
    call(5, {integer(1000)});
    call(6, {integer(1), text("测试")});
    struct Font {
        int a, b, c, d, e, f;
        const char *name;
    } font{0, 1, 0, 0, 0, 11, "Arial"};
    Value fv{};
    fv.m_pCompoundData = &font;
    fv.m_dtDataType = 0x10004;
    VERIFY(call(7, {win(target), fv}).m_int);
    call(1, {win(target)});
    VERIFY(call(8, {win(root), win(target)}).m_bool);
    VERIFY(call(9, {win(root), win(target), win(root)}).m_bool);
    const wchar_t names[] = L"C:\\测试一.txt\0C:\\二.bin\0";
    HGLOBAL drop = GlobalAlloc(GHND, sizeof(DROPFILES) + sizeof(names));
    auto d = (DROPFILES *)GlobalLock(drop);
    d->pFiles = sizeof(*d);
    d->fWide = TRUE;
    memcpy(d + 1, names, sizeof(names));
    GlobalUnlock(drop);
    SendMessageW(target, WM_DROPFILES, (WPARAM)drop, 0);
    VERIFY(files.size() == 2 && files[0] == "C:\\测试一.txt" && files[1] == "C:\\二.bin");
    auto key = call(10, {win(root), win(root), integer(7), integer(VK_F22)}).m_int;
    VERIFY(key);
    SendMessageW(root, WM_HOTKEY, key, 0);
    VERIFY(id == key);
    VERIFY(call(11, {win(root), integer(key)}).m_bool);
    auto s = text("abc");
    VERIFY(call(12, {s}).m_intptr == (INT_PTR)s.m_pText);
    Value cb{};
    cb.m_dtDataType = abi::sdt_sub_ptr;
    cb.m_dwSubCodeAdr = (UINT_PTR)&sample;
    VERIFY(call(13, {cb, s}).m_int == 3);
    DestroyWindow(root);
    std::cout << "PASS tips font hotkey feedback UTF8-drop=2 pointer callback\n";
}
