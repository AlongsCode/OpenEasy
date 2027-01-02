#pragma once
// Included by ert_basic_test.cpp only when the optional Win32 libraries are built.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <edk/window_service.hpp>
#include <edk/dynamic_runtime_abi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#define ERT_EXT_CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "line %d: %s failed, Win32 %lu\n", __LINE__, #condition, GetLastError()); \
    std::exit(1); } } while (0)

#ifdef ERT_STATIC
extern "C" {
#define SUPPORT_ABI(stem, component) \
    edk::abi::notify_ret_t __stdcall stem##_ProcessNotifyLib(edk::abi::NotifyLib, edk::abi::notify_param_t, edk::abi::notify_param_t); \
    edk::abi::pfn_interface_t __stdcall stem##_GetInterface_##component(edk::abi::InterfaceId)
    SUPPORT_ABI(egrid, EGrid);
    SUPPORT_ABI(echartbar, PieChart);
    SUPPORT_ABI(extmenu, SupperMenu);
    SUPPORT_ABI(iext, ListView);
#undef SUPPORT_ABI
    void __cdecl iext_fnLVInsert(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*);
    void __cdecl egrid_fnPrintTo(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*);
    void __cdecl echartbar_fnPiePrint(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*);
}
#endif

template <typename LibraryT = void>
struct ExtensionSetT {
    // Actual library indexes 4..7. Select EGrid, PieChart, SupperMenu and ListView.
    static constexpr uint32_t form_id = 0x52000001;
    static constexpr uint32_t base_button_id = 0x16010001;
    static constexpr uint32_t types[]{0x50001, 0x60002, 0x70001, 0x80004};
    static constexpr const char* guids[]{
        "0B4337DA651B4b619ACF61334A7E8B47", "9A3F84D7FDEB4a0486F2711D5104B7F7",
        "9909FBB013704cfa8FE7E739DB7172DE", "27bb20fdd3e145e4bee3db39ddd6e64c"};
#ifdef ERT_STATIC
    edk::abi::lib_info libs[4]{};
    edk::abi::lib_data_type_info components[4][4]{};
#else
    std::unique_ptr<LibraryT> modules[4];
#endif

    ExtensionSetT(std::vector<void*>& loaded, [[maybe_unused]] wchar_t** paths) {
        using namespace edk::abi;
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
            modules[i] = std::make_unique<LibraryT>(paths[i]);
            const auto& lib = *modules[i]->info;
            ERT_EXT_CHECK(!_stricmp(lib.m_szGuid, guids[i]));
            ERT_EXT_CHECK(lib.m_nRqSysKrnlLibMajorVer == 1 && lib.m_nRqSysKrnlLibMinorVer == 0);
            ERT_EXT_CHECK(lib.m_nDataTypeCount > index && lib.m_pDataType[index].m_pfnGetInterface);
#endif
            loaded.push_back(const_cast<lib_info*>(&lib));
        }
    }

    // Use a non-existent printer and a recording service. No OS print job is submitted.
    static constexpr uint32_t menu_id = 0x26000001, printer = 0x1601ffff;
    static inline edk::abi::pfn_notify_sys_t host_notify = nullptr;
    static inline int selections;
    static inline int images, drawings, unloaded, starts, ends;
    static void __cdecl load(edk::abi::mdata_inf* ret, int n, edk::abi::mdata_inf* args) {
        ERT_EXT_CHECK(n == 1 && args->m_pBin);
        ret->m_intptr = 42;
        ++images;
    }
    static void __cdecl unload(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*) { ++unloaded; }
    static void __cdecl draw(edk::abi::mdata_inf*, int n, edk::abi::mdata_inf* args) {
        ERT_EXT_CHECK(n > 1 && args->m_dtDataType == 0x30021 && args[1].m_intptr == 42);
        ++drawings;
    }
    static void __cdecl start(edk::abi::mdata_inf* ret, int, edk::abi::mdata_inf* args) {
        ERT_EXT_CHECK(args->m_dtDataType == 0x30021);
        ret->m_bool = 1;
        ++starts;
    }
    static void __cdecl finish(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*) { ++ends; }
    static void __cdecl next(edk::abi::mdata_inf*, int, edk::abi::mdata_inf*) {}
    static edk::abi::notify_ret_t __stdcall route(
        edk::abi::NotifySys msg,
        edk::abi::notify_param_t p1,
        edk::abi::notify_param_t p2) {
        using namespace edk::abi;
        static const edk::runtime::PrinterService table{
            sizeof(edk::runtime::PrinterService), 1, load, unload, draw, start, finish, next};
        if (msg == edk::runtime::query_printer_service) return NotifyPtr(&table);
        if (msg == NotifySys::NrsGetUnitDataType && p1 == form_id && p2 == printer) return 0x30021;
        if (msg == NotifySys::NrsEventNotify2) {
            const auto& e = *reinterpret_cast<const event_notify2*>(p1);
            if (e.m_dwUnitId == base_button_id + 3 && e.m_nEventIndex == 0) {
                ERT_EXT_CHECK(e.m_nArgCount == 1 && e.m_arg[0].m_inf.m_dtDataType == 0x30003);
                ERT_EXT_CHECK(e.m_arg[0].m_inf.m_unit.unit_id == menu_id);
                ++selections;
            }
        }
        return host_notify(msg, p1, p2);
    }
    static void verify(const EasyDynamicAppConfig& cfg, HWND top_hwnd, edk::abi::pfn_notify_sys_t host_fn) {
        using namespace edk::abi;
        host_notify = host_fn;
        for (unsigned i = 0; i < 4; ++i) {
            ERT_EXT_CHECK(host_fn(NotifySys::NrsGetUnitDataType, form_id, base_button_id + 1 + i) == types[i]);
            ERT_EXT_CHECK(host_fn(NotifySys::NrsGetUnitPtr, form_id, base_button_id + 1 + i));
        }
        for (int i = 0; i < 2; ++i) {
            auto& lib = *static_cast<const lib_info*>(cfg.libraries[4 + i]);
#ifdef ERT_STATIC
            auto print = i == 0 ? egrid_fnPrintTo : echartbar_fnPiePrint;
#else
            int index = i == 0 ? 60 : 1;
            ERT_EXT_CHECK(lib.m_nCmdCount > index && lib.m_pBeginCmdInfo[index].m_nArgCount > 0);
            ERT_EXT_CHECK(lib.m_pBeginCmdInfo[index].m_pBeginArgInfo[0].m_dtType == 0x10021);
            auto print = lib.m_pCmdsFunc[index];
#endif
            mdata_inf args[2]{}, ret{};
            args[0].m_dtDataType = types[i];
            args[0].m_unit = {form_id, base_button_id + 1 + static_cast<uint32_t>(i)};
            args[1].m_dtDataType = 0x30021;
            args[1].m_unit = {form_id, printer};
            lib.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(route), 0);
            int before = drawings;
            print(&ret, 2, args);
            lib.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(host_fn), 0);
            ERT_EXT_CHECK(drawings > before && drawings == images && drawings == unloaded);
        }
        ERT_EXT_CHECK(starts && starts == ends);
        auto& menu = *static_cast<const lib_info*>(cfg.libraries[6]);
        auto bar = GetMenu(top_hwnd);
        ERT_EXT_CHECK(bar);
        int before = selections;
        menu.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(route), 0);
        SendMessageW(top_hwnd, WM_MENUSELECT, MAKEWPARAM(20000, 0), reinterpret_cast<LPARAM>(bar));
        menu.m_pfnNotify(NotifyLib::SysNotifyFunction, reinterpret_cast<uintptr_t>(host_fn), 0);
        ERT_EXT_CHECK(selections == before + 1);

        auto list = host_fn(NotifySys::NrsGetUnitPtr, form_id, base_button_id + 4);
        HWND hwnd = reinterpret_cast<HWND>(host_fn(NotifySys::NasGetHwndOfCwndObject, list, 0));
        ERT_EXT_CHECK(IsWindow(hwnd));
        int count = ListView_GetItemCount(hwnd);
#ifdef ERT_STATIC
        auto insert = iext_fnLVInsert;
#else
        const auto& iext = *static_cast<const lib_info*>(cfg.libraries[7]);
        ERT_EXT_CHECK(iext.m_nCmdCount > 64);
        auto insert = iext.m_pCmdsFunc[64];
#endif
        char text[] = "测试行";
        mdata_inf row[3]{}, index{};
        row[0].m_dtDataType = types[3];
        row[0].m_unit = {form_id, base_button_id + 4};
        row[1].m_dtDataType = sdt_int;
        row[1].m_int = -1;
        row[2].m_dtDataType = sdt_text;
        row[2].m_pText = text;
        insert(&index, 3, row);
        ERT_EXT_CHECK(index.m_int == count && ListView_GetItemCount(hwnd) == count + 1);
        std::printf("W04 units=4 images=%d drawings=%d unloaded=%d\n", images, drawings, unloaded);
    }
};

#undef ERT_EXT_CHECK
