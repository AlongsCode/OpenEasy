#pragma once

#include "abi.hpp"

#if defined(_WIN32)
#define EDK_WINDOW_CALL __cdecl
#else
#define EDK_WINDOW_CALL
#endif
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace edk::runtime {

// ERT copies the table. Keep the provider loaded through a successful unregister.
// Registration, dispatch and shutdown are confined to the registering UI thread.
inline constexpr std::uint32_t window_service_version = 1;
// Call Win32.NotifyLib after SYS_NOTIFY_FUNCTION. Pass the loaded LibInfo* const*
// array in p1 and its element count in p2. A zero result means failure. Otherwise
// the result points to a stable WindowService. If registration fails after the
// query, the caller must invoke table->shutdown() before unloading the provider.
inline constexpr std::int32_t query_window_service = 0x45525401;

struct WindowService {
    std::uint32_t size = sizeof(WindowService);
    std::uint32_t version = window_service_version;
    abi::notify_ret_t (EDK_WINDOW_CALL *notify)(std::int32_t, abi::notify_param_t, abi::notify_param_t) = nullptr;
    std::int32_t (EDK_WINDOW_CALL *load_archive)(const std::uint8_t*, std::size_t, std::uintptr_t) = nullptr;
    void (EDK_WINDOW_CALL *load_begin_win)(std::uint32_t) = nullptr;
    void (EDK_WINDOW_CALL *message_loop)(std::int32_t) = nullptr;
    std::int64_t (EDK_WINDOW_CALL *read_property)(std::uint32_t, std::uint32_t, std::int32_t, std::int32_t) = nullptr;
    void (EDK_WINDOW_CALL *write_property)(std::uint32_t, std::uint32_t, std::int32_t, std::int32_t, std::uint64_t) = nullptr;
    void (EDK_WINDOW_CALL *shutdown)() = nullptr;
};
static_assert(std::is_standard_layout_v<WindowService>);
static_assert(offsetof(WindowService, notify) == 8);
static_assert(sizeof(WindowService) == 8 + 7 * sizeof(void*));

// Optional Win32 template operations, sent via NotifySys on the UI thread.
// instantiate_unit_tree(form_id, template_id) returns the new root unit ID.
// find_unit_copy(const abi::munit* root, template_id) returns its matching
// descendant's unit ID. Zero and nr_err are not valid results.
inline constexpr auto instantiate_unit_tree = static_cast<abi::NotifySys>(0x45525403);
inline constexpr auto find_unit_copy = static_cast<abi::NotifySys>(0x45525404);

// Optional printing service. The command pointers belong to the window
// provider and can be used only on its owner thread until shutdown.
inline constexpr auto query_printer_service = static_cast<abi::NotifySys>(0x45525402);
inline constexpr std::uint32_t printer_service_version = 1;

struct PrinterService {
    std::uint32_t size = sizeof(PrinterService);
    std::uint32_t version = printer_service_version;
    abi::pfn_execute_cmd_t load = nullptr;
    abi::pfn_execute_cmd_t unload = nullptr;
    abi::pfn_execute_cmd_t draw = nullptr;
    abi::pfn_execute_cmd_t start = nullptr;
    abi::pfn_execute_cmd_t finish = nullptr;
    abi::pfn_execute_cmd_t next = nullptr;
};
static_assert(sizeof(PrinterService) == 8 + 6 * sizeof(void*));

inline const PrinterService* printer_service(abi::notify_ret_t address) noexcept {
    if (address < 65536 || address == static_cast<abi::notify_ret_t>(-1)) return nullptr;
    auto* table = reinterpret_cast<const PrinterService*>(address);
    if (table->size < sizeof(PrinterService) || table->version != printer_service_version)
        return nullptr;
    return table;
}

// A pre-service host can still supply the commands by exported name. Require
// the legacy core identity before interpreting its metadata as a command table.
inline PrinterService legacy_printer_service(const abi::lib_info* lib) noexcept {
    PrinterService table;
    if (!lib || !lib->m_szGuid || std::strcmp(lib->m_szGuid, abi::kCoreLibraryGuid) ||
        !lib->m_pfnNotify || !lib->m_pCmdsFunc)
        return table;
    auto names = lib->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0);
    if (names < 65536 || names == static_cast<abi::notify_ret_t>(-1)) return table;
    auto symbols = reinterpret_cast<const char* const*>(names);
    for (int i = 0; i < lib->m_nCmdCount; ++i) {
        auto name = symbols[i];
        if (!name) continue;
        auto fn = lib->m_pCmdsFunc[i];
        if (!std::strcmp(name, "krnln_fnLoadPic")) table.load = fn;
        else if (!std::strcmp(name, "krnln_fnUnloadPic")) table.unload = fn;
        else if (!std::strcmp(name, "krnln_fnPrtDrawPic")) table.draw = fn;
        else if (!std::strcmp(name, "krnln_fnPrintStart")) table.start = fn;
        else if (!std::strcmp(name, "krnln_fnPrintEnd")) table.finish = fn;
        else if (!std::strcmp(name, "krnln_fnNewPage")) table.next = fn;
    }
    return table;
}

} // namespace edk::runtime

extern "C" {
std::int32_t EDK_WINDOW_CALL ert_register_window_service(const edk::runtime::WindowService* table);
std::int32_t EDK_WINDOW_CALL ert_unregister_window_service();
}

#undef EDK_WINDOW_CALL
