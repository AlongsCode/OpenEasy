#include "library.hpp"
#include "provider.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

extern "C" abi::notify_ret_t EDK_WINAPI wnet_ProcessNotifyLib(
    abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

namespace {
using V = abi::mdata_inf;
using C = wnet::Command;
using std::string_view;
using std::wstring_view;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #test); std::abort(); } } while (0)

int allocated{}, fail_after = -1;
abi::notify_ret_t WINAPI host(abi::NotifySys msg, abi::notify_param_t x, abi::notify_param_t y) {
    switch (msg) {
    case abi::NotifySys::NrsMalloc:
        if (!fail_after) return 0;
        if (fail_after > 0) --fail_after;
        ++allocated;
        return reinterpret_cast<abi::notify_ret_t>(std::calloc(1, x));
    case abi::NotifySys::NrsMfree:
        if (x) {
            --allocated;
            std::free(reinterpret_cast<void*>(x));
        }
        break;
    case abi::NotifySys::NrsFreeAry: {
        auto* a = reinterpret_cast<int*>(y);
        CHECK(a[0] == 1);
        if (static_cast<abi::data_type_t>(x) == abi::sdt_text) {
            auto p = reinterpret_cast<char**>(a + 2);
            for (int i = 0; i < a[1]; ++i) edk::host::free(p[i]);
        }
        edk::host::free(a);
        break;
    }
    default: break;
    }
    return 0;
}

V text(const char* p) {
    V v{};
    v.m_dtDataType = abi::sdt_text;
    v.m_pText = const_cast<char*>(p);
    return v;
}
V output(char** p) {
    V v{};
    v.m_dtDataType = abi::sdt_text;
    v.m_ppText = p;
    return v;
}
V flag(bool value) {
    V v{};
    v.m_dtDataType = abi::sdt_bool;
    v.m_bool = value;
    return v;
}
V array(void** p, abi::data_type_t t) {
    V v{};
    v.m_dtDataType = t;
    v.m_ppAryData = p;
    return v;
}
void check_text(char* value, string_view expected) {
    CHECK(value && expected == value);
    edk::host::free(value);
}

wchar_t server[] = LR"(\\测试机)";
wchar_t share[] = LR"(\\测试机\文档)";
wchar_t printer[] = LR"(\\测试机\打印机)";
wchar_t path[] = LR"(\\测试机\文档\甲.txt)";
wchar_t file[] = LR"(\甲.txt)";
constexpr char path8[] = R"(\\测试机\文档\甲.txt)";
constexpr char share8[] = R"(\\测试机\文档)";
constexpr auto owner = static_cast<std::uintptr_t>(0x12345678ABCDEF01ULL);
int opened{}, closed{};
bool done[2]{};
DWORD WINAPI open_enum(DWORD scope, DWORD, DWORD usage, NETRESOURCEW* parent, HANDLE* h) {
    CHECK(scope == RESOURCE_GLOBALNET && !usage);
    if (parent) CHECK(parent->lpRemoteName == server);
    ++opened;
    *h = &done[parent != nullptr];
    *static_cast<bool*>(*h) = false;
    return NO_ERROR;
}
DWORD WINAPI next(HANDLE h, DWORD* count, void* buf, DWORD* bytes) {
    CHECK(*count == MAXDWORD);
    if (*bytes < 20000) { *bytes = 20000; return ERROR_MORE_DATA; }
    if (std::exchange(*static_cast<bool*>(h), true)) return ERROR_NO_MORE_ITEMS;
    auto* p = static_cast<NETRESOURCEW*>(buf);
    if (h == &done[0]) {
        *count = 1;
        p[0].dwUsage = RESOURCEUSAGE_CONTAINER;
        p[0].dwDisplayType = RESOURCEDISPLAYTYPE_SERVER;
        p[0].lpRemoteName = server;
    } else {
        *count = 2;
        p[0].dwUsage = p[1].dwUsage = RESOURCEUSAGE_CONNECTABLE;
        p[0].dwType = RESOURCETYPE_DISK;
        p[1].dwType = RESOURCETYPE_PRINT;
        p[0].lpRemoteName = share;
        p[1].lpRemoteName = printer;
    }
    return NO_ERROR;
}
DWORD WINAPI close_enum(HANDLE) { ++closed; return NO_ERROR; }
DWORD WINAPI speed(NETRESOURCEW* p, NETCONNECTINFOSTRUCT* perf) {
    CHECK(perf->cbStructure == sizeof(*perf));
    if (p->lpRemoteName) {
        CHECK(wstring_view(p->lpRemoteName) == share && !p->lpLocalName);
        perf->dwSpeed = 12345;
        return NO_ERROR;
    }
    CHECK(wstring_view(p->lpLocalName) == L"!");
    return ERROR_EXTENDED_ERROR;
}
DWORD WINAPI detail(DWORD* code, wchar_t* msg, DWORD size, wchar_t*, DWORD) {
    *code = 1;
    wcscpy_s(msg, size, L"模拟错误");
    return NO_ERROR;
}
DWORD WINAPI info(NETRESOURCEW* p, void* b, DWORD* n, wchar_t**) {
    CHECK(wstring_view(p->lpRemoteName) == share);
    if (*n < 2048) { *n = 2048; return ERROR_MORE_DATA; }
    static_cast<NETRESOURCEW*>(b)->dwType = RESOURCETYPE_DISK;
    return NO_ERROR;
}
DWORD WINAPI connect(HWND h, NETRESOURCEW* p, LPCWSTR pw, LPCWSTR user, DWORD flags,
                     LPWSTR result, DWORD* n, DWORD* assigned) {
    CHECK(!h && !pw && !user && p->dwType == RESOURCETYPE_DISK);
    CHECK(wstring_view(p->lpRemoteName) == share);
    if (p->lpLocalName) {
        CHECK(wstring_view(p->lpLocalName) == L"Y:" && flags == CONNECT_REDIRECT);
    } else {
        CHECK(flags == (CONNECT_REDIRECT | CONNECT_INTERACTIVE | CONNECT_UPDATE_PROFILE));
        *assigned = CONNECT_LOCALDRIVE;
        wcscpy_s(result, *n, L"X:");
    }
    return NO_ERROR;
}
DWORD WINAPI cancel(LPCWSTR name, DWORD flags, BOOL force) {
    CHECK(wstring_view(name) == L"X:");
    CHECK(flags == (force ? 0u : CONNECT_UPDATE_PROFILE));
    return NO_ERROR;
}
DWORD WINAPI dialog(CONNECTDLGSTRUCTW* p) {
    CHECK(p->cbStructure == sizeof(*p) && p->lpConnRes->dwType == RESOURCETYPE_DISK);
    if (p->lpConnRes->lpRemoteName) {
        CHECK(p->hwndOwner == reinterpret_cast<HWND>(owner));
        CHECK(p->dwFlags == (CONNDLG_RO_PATH | CONNDLG_HIDE_BOX | CONNDLG_NOT_PERSIST));
        return MAXDWORD;
    }
    CHECK(p->dwFlags == (CONNDLG_USE_MRU | CONNDLG_PERSIST));
    p->dwDevNum = 24;
    return NO_ERROR;
}
DWORD WINAPI disconnect(HWND h, DWORD type) {
    CHECK(h == reinterpret_cast<HWND>(owner) && type == RESOURCETYPE_DISK);
    return NO_ERROR;
}
DWORD WINAPI mapped(LPCWSTR local, LPWSTR remote, DWORD* n) {
    CHECK(wstring_view(local) == L"X:");
    if (*n < 300) { *n = 300; return ERROR_MORE_DATA; }
    wcscpy_s(remote, *n, share);
    return NO_ERROR;
}
DWORD WINAPI universal(LPCWSTR local, DWORD level, void* buf, DWORD* bytes) {
    CHECK(level == REMOTE_NAME_INFO_LEVEL && wstring_view(local) == LR"(X:\甲.txt)");
    if (*bytes < 4096) { *bytes = 4096; return ERROR_MORE_DATA; }
    *static_cast<REMOTE_NAME_INFOW*>(buf) = {path, share, file};
    return NO_ERROR;
}

void test_provider() {
    const wnet::Api api{open_enum, next, close_enum, speed, info, connect, cancel,
                        dialog, disconnect, mapped, universal, detail};
    auto run = [&](C cmd, std::initializer_list<V> params = {}) {
        V values[7]{}, ret{};
        values[0].m_dtDataType = abi::local_type(0);
        std::copy(params.begin(), params.end(), values + 1);
        wnet::execute(api, cmd, &ret, static_cast<int>(params.size()) + 1, values);
        return ret;
    };
    void* names = nullptr;
    void* types = nullptr;
    const auto list = array(&names, abi::sdt_text);
    const auto kinds = array(&types, abi::sdt_int);
    CHECK(run(C::Shared, {{}, list, kinds}).m_int == 2);
    auto name = [&](int i) { return string_view(reinterpret_cast<char**>(static_cast<int*>(names)+2)[i]); };
    CHECK(name(0) == share8 && name(1) == R"(\\测试机\打印机)");
    CHECK(static_cast<int*>(types)[2] == RESOURCETYPE_DISK && static_cast<int*>(types)[3] == RESOURCETYPE_PRINT);
    V filter{};
    filter.m_dtDataType = abi::local_type(1);
    filter.m_int = RESOURCETYPE_PRINT;
    fail_after = 2; // Fail the second array. Neither previous result may be lost.
    CHECK(run(C::Shared, {filter, list, kinds}).m_int == 0);
    fail_after = -1;
    CHECK(name(0) == share8 && static_cast<int*>(types)[1] == 2);
    CHECK(run(C::Shared, {filter, list}).m_int == 1 && name(0) == R"(\\测试机\打印机)");
    CHECK(run(C::Servers, {list}).m_int == 1 && name(0) == R"(\\测试机)");
    CHECK(opened == 8 && opened == closed);
    host(abi::NotifySys::NrsFreeAry, abi::sdt_text, reinterpret_cast<abi::notify_param_t>(names));
    host(abi::NotifySys::NrsFreeAry, abi::sdt_int, reinterpret_cast<abi::notify_param_t>(types));

    CHECK(run(C::Speed, {text("!")}).m_int64 == 4294967295LL);
    std::thread([&]{ CHECK(!run(C::Error).m_pText); }).join();
    check_text(run(C::Error).m_pText, "模拟错误");
    CHECK(run(C::Speed, {text(share8)}).m_int64 == 12345);
    CHECK(!run(C::Error).m_pText);
    check_text(run(C::Map, {text(share8)}).m_pText, "X:");
    check_text(run(C::Map, {text(share8), text("Y:"), {}, {}, flag(false), flag(false)}).m_pText, "Y:");
    CHECK(run(C::Cancel, {text("X:")}).m_bool);
    CHECK(run(C::Cancel, {text("X:"), flag(false), flag(true)}).m_bool);
    V parent{};
    parent.m_dtDataType = abi::sdt_int_ptr;
    parent.m_uintptr = owner;
    check_text(run(C::MapDialog).m_pText, "X:");
    CHECK(!run(C::MapDialog, {text(share8), flag(false), flag(false), flag(false), parent}).m_pText);
    CHECK(GetLastError() == ERROR_CANCELLED);
    run(C::DisconnectDialog, {parent});
    check_text(run(C::GetPath, {text("X:")}).m_pText, share8);

    char* full = edk::host::clone_text("原值");
    char* base = nullptr;
    char* rest = nullptr;
    V local = text(R"(X:\甲.txt)");
    fail_after = 1;
    CHECK(!run(C::Universal, {local, output(&full), output(&base), output(&rest)}).m_bool);
    fail_after = -1;
    CHECK(string_view(full) == "原值" && !base && !rest);
    CHECK(run(C::Universal, {local, output(&full)}).m_bool);
    CHECK(run(C::Universal, {local, output(&full), output(&base), output(&rest)}).m_bool);
    check_text(full, path8);
    check_text(base, share8);
    check_text(rest, R"(\甲.txt)");
}

void test_dynamic(const wchar_t* file_name) {
    HMODULE dll = LoadLibraryW(file_name);
    CHECK(dll);
    auto get = reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(dll, "GetNewInf"));
    CHECK(get);
    auto* lib = get();
    CHECK(lib && lib->m_nCmdCount == 12 && lib->m_nDataTypeCount == 2);
    CHECK(string_view(lib->m_szGuid) == "1F356293DD5846469639B8145EBEC9FE");
    CHECK(lib->m_pDataType[0].m_nCmdCount == 12);
    constexpr string_view names[]{"构造函数","析构函数","取共享资源","取所有主机名","取连接速度","映射资源",
                                  "断开映射","打开映射对话框","打开中断对话框","取对应资源","取资源路径","取错误信息"};
    CHECK(lib->m_pBeginCmdInfo[5].m_nArgCount == 6);
    CHECK(lib->m_pBeginCmdInfo[5].m_pBeginArgInfo[5].m_nDefault == 1);
    auto cmd = lib->m_pCmdsFunc;
    for (int i = 0; i != 12; ++i) {
        CHECK(cmd[i] && lib->m_pDataType[0].m_pnCmdsIndex[i] == i);
        CHECK(lib->m_pBeginCmdInfo[i].m_szName == names[i]);
    }
    lib->m_pfnNotify(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(host), 0);
    char* old = edk::host::clone_text("原值");
    V args[3]{{}, text("!"), output(&old)}, ret{};
    int obj{};
    args[0].m_dtDataType = abi::local_type(0);
    args[0].m_pCompoundData = &obj;
    cmd[0](&ret, 1, args);
    cmd[4](&ret, 2, args);
    CHECK(ret.m_int64 == 4294967295LL);
    cmd[9](&ret, 2, args);
    CHECK(!ret.m_pText);
    cmd[10](&ret, 3, args);
    CHECK(!ret.m_bool);
    check_text(old, "原值");
    cmd[11](&ret, 1, args);
    CHECK(ret.m_pText && edk::text::validate_utf8(ret.m_pText).valid);
    edk::host::free(ret.m_pText);
    cmd[1](&ret, 1, args);
    FreeLibrary(dll);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 2);
    wnet_ProcessNotifyLib(abi::NotifyLib::SysNotifyFunction,
                          reinterpret_cast<abi::notify_param_t>(host), 0);
    test_provider();
    test_dynamic(argv[1]);
    CHECK(allocated == 0);
}
