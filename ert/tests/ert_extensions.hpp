// Included by ert_smoke.cpp only when the optional Win32 libraries are built.
#include <memory>
#include <commctrl.h>
#ifdef ERT_STATIC
extern "C" {
#define SUPPORT_ABI(stem, component) \
    notify_ret_t __stdcall stem##_ProcessNotifyLib(NotifyLib, notify_param_t, notify_param_t); \
    pfn_interface_t __stdcall stem##_GetInterface_##component(InterfaceId)
    SUPPORT_ABI(egrid, EGrid);
    SUPPORT_ABI(echartbar, PieChart);
    SUPPORT_ABI(extmenu, SupperMenu);
    SUPPORT_ABI(iext, ListView);
#undef SUPPORT_ABI
    void __cdecl iext_fnLVInsert(mdata_inf*, int, mdata_inf*);
    void __cdecl egrid_fnPrintTo(mdata_inf*, int, mdata_inf*);
    void __cdecl echartbar_fnPiePrint(mdata_inf*, int, mdata_inf*);
}
#endif

struct ExtensionSet {
    // Actual library indexes 4..7. Select EGrid, PieChart, SupperMenu and ListView.
    static constexpr uint32_t types[]{0x50001, 0x60002, 0x70001, 0x80004};
    static constexpr const char* guids[]{
        "0B4337DA651B4b619ACF61334A7E8B47", "9A3F84D7FDEB4a0486F2711D5104B7F7",
        "9909FBB013704cfa8FE7E739DB7172DE", "27bb20fdd3e145e4bee3db39ddd6e64c"};
#ifdef ERT_STATIC
    lib_info libs[4]{};
    lib_data_type_info components[4][4]{};
#else
    std::unique_ptr<Library> modules[4];
#endif

    ExtensionSet(std::vector<void*>& loaded, wchar_t** paths) {
#ifdef ERT_STATIC
        pfn_notify_lib_t notify[]{egrid_ProcessNotifyLib, echartbar_ProcessNotifyLib,
                                 extmenu_ProcessNotifyLib, iext_ProcessNotifyLib};
        pfn_get_interface_t get[]{egrid_GetInterface_EGrid, echartbar_GetInterface_PieChart,
                                  extmenu_GetInterface_SupperMenu, iext_GetInterface_ListView};
#endif
        for (int i = 0; i < 4; ++i) {
            int index = (types[i] & 0xffff) - 1;
#ifdef ERT_STATIC
            auto& lib = libs[i];
            lib.m_szGuid = guids[i];
            lib.m_pfnNotify = notify[i];
            lib.m_nDataTypeCount = index + 1;
            lib.m_pDataType = components[i];
            components[i][index].m_pfnGetInterface = get[i];
            components[i][index].m_dwState = DataTypeState::WindowUnit;
            if (i == 2) components[i][index].m_dwState = DataTypeState::WindowUnit | DataTypeState::FunctionProvider;
#else
            modules[i] = std::make_unique<Library>(paths[i]);
            const auto& lib = *modules[i]->info;
            CHECK(!_stricmp(lib.m_szGuid, guids[i]));
            CHECK(lib.m_nRqSysKrnlLibMajorVer == 1 && lib.m_nRqSysKrnlLibMinorVer == 0);
            CHECK(lib.m_nDataTypeCount > index && lib.m_pDataType[index].m_pfnGetInterface);
#endif
            loaded.push_back(const_cast<lib_info*>(&lib));
        }
    }

    // Use a non-existent printer and a recording service. No OS print job is submitted.
    static constexpr uint32_t menu_id = 0x26000001, printer = 0x1601ffff;
    static inline int selections;
    static inline int images, drawings, unloaded, starts, ends;
    static void __cdecl load(mdata_inf* ret, int n, mdata_inf* args) {
        CHECK(n == 1 && args->m_pBin);
        ret->m_intptr = 42;
        ++images;
    }
    static void __cdecl unload(mdata_inf*, int, mdata_inf*) { ++unloaded; }
    static void __cdecl draw(mdata_inf*, int n, mdata_inf* args) {
        CHECK(n > 1 && args->m_dtDataType == 0x30021 && args[1].m_intptr == 42);
        ++drawings;
    }
    static void __cdecl start(mdata_inf* ret, int, mdata_inf* args) {
        CHECK(args->m_dtDataType == 0x30021);
        ret->m_bool = 1;
        ++starts;
    }
    static void __cdecl finish(mdata_inf*, int, mdata_inf*) { ++ends; }
    static void __cdecl next(mdata_inf*, int, mdata_inf*) {}
    static notify_ret_t __stdcall route(NotifySys msg, notify_param_t p1, notify_param_t p2) {
        static const edk::runtime::PrinterService table{
            sizeof(edk::runtime::PrinterService), 1, load, unload, draw, start, finish, next};
        if (msg == edk::runtime::query_printer_service) return NotifyPtr(&table);
        if (msg == NotifySys::NrsGetUnitDataType && p1 == form && p2 == printer) return 0x30021;
        if (msg == NotifySys::NrsEventNotify2) {
            const auto& e = *reinterpret_cast<const event_notify2*>(p1);
            if (e.m_dwUnitId == button + 3 && e.m_nEventIndex == 0) {
                CHECK(e.m_nArgCount == 1 && e.m_arg[0].m_inf.m_dtDataType == 0x30003);
                CHECK(e.m_arg[0].m_inf.m_unit.unit_id == menu_id);
                ++selections;
            }
        }
        return host(msg, p1, p2);
    }
    static void verify(const EasyDynamicAppConfig& cfg, HWND window) {
        for (unsigned i = 0; i < 4; ++i) {
            CHECK(host(NotifySys::NrsGetUnitDataType, form, button + 1 + i) == types[i]);
            CHECK(host(NotifySys::NrsGetUnitPtr, form, button + 1 + i));
        }
        for (int i = 0; i < 2; ++i) {
            auto& lib = *static_cast<const lib_info*>(cfg.libraries[4 + i]);
#ifdef ERT_STATIC
            auto print = i == 0 ? egrid_fnPrintTo : echartbar_fnPiePrint;
#else
            int index = i == 0 ? 60 : 1;
            CHECK(lib.m_nCmdCount > index && lib.m_pBeginCmdInfo[index].m_nArgCount > 0);
            CHECK(lib.m_pBeginCmdInfo[index].m_pBeginArgInfo[0].m_dtType == 0x10021);
            auto print = lib.m_pCmdsFunc[index];
#endif
            mdata_inf args[2]{}, ret{};
            args[0].m_dtDataType = types[i];
            args[0].m_unit = {form, button + 1 + static_cast<uint32_t>(i)};
            args[1].m_dtDataType = 0x30021;
            args[1].m_unit = {form, printer};
            lib.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(route), 0);
            int before = drawings;
            print(&ret, 2, args);
            lib.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(host), 0);
            CHECK(drawings > before && drawings == images && drawings == unloaded);
        }
        CHECK(starts && starts == ends);
        auto& menu = *static_cast<const lib_info*>(cfg.libraries[6]);
        auto bar = GetMenu(window);
        CHECK(bar);
        int before = selections;
        menu.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(route), 0);
        SendMessageW(window, WM_MENUSELECT, MAKEWPARAM(20000, 0), reinterpret_cast<LPARAM>(bar));
        menu.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(host), 0);
        CHECK(selections == before + 1);

        auto list = host(NotifySys::NrsGetUnitPtr, form, button + 4);
        HWND hwnd = reinterpret_cast<HWND>(host(NotifySys::NasGetHwndOfCwndObject, list, 0));
        CHECK(IsWindow(hwnd));
        int count = ListView_GetItemCount(hwnd);
#ifdef ERT_STATIC
        auto insert = iext_fnLVInsert;
#else
        const auto& iext = *static_cast<const lib_info*>(cfg.libraries[7]);
        CHECK(iext.m_nCmdCount > 64);
        auto insert = iext.m_pCmdsFunc[64];
#endif
        char text[] = "测试行";
        mdata_inf row[3]{}, index{};
        row[0].m_dtDataType = types[3];
        row[0].m_unit = {form, button + 4};
        row[1].m_dtDataType = sdt_int;
        row[1].m_int = -1;
        row[2].m_dtDataType = sdt_text;
        row[2].m_pText = text;
        insert(&index, 3, row);
        CHECK(index.m_int == count && ListView_GetItemCount(hwnd) == count + 1);
        std::printf("W04 units=4 images=%d drawings=%d unloaded=%d\n", images, drawings, unloaded);
    }
};
