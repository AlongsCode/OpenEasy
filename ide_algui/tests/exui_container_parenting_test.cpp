// Standalone integration test driving easy_fne_host32.exe / easy_fne_host64.exe over its real
// named-pipe + shared-memory RPC bridge using exui_container_mock_fne.fne to verify:
// 1. host_notify_sys implements NrsGetUnitPtr, NrsGetAndCheckUnitPtr, NrsGetUnitDataType,
//    NrsGetPrgType, NrsGetWinformCount, NrsGetWinformHwnd (by index and by form_id), and NasIsEwin
//    during both AddUnit and LoadForm.
// 2. Children that initially attach to the root form in ITF_CREATE_UNIT (EXUI container drift)
//    are reparented via SetParent into their logical container and follow container moves.
// 3. Containers with internal sub-page wrapper HWNDs keep their internal parent chain intact
//    while sync_child_rects_from_hwnds maps coordinates relative to the logical parent container.
// 4. MoveUnit, MoveUnitsBatch, and SetProperty(left/top) dispatch WM_WINDOWPOSCHANGED + WM_MOVE
//    to descendant controls and keep screen coordinates in exact lockstep with moved containers.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../fne_bridge/fne_bridge_protocol.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

using namespace easycore_ide::fne_bridge;

namespace {

constexpr uint32_t kDtWindow          = 0x00010001u;
constexpr uint32_t kDtTabEx           = 0x00010002u;
constexpr uint32_t kDtBtnEx           = 0x00010003u;
constexpr uint32_t kDtPageContainerEx = 0x00010004u;
constexpr uint32_t kDtPageBtnEx       = 0x00010005u;
constexpr uint32_t kDtGroupEx         = 0x00010006u;

struct LiveUnitDto {
    uint32_t    id = 0;
    uint32_t    parent_id = 0;
    uint32_t    data_type = 0;
    std::string name;
    std::string type_name;
    int32_t     left = 0, top = 0, width = 0, height = 0;
};

struct HostClient {
    HANDLE              pipe = INVALID_HANDLE_VALUE;
    HANDLE              shm = nullptr;
    uint8_t*            shm_base = nullptr;
    PROCESS_INFORMATION pi{};
    uint32_t            seq = 1;

    ~HostClient() { close(); }

    static bool write_all(HANDLE h, const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        size_t done = 0;
        while (done < n) {
            DWORD w = 0;
            if (!::WriteFile(h, b + done, static_cast<DWORD>(n - done), &w, nullptr) || w == 0) return false;
            done += w;
        }
        return true;
    }

    static bool read_all(HANDLE h, void* p, size_t n) {
        auto* b = static_cast<uint8_t*>(p);
        size_t done = 0;
        while (done < n) {
            DWORD r = 0;
            if (!::ReadFile(h, b + done, static_cast<DWORD>(n - done), &r, nullptr) || r == 0) return false;
            done += r;
        }
        return true;
    }

    bool start(const std::wstring& host_exe) {
        const DWORD pid = ::GetCurrentProcessId();
        const DWORD tick = ::GetTickCount();
        const std::wstring suffix = std::to_wstring(pid) + L"_" + std::to_wstring(tick);
        const std::wstring pipe_name = L"\\\\.\\pipe\\EasyFneExuiTest_" + suffix;
        const std::wstring shm_name = L"Local\\EasyFneExuiTestShm_" + suffix;

        shm = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kShmMaxBytes, shm_name.c_str());
        if (!shm) return false;
        shm_base = static_cast<uint8_t*>(::MapViewOfFile(shm, FILE_MAP_ALL_ACCESS, 0, 0, kShmMaxBytes));
        if (!shm_base) return false;

        pipe = ::CreateNamedPipeW(
            pipe_name.c_str(), PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            1, 65536, 65536, 5000, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) return false;

        std::wstring cmd = L"\"" + host_exe + L"\" --pipe \"" + pipe_name + L"\" --shm \"" + shm_name + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        if (!::CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                              nullptr, nullptr, &si, &pi)) {
            return false;
        }
        if (!::ConnectNamedPipe(pipe, nullptr) && ::GetLastError() != ERROR_PIPE_CONNECTED) {
            return false;
        }
        return true;
    }

    bool call(RpcOp op, const WireWriter& req, std::vector<uint8_t>& out_payload, int32_t& out_status) {
        const uint32_t my_seq = seq++;
        RpcRequestHeader rh{kRpcMagic, static_cast<uint32_t>(op), my_seq, req.size()};
        if (!write_all(pipe, &rh, sizeof(rh))) return false;
        if (req.size() > 0 && !write_all(pipe, req.data(), req.size())) return false;
        RpcReplyHeader rep{};
        if (!read_all(pipe, &rep, sizeof(rep))) return false;
        if (rep.magic != kRpcMagic || rep.seq != my_seq) return false;
        out_status = rep.status;
        out_payload.resize(rep.payload_bytes);
        if (rep.payload_bytes > 0 && !read_all(pipe, out_payload.data(), rep.payload_bytes)) return false;
        return true;
    }

    void close() {
        if (pipe != INVALID_HANDLE_VALUE) {
            WireWriter empty;
            std::vector<uint8_t> rep;
            int32_t st = 0;
            (void)call(RpcOp::Shutdown, empty, rep, st);
            ::CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
        if (pi.hProcess) {
            ::WaitForSingleObject(pi.hProcess, 2000);
            ::TerminateProcess(pi.hProcess, 0);
            ::CloseHandle(pi.hProcess);
            pi.hProcess = nullptr;
        }
        if (pi.hThread) {
            ::CloseHandle(pi.hThread);
            pi.hThread = nullptr;
        }
        if (shm_base) {
            ::UnmapViewOfFile(shm_base);
            shm_base = nullptr;
        }
        if (shm) {
            ::CloseHandle(shm);
            shm = nullptr;
        }
    }
};

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

bool parse_live_units(const std::vector<uint8_t>& buf, std::vector<LiveUnitDto>& out_units) {
    WireReader rd(buf.data(), buf.size());
    (void)rd.u32(); // form_id
    (void)rd.i32(); // width
    (void)rd.i32(); // height
    const uint32_t n = rd.u32();
    out_units.clear();
    out_units.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        LiveUnitDto u;
        u.id = rd.u32();
        u.parent_id = rd.u32();
        u.data_type = rd.u32();
        u.name = rd.str();
        u.type_name = rd.str();
        u.left = rd.i32();
        u.top = rd.i32();
        u.width = rd.i32();
        u.height = rd.i32();
        out_units.push_back(std::move(u));
    }
    return rd.ok();
}

bool read_int_props(HostClient& cli, uint32_t form_id, uint32_t unit_index,
                    std::unordered_map<std::string, int32_t>& out_props) {
    WireWriter req;
    req.u32(form_id);
    req.u32(unit_index);
    std::vector<uint8_t> rep;
    int32_t st = -1;
    if (!cli.call(RpcOp::ReadProperties, req, rep, st) || st != 0) return false;
    WireReader rd(rep.data(), rep.size());
    const uint32_t n = rd.u32();
    out_props.clear();
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        (void)rd.i32(); // index
        (void)rd.u16(); // kind
        (void)rd.u16(); // state
        const std::string name = rd.str();
        (void)rd.str(); // desc
        const std::string val = rd.str();
        (void)rd.u32(); // color_argb
        const uint32_t cc = rd.u32();
        for (uint32_t k = 0; k < cc; ++k) (void)rd.str();
        const uint32_t cv = rd.u32();
        for (uint32_t k = 0; k < cv; ++k) (void)rd.i32();
        (void)rd.b();   // is_cust
        (void)rd.b();   // is_ro
        (void)rd.str(); // extra
        out_props[name] = std::atoi(val.c_str());
    }
    return rd.ok();
}

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* msg) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", msg);
    }
}

std::vector<uint8_t> make_hint_blob(uint32_t parent_id) {
    std::vector<uint8_t> b(4, 0);
    std::memcpy(b.data(), &parent_id, 4);
    return b;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <easy_fne_host.exe> <exui_container_mock.fne>\n", argv[0]);
        return 2;
    }
    const std::wstring host_exe = utf8_to_wide(argv[1]);
    const std::string mock_fne = argv[2];

    HostClient cli;
    if (!cli.start(host_exe)) {
        std::fprintf(stderr, "[FAIL] Failed to launch host process\n");
        return 1;
    }

    // 1. LoadCore
    {
        WireWriter req;
        req.str(mock_fne);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        const bool ok = cli.call(RpcOp::LoadCore, req, rep, st) && st == 0;
        check(ok, "LoadCore mock EXUI library succeeds");
        if (!ok) return 1;
    }

    // 2. Test AddUnitWithData flow: 选择夹EX -> 分组框EX -> 按钮EX (all escaping to root form on creation!)
    constexpr uint32_t kFormId1 = 0x52010011u;
    std::vector<LiveUnitDto> units;
    {
        WireWriter req;
        req.u32(kFormId1);
        req.i32(640);
        req.i32(480);
        req.str("AddUnitForm");
        req.b(true);
        req.i32(8);
        req.i32(8);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::CreateDemoForm, req, rep, st) && st == 0 && parse_live_units(rep, units),
              "CreateDemoForm succeeds");
    }

    auto add_unit = [&](uint32_t dt, const char* name, int32_t x, int32_t y, int32_t w, int32_t h,
                        uint32_t parent_id) -> bool {
        WireWriter req;
        req.u32(kFormId1);
        req.u32(dt);
        req.str(name);
        req.i32(x);
        req.i32(y);
        req.i32(w);
        req.i32(h);
        const auto hint = make_hint_blob(parent_id);
        req.blob(hint.data(), hint.size());
        req.u32(parent_id);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        return cli.call(RpcOp::AddUnitWithData, req, rep, st) && st == 0 && parse_live_units(rep, units);
    };

    check(add_unit(kDtTabEx, "选择夹EX1", 40, 50, 320, 220, 0u), "Add 选择夹EX1");
    const size_t tab_idx = units.size() - 1;
    const uint32_t tab_id = units[tab_idx].id;

    check(add_unit(kDtGroupEx, "分组框EX1", 16, 32, 220, 140, tab_id), "Add 分组框EX1 inside 选择夹EX1");
    const size_t grp_idx = units.size() - 1;
    const uint32_t grp_id = units[grp_idx].id;

    check(add_unit(kDtBtnEx, "按钮EX1", 20, 24, 96, 32, grp_id), "Add 按钮EX1 inside 分组框EX1");
    const size_t btn_idx = units.size() - 1;

    std::unordered_map<std::string, int32_t> tab_p, grp_p, btn_p;
    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(tab_idx), tab_p), "Read 选择夹EX1 props");
    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(grp_idx), grp_p), "Read 分组框EX1 props");
    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(btn_idx), btn_p), "Read 按钮EX1 props");

    // Verify host_notify_sys callbacks observed during ITF_CREATE_UNIT
    check(btn_p["saw_prg_type"] == 1, "NrsGetPrgType returns PT_EDIT_VER (1)");
    check(btn_p["saw_winform_count"] == 1, "NrsGetWinformCount returns 1");
    check(btn_p["saw_winform_hwnd_by_idx"] == 1, "NrsGetWinformHwnd(0) returns live form HWND");
    check(btn_p["saw_winform_hwnd_by_id"] == 1, "NrsGetWinformHwnd(form_id) returns live form HWND");
    check(btn_p["saw_root_unit_ptr"] == 1, "NrsGetUnitPtr(form_id, 0) returns root hunit");
    check(btn_p["saw_parent_unit_ptr"] == 1, "NrsGetUnitPtr(form_id, parent_id) returns parent hunit");
    check(btn_p["saw_parent_unit_ptr_checked"] == 1, "NrsGetAndCheckUnitPtr matches NrsGetUnitPtr");
    check(static_cast<uint32_t>(btn_p["saw_parent_data_type"]) == kDtGroupEx, "NrsGetUnitDataType returns parent type");
    check(btn_p["saw_parent_is_ewin"] == 1, "NasIsEwin(parent_hwnd) returns 1");
    check(tab_p["has_clip_children"] == 0, "WS_EX_TRANSPARENT container 选择夹EX keeps WS_CLIPCHILDREN unset");

    // Verify SetParent enforcement fixed the escaped proxy HWNDs
    check(grp_p["parent_hwnd_lo"] == tab_p["hwnd_lo"], "分组框EX1 reparented into 选择夹EX1");
    check(btn_p["parent_hwnd_lo"] == grp_p["hwnd_lo"], "按钮EX1 reparented into 分组框EX1");
    check(units[grp_idx].parent_id == tab_id && units[grp_idx].left == 16 && units[grp_idx].top == 32,
          "分组框EX1 logical rect preserved relative to 选择夹EX1");
    check(units[btn_idx].parent_id == grp_id && units[btn_idx].left == 20 && units[btn_idx].top == 24,
          "按钮EX1 logical rect preserved relative to 分组框EX1");

    const int32_t btn_sx0 = btn_p["screen_left"];
    const int32_t btn_sy0 = btn_p["screen_top"];
    const int32_t grp_sx0 = grp_p["screen_left"];
    const int32_t grp_sy0 = grp_p["screen_top"];
    const int32_t btn_moves0 = btn_p["wm_move_count"];
    const int32_t btn_pos0 = btn_p["wm_pos_changed_count"];

    // Move outer 选择夹EX1 via MoveUnitsBatch by (+100, +60)
    {
        WireWriter req;
        req.u32(kFormId1);
        req.u32(1u);
        req.u32(static_cast<uint32_t>(tab_idx));
        req.i32(140);
        req.i32(110);
        req.i32(320);
        req.i32(220);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::MoveUnitsBatch, req, rep, st) && st == 0 && parse_live_units(rep, units),
              "MoveUnitsBatch on 选择夹EX1 succeeds");
    }

    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(grp_idx), grp_p), "Re-read 分组框EX1 props");
    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(btn_idx), btn_p), "Re-read 按钮EX1 props");

    check(grp_p["screen_left"] == grp_sx0 + 100 && grp_p["screen_top"] == grp_sy0 + 60,
          "分组框EX1 screen rect moved by (+100, +60) with 选择夹EX1");
    check(btn_p["screen_left"] == btn_sx0 + 100 && btn_p["screen_top"] == btn_sy0 + 60,
          "Grandchild 按钮EX1 screen rect moved by (+100, +60) with 选择夹EX1");
    check(units[grp_idx].left == 16 && units[grp_idx].top == 32,
          "分组框EX1 relative left/top unchanged after container MoveUnitsBatch");
    check(units[btn_idx].left == 20 && units[btn_idx].top == 24,
          "按钮EX1 relative left/top unchanged after container MoveUnitsBatch");
    check(btn_p["wm_move_count"] > btn_moves0 && btn_p["wm_pos_changed_count"] > btn_pos0,
          "Descendant 按钮EX1 received WM_MOVE & WM_WINDOWPOSCHANGED on MoveUnitsBatch");

    // Move 选择夹EX1 via SetProperty (左边 = 180)
    const int32_t btn_moves1 = btn_p["wm_move_count"];
    {
        WireWriter req;
        req.u32(kFormId1);
        req.u32(static_cast<uint32_t>(tab_idx));
        req.i32(0); // 左边
        req.str("180");
        req.u32(0xFE000000u);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::SetProperty, req, rep, st) && st == 0, "SetProperty(左边) on 选择夹EX1 succeeds");
    }
    check(read_int_props(cli, kFormId1, static_cast<uint32_t>(btn_idx), btn_p), "Re-read 按钮EX1 props after SetProperty");
    check(btn_p["screen_left"] == btn_sx0 + 140 && btn_p["screen_top"] == btn_sy0 + 60,
          "按钮EX1 screen rect followed SetProperty(左边) move");
    check(btn_p["wm_move_count"] > btn_moves1,
          "按钮EX1 received WM_MOVE on container SetProperty(左边)");

    // Verify RenderForm succeeds
    {
        WireWriter req;
        req.u32(kFormId1);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::RenderForm, req, rep, st) && st == 0, "RenderForm succeeds after container move");
    }

    // 3. Test LoadForm flow: escaped EXUI child + internal sub-page wrapper container
    constexpr uint32_t kFormId2 = 0x52010022u;
    constexpr uint32_t kRootId2 = 0x06010000u;
    constexpr uint32_t kTabId2  = 0x16010002u;
    constexpr uint32_t kBtnId2  = 0x16010003u;
    constexpr uint32_t kPContId = 0x16010004u;
    constexpr uint32_t kPBtnId  = 0x16010005u;
    {
        WireWriter req;
        req.u32(kFormId2);
        req.str("LoadFormTest");
        req.b(true);
        req.i32(8);
        req.i32(8);
        req.u32(5u);

        auto write_in_unit = [&](uint32_t id, uint32_t parent, uint32_t dt, const char* name,
                                 int32_t l, int32_t t, int32_t w, int32_t h, const std::vector<uint8_t>& props) {
            req.u32(id);
            req.u32(parent);
            req.u32(dt);
            req.str(name);
            req.i32(l);
            req.i32(t);
            req.i32(w);
            req.i32(h);
            req.blob(props.data(), props.size());
            req.str("");
            req.b(true);
            req.b(false);
            const uint8_t cur[4] = {0, 0, 0, 0};
            req.blob(cur, 4);
        };

        // Intentionally list child BEFORE parent in .e order to also verify topological order + live lookup!
        write_in_unit(kRootId2, 0u, kDtWindow, "_启动窗口", 0, 0, 640, 480, {});
        write_in_unit(kBtnId2, kTabId2, kDtBtnEx, "按钮EX_载入", 24, 36, 90, 30, make_hint_blob(kTabId2));
        write_in_unit(kTabId2, kRootId2, kDtTabEx, "选择夹EX_载入", 30, 40, 220, 160, {});
        write_in_unit(kPBtnId, kPContId, kDtPageBtnEx, "内部页按钮EX1", 15, 45, 80, 26, make_hint_blob(kPContId));
        write_in_unit(kPContId, kRootId2, kDtPageContainerEx, "内部页容器EX1", 280, 40, 220, 160, {});

        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::LoadForm, req, rep, st) && st == 0 && parse_live_units(rep, units),
              "LoadForm succeeds");
    }

    std::unordered_map<std::string, int32_t> lbtn_p, ltab_p, pbtn_p, pcont_p;
    check(read_int_props(cli, kFormId2, 1u, lbtn_p), "Read LoadForm 按钮EX props");
    check(read_int_props(cli, kFormId2, 2u, ltab_p), "Read LoadForm 选择夹EX props");
    check(read_int_props(cli, kFormId2, 3u, pbtn_p), "Read LoadForm 内部页按钮EX props");
    check(read_int_props(cli, kFormId2, 4u, pcont_p), "Read LoadForm 内部页容器EX props");

    // During LoadForm, creating_form + immediate hunit publication must make callbacks succeed!
    check(lbtn_p["saw_winform_count"] == 2, "LoadForm: NrsGetWinformCount includes creating_form");
    check(lbtn_p["saw_winform_hwnd_by_id"] == 1 && lbtn_p["saw_winform_hwnd_by_idx"] == 1,
          "LoadForm: NrsGetWinformHwnd resolves both index and creating_form form_id");
    check(lbtn_p["saw_root_unit_ptr"] == 1, "LoadForm: NrsGetUnitPtr(form_id, 0) resolves root hunit");
    check(lbtn_p["saw_parent_unit_ptr"] == 1 && lbtn_p["saw_parent_unit_ptr_checked"] == 1,
          "LoadForm: NrsGetUnitPtr resolves parent container hunit during child creation");
    check(lbtn_p["parent_hwnd_lo"] == ltab_p["hwnd_lo"],
          "LoadForm: escaped 按钮EX reparented into 选择夹EX");
    check(units[1].left == 24 && units[1].top == 36,
          "LoadForm: 按钮EX logical coords preserved (24, 36)");

    // Internal sub-page wrapper container: preserve internal parent AND keep logical coords relative to outer container!
    check(pcont_p["page_hwnd_lo"] != 0 && pbtn_p["parent_hwnd_lo"] == pcont_p["page_hwnd_lo"],
          "LoadForm: 内部页按钮EX preserves container internal sub-page wrapper parent");
    check(units[3].left == 15 && units[3].top == 45,
          "LoadForm: sync_child_rects_from_hwnds maps 内部页按钮EX relative to outer container (15, 45), not page wrapper");

    // Move 内部页容器EX1 via MoveUnit by (+50, +40) and verify 内部页按钮EX1 follows cleanly!
    const int32_t pbtn_sx0 = pbtn_p["screen_left"];
    const int32_t pbtn_sy0 = pbtn_p["screen_top"];
    {
        WireWriter req;
        req.u32(kFormId2);
        req.u32(4u);
        req.i32(330);
        req.i32(80);
        req.i32(220);
        req.i32(160);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::MoveUnit, req, rep, st) && st == 0 && parse_live_units(rep, units),
              "MoveUnit on 内部页容器EX1 succeeds");
    }
    check(read_int_props(cli, kFormId2, 3u, pbtn_p), "Re-read 内部页按钮EX props after MoveUnit");
    check(pbtn_p["screen_left"] == pbtn_sx0 + 50 && pbtn_p["screen_top"] == pbtn_sy0 + 40,
          "内部页按钮EX1 screen rect moved by (+50, +40) with 内部页容器EX1");
    check(units[3].left == 15 && units[3].top == 45,
          "内部页按钮EX1 logical rect remains (15, 45) after MoveUnit");

    // InvokeCustomize on a mock .fne dialog that intentionally opens over off-screen GA_ROOT:
    // verify the sandbox host's universal watcher rescues and centers it onto a visible monitor!
    {
        WireWriter req;
        req.u32(kFormId2);
        req.u32(1u);   // 按钮EX_载入
        req.i32(26);   // 8 public + 18 private ("自定义弹窗")
        req.u64(0ull);
        std::vector<uint8_t> rep;
        int32_t st = -1;
        check(cli.call(RpcOp::InvokeCustomize, req, rep, st) && st == 0,
              "InvokeCustomize succeeds for off-screen mock .fne dialog");
        WireReader rd(rep.data(), rep.size());
        const bool ok_dlg = rd.b();
        const bool modified = rd.b();
        check(rd.ok() && ok_dlg && modified, "InvokeCustomize reports ok=true, modified=true");
    }
    check(read_int_props(cli, kFormId2, 1u, lbtn_p), "Re-read 按钮EX props after InvokeCustomize");
    check(lbtn_p["saw_customize_rescued_on_screen"] == 1,
          "Off-screen customize dialog owned by GA_ROOT was rescued onto visible monitor work area");
    check(lbtn_p["saw_noactivate_popup_untouched"] == 1,
          "On-screen WS_EX_NOACTIVATE popup was not hijacked or moved by host watcher");

    std::printf("[exui_container_parenting_test] PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
