// Native FNE basic test. Run once with an archived core and once with ERT [+ Win32].
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <edk/window_service.hpp>
#include <edk/dynamic_runtime_abi.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>
#ifdef ERT_EXTENSIONS
#include "ert_extensions.hpp"
#endif

using namespace edk::abi;
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "line %d: %s failed, Win32 %lu\n", __LINE__, #condition, GetLastError()); \
    std::exit(1); } } while (0)

struct Library {
    HMODULE module;
    const lib_info* info;
    explicit Library(const wchar_t* path) : module(LoadLibraryW(path)), info(nullptr) {
        CHECK(module);
        auto load = reinterpret_cast<pfn_get_lib_info_t>(GetProcAddress(module, "GetNewInf"));
        CHECK(load);
        info = load();
        CHECK(info && info->m_pfnNotify && info->m_nCmdCount > 0 && info->m_nDataTypeCount > 0);
        int registered = 0;
        for (int i = 0; i < info->m_nCmdCount; ++i)
            registered += *info->m_pBeginCmdInfo[i].m_szName != '\0';
        std::printf("%s v%d.%d.%d commands=%d named=%d types=%d constants=%d\n",
            info->m_szGuid, info->m_nMajorVersion, info->m_nMinorVersion, info->m_nBuildNumber,
            info->m_nCmdCount, registered, info->m_nDataTypeCount, info->m_nLibConstCount);
        std::fflush(stdout);
    }
    ~Library() { CHECK(FreeLibrary(module)); }
};

#ifdef ERT_EXTENSIONS
using ExtensionSet = ExtensionSetT<Library>;
#endif

static pfn_notify_sys_t host;
static notify_ret_t __stdcall capture(NotifyLib msg, notify_param_t p1, notify_param_t) {
    if (msg == NotifyLib::SysNotifyFunction) host = reinterpret_cast<pfn_notify_sys_t>(p1);
    return 0;
}

static lib_info observer = [] {
    lib_info info{};
    info.m_pfnNotify = capture;
    return info;
}();

void checkPrinter(const lib_info& lib, const edk::runtime::PrinterService& service) {
    CHECK(service.load == lib.m_pCmdsFunc[213] && service.unload == lib.m_pCmdsFunc[214]);
    CHECK(service.draw == lib.m_pCmdsFunc[329] && service.start == lib.m_pCmdsFunc[307]);
    CHECK(service.finish == lib.m_pCmdsFunc[308] && service.next == lib.m_pCmdsFunc[310]);
}

void checkWindows(const lib_info& lib) {
    CHECK(lib.m_nCmdCount > 427 && lib.m_nDataTypeCount > 32);
    CHECK(HasFlag(lib.m_pDataType[0].m_dwState, DataTypeState::WindowUnit));
    auto& load = lib.m_pBeginCmdInfo[200];
    CHECK(load.m_nArgCount == 3);
    CHECK(load.m_pBeginArgInfo[0].m_dtType == (lib.m_nMajorVersion == 1 ? 1u : 0x10001u));
    CHECK(!std::strcmp(lib.m_pDataType[10].m_szName, "按钮"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[213].m_szName, "载入图片"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[214].m_szName, "卸载图片"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[329].m_szName, "画图片"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[138].m_szName, "改变驱动器"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[422].m_szName, "取文本注册项"));
    CHECK(!std::strcmp(lib.m_pBeginCmdInfo[427].m_szName, "注册项是否存在"));
    CHECK(HasFlag(lib.m_pBeginCmdInfo[427].m_wState, cmd_os(OsFlag::Windows)));
    CHECK(!HasFlag(lib.m_pBeginCmdInfo[427].m_wState, cmd_os(OsFlag::Linux)));
    auto& printer = lib.m_pDataType[32];
    CHECK(printer.m_nCmdCount > 0);
    auto end = printer.m_pnCmdsIndex + printer.m_nCmdCount;
    CHECK(std::find(printer.m_pnCmdsIndex, end, 329) != end);
}

static constexpr uint32_t form = 0x52000001, window = 0x06000001, button = 0x16010001;
static int clicks = 0;
static void __cdecl onClick(uint32_t argc, void*, void*) {
    CHECK(argc == 0);
    ++clicks;
}

struct Data : std::vector<uint8_t> {
    void word(uint32_t n) {
        for (unsigned i = 0; i < 32; i += 8) push_back(static_cast<uint8_t>(n >> i));
    }
    void words(std::initializer_list<uint32_t> ns) { for (auto n : ns) word(n); }
    void append(const Data& bytes) { insert(end(), bytes.begin(), bytes.end()); }
};

Data archive() {
    // Win32 lives at library index 2. A hole at index 1 catches accidental fixed slots.
    Data records;
    std::vector<uint32_t> types{0x30001, 0x3000b};
#ifdef ERT_EXTENSIONS
    types.insert(types.end(), std::begin(ExtensionSet::types), std::end(ExtensionSet::types));
#endif
    Data ids, offsets;
    for (uint32_t i = 0; i < types.size(); ++i) {
        const bool child = i != 0;
        Data unit;
        unit.words({types[i], 0, 0, 0, 0, 0});
        unit.insert(unit.end(), {uint8_t('a' + i), 0, 0});
        unit.words({0, 10, 20, child ? 90u : 300u, child ? 28u : 200u, 0, child ? window : 0u, 0, 0});
        unit.push_back(0);
        unit.words({0, child ? 1u : 0u, 0, i == 1 ? 1u : 0u});
        if (i == 1) unit.words({0, 16}); // click adapter at codeBase + 16
        unit.resize(unit.size() + 20);
        ids.word(child ? button + i - 1 : window);
        offsets.word(static_cast<uint32_t>(records.size()));
        records.word(static_cast<uint32_t>(unit.size()));
        records.append(unit);
    }
#ifdef ERT_EXTENSIONS
    Data menu;
    menu.words({0x30003, 0, 0, 0, 0, 0});
    menu.insert(menu.end(), {'m', 0, 0});
    menu.words({0, 0, 0});
    menu.insert(menu.end(), {'F', 'i', 'l', 'e', 0});
    menu.resize(menu.size() + 20);
    ids.word(ExtensionSet::menu_id);
    offsets.word(static_cast<uint32_t>(records.size()));
    records.word(static_cast<uint32_t>(menu.size()));
    records.append(menu);
#endif
    Data data;
    data.words({8, form, 0, 0, 0x19000001, 0, 0, static_cast<uint32_t>(ids.size() / 4),
                static_cast<uint32_t>(records.size() + ids.size() + offsets.size())});
    data.append(ids);
    data.append(offsets);
    data.append(records);
    return data;
}

struct Windows { int count = 0; HWND button = nullptr; };
BOOL CALLBACK visit(HWND h, LPARAM p) {
    auto& w = *reinterpret_cast<Windows*>(p);
    ++w.count;
    if (HWND b = GetDlgItem(h, 100)) w.button = b;
    return TRUE;
}
Windows currentWindows() {
    Windows w;
    EnumThreadWindows(GetCurrentThreadId(), visit, reinterpret_cast<LPARAM>(&w));
    return w;
}

void exercise(const EasyDynamicRuntimeApi* api, const EasyDynamicAppConfig& cfg) {
    for (int pass = 1; pass <= 2; ++pass) {
        CHECK(api->configureApp(&cfg));
        api->initUserProgram();
        CHECK(host);
        auto printer = edk::runtime::printer_service(host(edk::runtime::query_printer_service, 0, 0));
        CHECK(printer);
        checkPrinter(*static_cast<const lib_info*>(cfg.libraries[2]), *printer);
        api->loadBeginWin(form);
        HWND control = currentWindows().button;
        CHECK(control && IsWindow(control));
        CHECK(api->readProperty(form, button, 2, 0) == 90);
        api->writeProperty(form, button, 2, 0, 111, 0);
        CHECK(api->readProperty(form, button, 2, 0) == 111);
        SendMessageW(control, BM_CLICK, 0, 0);
        CHECK(clicks == pass);
#ifdef ERT_EXTENSIONS
        ExtensionSet::verify(cfg, GetAncestor(control, GA_ROOT), host);
#endif
        api->shutdownUserProgram();
        api->shutdownUserProgram();
        CHECK(!IsWindow(control));
        CHECK(!host(edk::runtime::query_printer_service, 0, 0));
    }
}

#ifdef ERT_STATIC
struct StaticInfo {
    uint32_t mode = 3, dll = 0, initialId = 0;
    const void* code = nullptr;
    const void* constData = nullptr;
    uint32_t constSize = 0;
    const void* forms = nullptr;
    uint32_t formsSize = 0;
    int count = 0;
    void* const* libs = nullptr;
    uint32_t dlls = 0;
    const char** files = nullptr;
    const char** commands = nullptr;
};
extern "C" {
    const lib_info* win32_static_lib_info();
    void krnl_SetStaticEAppInfo(const StaticInfo*);
    void krnl_InitUserProgram();
    void krnl_ShutdownUserProgram();
    void krnl_MLoadBeginWin(uint32_t);
    int64_t krnl_MReadProperty(uint32_t, uint32_t, int32_t, int32_t);
    void krnl_MWriteProperty(uint32_t, uint32_t, int32_t, int32_t, uint32_t, uint32_t);
}

int main() {
    auto win32 = win32_static_lib_info();
    CHECK(win32);
    checkWindows(*win32);
    std::vector<void*> libraries{nullptr, nullptr, const_cast<lib_info*>(win32), &observer};
#ifdef ERT_EXTENSIONS
    ExtensionSet extensions(libraries, nullptr);
#endif
    auto forms = archive();
    EasyDynamicAppConfig cfg{};
    cfg.libraryCount = static_cast<uint32_t>(libraries.size());
    cfg.libraries = libraries.data();
    cfg.formsData = forms.data();
    cfg.formsSize = static_cast<uint32_t>(forms.size());
    cfg.codeBase = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(onClick) - 16);
    EasyDynamicRuntimeApi api{};
    api.configureApp = [](const EasyDynamicAppConfig* cfg) {
        StaticInfo info;
        info.code = cfg->codeBase;
        info.forms = cfg->formsData;
        info.formsSize = cfg->formsSize;
        info.libs = cfg->libraries;
        info.count = cfg->libraryCount;
        krnl_SetStaticEAppInfo(&info);
        return 1;
    };
    api.initUserProgram = krnl_InitUserProgram;
    api.shutdownUserProgram = krnl_ShutdownUserProgram;
    api.loadBeginWin = krnl_MLoadBeginWin;
    api.readProperty = krnl_MReadProperty;
    api.writeProperty = krnl_MWriteProperty;
    exercise(&api, cfg);
    std::printf("STATIC PASS bitness=%zu clicks=%d\n", 8 * sizeof(void*), clicks);
    return 0;
}
#else
int wmain(int argc, wchar_t** argv) {
#ifdef ERT_EXTENSIONS
    CHECK(argc == 2 || argc == 7 || (argc == 3 && !std::wcscmp(argv[2], L"--missing")));
#else
    CHECK(argc == 2 || argc == 3);
#endif
    Library core(argv[1]);
    auto& c = *core.info;
    CHECK(c.m_nCmdCount > 427 && c.m_nDataTypeCount > 32);
    if (!std::strcmp(c.m_szGuid, "d09f2340818511d396f6aaf844c7e325")) {
        checkWindows(c);
        checkPrinter(c, edk::runtime::legacy_printer_service(&c));
        return 0;
    }
    CHECK(!std::strcmp(c.m_szGuid, "87258059a3ac402492c639ed2c6c1fa3"));
    CHECK(c.m_nMajorVersion == 1 && c.m_nMinorVersion == 0);
    CHECK(!GetModuleHandleW(L"krnln.fne"));
    for (auto id : {138, 186, 187, 188, 189, 190, 207, 213, 214, 329, 422, 423, 424, 425, 426, 427, 556, 557, 558}) {
        auto& cmd = c.m_pBeginCmdInfo[id];
        CHECK(cmd.is_hidden() && cmd.is_error() && !*cmd.m_szName);
    }
    for (int i = 0; i < c.m_nCmdCount; ++i) {
        if (!*c.m_pBeginCmdInfo[i].m_szName) continue;
        if (i >= 688 && i <= 692) continue; // cross-platform LLVM compiler intrinsics
        CHECK(HasFlag(c.m_pBeginCmdInfo[i].m_wState, cmd_os(OsFlag::Linux)));
    }
    for (int i = 0; i < c.m_nDataTypeCount; ++i)
        CHECK(!HasFlag(c.m_pDataType[i].m_dwState, DataTypeState::WindowUnit));
    auto apiFn = reinterpret_cast<EasyGetDynamicRuntimeApiFn>(GetProcAddress(core.module, EASY_DYNAMIC_API_EXPORT_NAME));
    CHECK(apiFn);
    auto api = apiFn();
    CHECK(api && api->abiVersion == EASY_DYNAMIC_RUNTIME_ABI_VERSION);
    CHECK(api->structSize >= sizeof(EasyDynamicRuntimeApi));
    std::vector<void*> libraries{const_cast<lib_info*>(&c), nullptr, nullptr, &observer};
    EasyDynamicAppConfig cfg{};
    cfg.structSize = sizeof(cfg);
    cfg.flags = EASY_DYNAMIC_FLAG_CONSOLE | EASY_DYNAMIC_FLAG_UTF8_RUNTIME;
    cfg.libraryCount = 1;
    cfg.libraries = libraries.data();
    int before = currentWindows().count;
    CHECK(api->configureApp(&cfg));
    api->initUserProgram();
    CHECK(currentWindows().count == before);
    if (argc == 3 && !std::wcscmp(argv[2], L"--missing")) {
        api->loadBeginWin(form); // must report a runtime error and exit with -1
        return 1;
    }
    auto data = static_cast<uint8_t*>(api->mallocMem(32));
    CHECK(data);
    data[31] = 0x5a;
    auto grown = static_cast<uint8_t*>(api->reallocMem(data, 4096));
    CHECK(grown && grown[31] == 0x5a);
    api->freeMem(grown);
    api->shutdownUserProgram();
    CHECK(currentWindows().count == before);
    if (argc >= 3) {
        Library win32(argv[2]);
        CHECK(!std::strcmp(win32.info->m_szGuid, "207b557719734aceb6554da832b44d7e"));
        checkWindows(*win32.info);
        // Registry commands belong to Win32 and run without creating any window host.
        char value[] = R"(SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProductName)";
        mdata_inf args[2]{}, result{};
        args[0].m_dtDataType = sdt_int;
        args[0].m_int = 4;
        args[1].m_dtDataType = sdt_text;
        args[1].m_pText = value;
        win32.info->m_pCmdsFunc[427](&result, 2, args);
        CHECK(result.m_bool);
        CHECK(currentWindows().count == before);
        libraries[2] = const_cast<lib_info*>(win32.info);
#ifdef ERT_EXTENSIONS
        ExtensionSet extensions(libraries, argv + 3);
#endif
        auto forms = archive();
        cfg.libraryCount = static_cast<uint32_t>(libraries.size());
        cfg.libraries = libraries.data();
        cfg.formsData = forms.data();
        cfg.formsSize = static_cast<uint32_t>(forms.size());
        cfg.codeBase = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(onClick) - 16);
        exercise(api, cfg);
    }
    CHECK(!GetModuleHandleW(L"krnln.fne"));
    std::printf("PASS bitness=%zu clicks=%d\n", 8 * sizeof(void*), clicks);
    return 0;
}
#endif
