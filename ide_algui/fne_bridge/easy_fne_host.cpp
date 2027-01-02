// 独立 32/64 位 .fne 设计器与支持库沙盒宿主：薄入口点与 NamedPipe RPC 派发循环

#include "fne_host_internal.hpp"

#include <objbase.h>
#include <shellapi.h>

#include <chrono>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

static_assert(sizeof(void*) == 4 || sizeof(void*) == 8,
              "easy_fne_host must be compiled as 32-bit x86 or 64-bit x64");

namespace easycore_ide::fne_host {

// 管道每次只有一个未决操作。仅在等下一条请求时调度窗口消息，避免嵌套执行 RPC。
bool read_exact(HANDLE h, void* buf, size_t n, FrameWatch* watch) {
    auto* p = static_cast<uint8_t*>(buf);
    size_t got = 0;
    while (got < n) {
        DWORD chunk = 0;
        OVERLAPPED io{};
        if (!::ReadFile(h, p + got, static_cast<DWORD>(n - got), &chunk, &io)) {
            if (::GetLastError() != ERROR_IO_PENDING) return false;
            while (watch) {
                const DWORD result = ::MsgWaitForMultipleObjectsEx(
                    1, &h, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (result == WAIT_OBJECT_0) break;
                if (result != WAIT_OBJECT_0 + 1) {
                    ::CancelIoEx(h, &io);
                    ::GetOverlappedResult(h, &io, &chunk, TRUE);
                    return false;
                }
                if (pump_messages_brief(watch->root)) watch->painted();
            }
            if (!::GetOverlappedResult(h, &io, &chunk, TRUE)) return false;
        }
        if (!chunk) return false;
        got += chunk;
    }
    return true;
}

bool write_exact(HANDLE h, const void* buf, size_t n) {
    const auto* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < n) {
        DWORD chunk = 0;
        OVERLAPPED io{};
        if (!::WriteFile(h, p + sent, static_cast<DWORD>(n - sent), &chunk, &io) &&
            (::GetLastError() != ERROR_IO_PENDING || !::GetOverlappedResult(h, &io, &chunk, TRUE))) return false;
        if (!chunk) return false;
        sent += chunk;
    }
    return true;
}

bool send_reply(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status,
                uint32_t server_us, const void* payload, uint32_t payload_bytes) {
    fb::RpcReplyHeader rh{fb::kRpcMagic, op, seq, status, server_us, payload_bytes};
    if (!write_exact(pipe, &rh, sizeof(rh))) return false;
    if (payload_bytes > 0 && payload && !write_exact(pipe, payload, payload_bytes)) return false;
    return true;
}

bool send_error(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status, uint32_t us, std::string_view msg) {
    return send_reply(pipe, op, seq, status, us, msg.data(), static_cast<uint32_t>(msg.size()));
}

} // namespace easycore_ide::fne_host

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR, int) {
    using namespace easycore_ide::fne_host;
    using easycore_ide::fne_bridge::RpcOp;

    // 禁用崩溃弹窗，保证发生第三方 .fne 内存异常时立即退出由 64 位宿主秒级自愈
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES |
                                          ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS};
    ::InitCommonControlsEx(&icc);

    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    std::wstring pipe_name;
    std::wstring shm_name;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--pipe") == 0 && i + 1 < argc) pipe_name = argv[++i];
        else if (std::wcscmp(argv[i], L"--shm") == 0 && i + 1 < argc) shm_name = argv[++i];
        else if (std::wcscmp(argv[i], L"--staged-exe-dir") == 0) g_staged_exe_dir = true;
    }
    if (argv) ::LocalFree(argv);
    if (pipe_name.empty() || shm_name.empty()) return 2;

    WNDCLASSW wc{};
    wc.lpfnWndProc = &offscreen_form_host_wndproc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"EasyCoreFneOffscreenHost";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    ::RegisterClassW(&wc);

    WNDCLASSW pwc{};
    pwc.style = CS_HREDRAW | CS_VREDRAW;
    pwc.lpfnWndProc = &missing_unit_placeholder_wndproc;
    pwc.hInstance = hinst;
    pwc.lpszClassName = kMissingUnitPlaceholderClass;
    pwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    ::RegisterClassW(&pwc);

    HANDLE shm = ::OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, shm_name.c_str());
    if (!shm) return 3;
    auto* shm_base = static_cast<uint8_t*>(::MapViewOfFile(shm, FILE_MAP_ALL_ACCESS, 0, 0, fb::kShmMaxBytes));
    if (!shm_base) { ::CloseHandle(shm); return 4; }

    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 100; ++tries) {
        pipe = ::CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        ::Sleep(10);
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        ::UnmapViewOfFile(shm_base);
        ::CloseHandle(shm);
        return 5;
    }

    ServerState state;
    state.hinst = hinst;
    state.shm_base = shm_base;
    g_server_state = &state;
    ensure_host_main_proxy_window(hinst);
    std::vector<uint8_t> req_buf;
    fb::WireWriter rep;
    bool running = true;

    while (running) {
        fb::RpcRequestHeader hdr{};
        if (!read_exact(pipe, &hdr, sizeof(hdr), &state.watch)) break;
        if (hdr.magic != fb::kRpcMagic || hdr.payload_bytes > 16u * 1024u * 1024u) break;
        req_buf.resize(hdr.payload_bytes);
        if (hdr.payload_bytes > 0 && !read_exact(pipe, req_buf.data(), hdr.payload_bytes)) break;

        fb::WireReader rd(req_buf.data(), req_buf.size());
        rep.clear();
        RpcContext ctx{pipe, hdr, rd, rep, state, std::chrono::steady_clock::now()};

        switch (static_cast<RpcOp>(hdr.op)) {
            case RpcOp::Ping:
                rep.u32(kHostBitness);
                rep.u32(::GetCurrentProcessId());
                ctx.ok();
                break;
            case RpcOp::LoadCore:
                handle_load_core(ctx);
                break;
            case RpcOp::ProbeLibrary:
                handle_probe_library(ctx);
                break;
            case RpcOp::ProbeMetaJson:
                handle_probe_meta_json(ctx);
                break;
            case RpcOp::LoadLibrarySlot:
                handle_load_library_slot(ctx);
                break;
            case RpcOp::UnloadLibrarySlot:
                handle_unload_library_slot(ctx);
                break;
            case RpcOp::CreateDemoForm:
                handle_create_demo_form(ctx);
                break;
            case RpcOp::SetFormMenus:
                handle_set_form_menus(ctx);
                break;
            case RpcOp::LoadForm:
                handle_load_form(ctx);
                break;
            case RpcOp::SyncForm:
                handle_sync_form(ctx);
                break;
            case RpcOp::DestroyForm: {
                const uint32_t form_id = rd.u32();
                if (!form_id || form_id == state.watch.form_id) state.watch = {};
                if (form_id == 0) state.clear_forms();
                else state.erase_form(form_id);
                ctx.ok_empty();
                break;
            }
            case RpcOp::AddUnit:
                handle_add_unit(ctx);
                break;
            case RpcOp::AddUnitWithData:
                handle_add_unit_with_data(ctx);
                break;
            case RpcOp::RemoveUnit:
                handle_remove_unit(ctx);
                break;
            case RpcOp::RemoveUnitsBatch:
                handle_remove_units_batch(ctx);
                break;
            case RpcOp::MoveUnit:
                handle_move_unit(ctx);
                break;
            case RpcOp::MoveUnitsBatch:
                handle_move_units_batch(ctx);
                break;
            case RpcOp::SetUnitsZOrder:
                handle_set_units_zorder(ctx);
                break;
            case RpcOp::ExportSnapshot:
                handle_export_snapshot(ctx);
                break;
            case RpcOp::ReadProperties:
                handle_read_properties(ctx);
                break;
            case RpcOp::ReadPropertiesBatch:
                handle_read_properties_batch(ctx);
                break;
            case RpcOp::ExportDslSnapshot:
                handle_export_dsl_snapshot(ctx);
                break;
            case RpcOp::SetProperty:
                handle_set_property(ctx);
                break;
            case RpcOp::SetPropertyBlob:
                handle_set_property_blob(ctx);
                break;
            case RpcOp::InvokeCustomize:
                handle_invoke_customize(ctx);
                break;
            case RpcOp::ClickTabHeader:
                handle_click_tab_header(ctx);
                break;
            case RpcOp::ConvertUnitProperties:
                handle_convert_unit_properties(ctx);
                break;
            case RpcOp::RenderForm:
                handle_render_form(ctx);
                break;
            case RpcOp::SimulateCrash: {
                volatile int* boom = nullptr;
                *boom = 0xDEAD;
                break;
            }
            case RpcOp::ExportSdkMeta:
                handle_export_sdk_meta(ctx);
                break;
            case RpcOp::Shutdown:
                ctx.ok_empty();
                running = false;
                break;
            default:
                ctx.err(-99, "未知 RPC 指令");
                break;
        }
    }

    g_server_state = nullptr;
    state.clear_forms();
    destroy_host_main_proxy_window();
    cleanup_all_libraries();
    cleanup_staged_lib_cwds();
    ::CloseHandle(pipe);
    ::UnmapViewOfFile(shm_base);
    ::CloseHandle(shm);
    ::CoUninitialize();
    return 0;
}
