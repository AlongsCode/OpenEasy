#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

#include "fne_bridge_protocol.hpp"
#include "fne_prop_codec.hpp"
#include "fne_text_codec.hpp"

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::fne_host {

namespace abi = edk::abi;
namespace fb = easycore_ide::fne_bridge;

constexpr uint32_t kHostBitness          = static_cast<uint32_t>(sizeof(void*) * 8u);
constexpr int32_t  kHostPublicPropCount  = 8;
constexpr uint32_t kWin32ClrDefault      = 0xFF000000u;
constexpr uint32_t kPropColorDefault     = 0xFF000000u;
constexpr uint32_t kPropColorUnset       = 0xFE000000u;
// 原版 e.exe 0x519A00：核心库画完窗体底色后向宿主画布发此消息以绘制 8x8 点阵
constexpr UINT     kDesignerPaintMsg         = 0x83E8u;
// 原版 e.exe / ert 选择夹设计态切换子夹后向设计宿主发此消息同步子组件可见性
constexpr UINT     kDesignerChkTabVisibleMsg = 0x83F2u;

constexpr wchar_t  kHostMainProxyClass[]        = L"EasyCoreFneMainProxy";
constexpr wchar_t  kMissingUnitPlaceholderClass[] = L"EasyCoreMissingUnitPlaceholder";
constexpr int32_t  kDesignMenuBarHeight         = 20;
constexpr UINT_PTR kDesignMenuSubclassId        = 0x45434D42u;

struct CoreSlot {
    HMODULE              module = nullptr;
    const abi::lib_info* info = nullptr;
    abi::lang            language = abi::lang::gbk;
    std::string          file_name;
    std::string          path_utf8;
};

struct DesignFormMap {
    uintptr_t vtable = 0;
    uint32_t  count = 0;
    uint32_t  u8 = 0;
    uint32_t  u12 = 0;
    void*     base = nullptr;
    uint32_t  u20 = 0;
    uint32_t  flag = 0;
};

struct StagedLibCwd {
    std::wstring junction_dir;
    std::wstring lib_dir;
    std::wstring root_dir;
};

struct CustomizeProxyWatchState {
    HWND                      proxy_hwnd = nullptr;
    HWND                      ide_hwnd = nullptr;
    std::wstring              fallback_title;
    bool                      shown = false;
    DWORD                     self_pid = 0;
    std::unordered_set<HWND>  preexisting_popups;
    std::unordered_set<HWND>  handled_popups;
};

struct CustomizeProxyHostScope {
    CustomizeProxyWatchState st{};
    HWND watcher = nullptr;

    CustomizeProxyHostScope(HINSTANCE hinst, HWND proxy_hwnd, HWND ide_hwnd, const std::wstring& title);
    ~CustomizeProxyHostScope();

    CustomizeProxyHostScope(const CustomizeProxyHostScope&) = delete;
    CustomizeProxyHostScope& operator=(const CustomizeProxyHostScope&) = delete;
};

struct LiveUnit {
    uint32_t             id = 0;
    uint32_t             parent_id = 0;
    uint32_t             data_type = 0;
    std::string          name;
    std::string          type_name;
    abi::hunit_t         hunit = 0;
    HWND                 hwnd = nullptr;
    int32_t              left = 0, top = 0, width = 0, height = 0;
    std::string          tag;
    bool                 visible = true;
    bool                 disabled = false;
    std::vector<uint8_t> cursor_data = {0, 0, 0, 0};
    bool                 is_placeholder = false;
    std::vector<uint8_t> raw_props;
    int32_t              tab_page = 0;       // 所在父选择夹的子夹页索引（0 起）
    int32_t              tab_page_count = 0; // 选择夹自身的子夹总数（非选择夹为 0）
    bool                 design_visible = true; // 设计态有效可见性（处于非当前子夹时为 false）
};

struct LiveForm {
    uint32_t                  form_id = 0;
    HWND                      host_hwnd = nullptr;
    std::vector<LiveUnit>     units;
    uint32_t                  next_unit_id = 0x16010002u;
    int32_t                   width = 480;
    int32_t                   height = 320;
    bool                      show_grid = true;
    int32_t                   grid_w = 8;
    int32_t                   grid_h = 8;
    bool                      has_loaded_props = false;
    bool                      client_changed = false;
    bool                      flushing_children = false;
    bool                      syncing_tab_vis = false;
    LONG_PTR                  base_wndproc = 0;
    std::string               title;
    std::vector<std::wstring> design_menu_titles;

    void destroy();
    ~LiveForm() { destroy(); }
};

// 仅跟踪 IDE 最近显示的窗体。一次通知只请求一次取帧，直到下一次 RenderForm，并限频避免动画刷屏。
struct FrameWatch {
    HWND      target = nullptr;
    HWND      root = nullptr;
    uint32_t  form_id = 0;
    bool      pending = false;
    ULONGLONG last_post_ms = 0;

    void painted();
};

struct UnitBasePropsInput {
    std::string          tag;
    bool                 visible = true;
    bool                 disabled = false;
    std::vector<uint8_t> cursor_data;
    int32_t              tab_page = -1;
};

struct ServerState {
    HINSTANCE                                               hinst = nullptr;
    std::unordered_map<uint32_t, std::unique_ptr<LiveForm>> forms;
    std::vector<uint32_t>                                   form_order;
    LiveForm*                                               creating_form = nullptr;
    uint32_t                                                frame_gen = 0;
    FrameWatch                                              watch;
    uint8_t*                                                shm_base = nullptr;

    HDC     mem_dc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ old_bmp = nullptr;
    void*   dib_bits = nullptr;
    int32_t dib_w = 0;
    int32_t dib_h = 0;

    HDC     fb_dc = nullptr;
    HBITMAP fb_dib = nullptr;
    HGDIOBJ fb_old_bmp = nullptr;
    void*   fb_bits = nullptr;
    int32_t fb_w = 0;
    int32_t fb_h = 0;

    void ensure_dib(int32_t w, int32_t h);
    void ensure_fb_dib(int32_t w, int32_t h);
    void put_form(std::unique_ptr<LiveForm> f);
    void erase_form(uint32_t form_id);
    void clear_forms();
    LiveForm* find_form(uint32_t form_id);
    LiveForm* find_form_live(uint32_t form_id);
    std::vector<LiveForm*> collect_live_forms();
    ~ServerState();
};

struct ScopedCreatingForm {
    ServerState& state;
    LiveForm*    prev = nullptr;

    ScopedCreatingForm(ServerState& s, LiveForm* f) : state(s), prev(s.creating_form) {
        state.creating_form = f;
    }
    ~ScopedCreatingForm() {
        state.creating_form = prev;
    }
};

// 全局宿主状态（定义在 fne_host_sandbox.cpp）
extern CoreSlot                               g_core;
extern std::unordered_map<uint16_t, CoreSlot> g_extra_libs;
extern DesignFormMap                          g_empty_form_map;
extern HWND                                   g_ide_main_hwnd;
extern HWND                                   g_host_main_proxy_hwnd;
extern bool                                   g_staged_exe_dir;
extern ServerState*                           g_server_state;

// Pipe I/O 与 RPC 上下文（定义在 easy_fne_host.cpp）
bool read_exact(HANDLE h, void* buf, size_t n, FrameWatch* watch = nullptr);
bool write_exact(HANDLE h, const void* buf, size_t n);
bool send_reply(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status,
                uint32_t server_us, const void* payload, uint32_t payload_bytes);
bool send_error(HANDLE pipe, uint32_t op, uint32_t seq, int32_t status, uint32_t us, std::string_view msg);

struct RpcContext {
    HANDLE                         pipe = INVALID_HANDLE_VALUE;
    const fb::RpcRequestHeader&    hdr;
    fb::WireReader&                rd;
    fb::WireWriter&                rep;
    ServerState&                   state;
    std::chrono::steady_clock::time_point t0;

    uint32_t elapsed_us() const noexcept {
        return static_cast<uint32_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - t0).count());
    }
    bool ok() const {
        return send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), rep.data(), rep.size());
    }
    bool ok_empty() const {
        return send_reply(pipe, hdr.op, hdr.seq, 0, elapsed_us(), nullptr, 0);
    }
    bool err(int32_t status, std::string_view msg) const {
        return send_error(pipe, hdr.op, hdr.seq, status, elapsed_us(), msg);
    }
};

// 字符串/颜色/数值编解码辅助（定义在 fne_host_props.cpp）
std::string  file_name_from_utf8(std::string_view path_utf8);
std::wstring utf8_to_wide(std::string_view s);
std::string  wide_to_utf8(std::wstring_view w);
std::string  decode_lib_str(const char* raw, abi::lang lang_val);
std::string  encode_lib_str(std::string_view utf8, abi::lang lang_val);
uint32_t     rgb_from_colorref(uint32_t clr) noexcept;
uint32_t     colorref_from_rgb(uint32_t rgb) noexcept;
bool         parse_strict_int32(const std::string& s, int32_t& out) noexcept;
bool         parse_strict_double(const std::string& s, double& out) noexcept;
bool         parse_strict_bool(const std::string& s, bool& out) noexcept;
bool         parse_hex_rgb(const std::string& s, uint32_t& out_rgb) noexcept;
bool         is_property_kind_editable(abi::PropertyKind kind) noexcept;
bool         is_property_kind_blob_editable(abi::PropertyKind kind) noexcept;
std::string  unimplemented_kind_label(abi::PropertyKind kind);
void         parse_pick_options(abi::PropertyKind kind, const char* szz, abi::lang lang_val,
                                std::vector<std::string>& choices, std::vector<int32_t>& choice_values);

// fne_host_sandbox.cpp: 库槽位查询、CWD/联接、代理主窗、SEH、库加载与元数据序列化
const CoreSlot*                lib_slot_for(uint16_t slot);
bool                           is_win32_provider(const abi::lib_info* info);
bool                           is_legacy_core(const abi::lib_info* info);
uint32_t                       window_root_type();
const CoreSlot*                lib_for_data_type(uint32_t data_type);
abi::lang                      lang_for_data_type(uint32_t data_type);
const abi::lib_data_type_info* core_type_for(uint32_t data_type);
uint32_t                       find_window_type_by_name(std::string_view name_utf8);

void cleanup_staged_lib_cwds();
void prepare_library_cwd_for_load(const std::wstring& fne_wpath, uint16_t slot);
HWND ensure_host_main_proxy_window(HINSTANCE hinst);
void destroy_host_main_proxy_window();
void cleanup_all_libraries();

bool seh_touch_cstr(const char* s);
bool seh_touch_zz(const char* s);
bool seh_touch_bytes(const void* p, size_t n);
bool seh_probe_arg_table(const abi::arg_info* args, int32_t count);
bool seh_probe_property_table(const abi::lib_data_type_info* dt);

template <typename Fn>
inline Fn seh_get_interface(const abi::lib_data_type_info* dt, abi::InterfaceId id) {
    if (!dt || !dt->m_pfnGetInterface) return nullptr;
    __try {
        return abi::GetInterface<Fn>(dt, id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

using PfnWin32ConvertDesignProperties = HGLOBAL(__cdecl*)(int32_t, abi::byte_t*, int32_t*, int32_t);

bool    seh_get_property_data(abi::pfn_get_property_data_t fn, abi::hunit_t hunit,
                              int32_t prop_idx, abi::unit_property_value* out_val,
                              DWORD* out_exc = nullptr);
bool    seh_set_property_data(abi::pfn_notify_property_changed_t fn, abi::hunit_t hunit,
                              int32_t prop_idx, abi::unit_property_value* val,
                              char** tip_raw, abi::bool_t* out_need_recreate,
                              DWORD* out_exc = nullptr);
HGLOBAL seh_get_all_property_data(abi::pfn_get_all_property_data_t fn, abi::hunit_t hunit);
HGLOBAL seh_convert_design_properties(PfnWin32ConvertDesignProperties fn, int32_t type_idx,
                                      abi::byte_t* data, int32_t* size, int32_t to_gbk);
bool    seh_invoke_customize(abi::pfn_dlg_init_customize_data_t fn, abi::hunit_t hunit,
                             int32_t prop_idx, abi::bool_t* modified);
bool    seh_query_lib_info(HMODULE mod, abi::pfn_notify_sys_t notify_sys,
                           const abi::lib_info*& out_info, DWORD& out_exc_code);
bool    is_readable_mem_range(const void* ptr, size_t bytes);
const edk::attrs::attr_schema_table* seh_query_attr_schema_table(const abi::lib_info* info);
std::optional<edk::platform::TableSnapshot> query_platform_table_safe(const abi::lib_info* info);

void write_lib_summary(fb::WireWriter& w, const abi::lib_info* info, const std::string& file_name,
                       const std::string& path_utf8, uint32_t slot, bool cwnd_ok);

void handle_load_core(RpcContext& ctx);
void handle_probe_library(RpcContext& ctx);
void handle_probe_meta_json(RpcContext& ctx);
void handle_load_library_slot(RpcContext& ctx);
void handle_unload_library_slot(RpcContext& ctx);
void handle_export_sdk_meta(RpcContext& ctx);

// fne_host_notify.cpp: host_notify_sys、CWnd/HUNIT 辅助与非可视图标子类化
abi::notify_ret_t notify_window(abi::NotifyLib code, abi::notify_param_t a0, abi::notify_param_t a1);
abi::notify_ret_t WINAPI host_notify_sys(abi::NotifySys cmd, abi::notify_param_t a0, abi::notify_param_t a1);
bool probe_core_cwnd(abi::pfn_notify_lib_t notify);
HWND hwnd_of_hunit(abi::hunit_t hunit, uint32_t data_type = 0);
void destroy_hunit(abi::hunit_t hunit, uint32_t data_type = 0);
void install_nonvisual_icon_if_needed(HWND chwnd, uint32_t data_type, const abi::lib_data_type_info* dt);

// fne_host_render.cpp: 离屏渲染、点阵画刷、菜单栏子类、占位窗口与消息泵
LRESULT CALLBACK missing_unit_placeholder_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
LRESULT CALLBACK offscreen_form_host_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void  install_or_refresh_design_menu_bar(LiveForm& form, bool repaint = true);
void  remove_design_menu_bar_subclass(HWND fhwnd);
POINT compute_offscreen_host_pos(int32_t w, int32_t h);
bool  render_form_pure_gdi(LiveForm& form, HWND target, HDC mem_dc, void* dib_raw,
                           HDC fb_dc, void* fb_raw, int32_t w, int32_t h);
bool  pump_messages_brief(HWND root = nullptr);
void  settle_client_frame(HWND root);
void  handle_render_form(RpcContext& ctx);

// fne_host_units.cpp: 组件创建、容器父子修复、选择夹可见性、Z 序、矩形同步、重建与移动刷新
bool is_win32_auto_dock_control(HWND hwnd);
void reposition_docked_children(LiveForm& form);
bool visible_in_design_form(HWND child, HWND root);
void sync_child_rects_from_hwnds(LiveForm& form);
void sync_form_zorder(const LiveForm& form);
std::vector<uint32_t> compute_unit_zorder_ranks(const LiveForm& form);
bool    is_tab_unit_type(uint32_t data_type);
bool    is_tab_cur_prop(const abi::lib_data_type_info* dt, int32_t prop_index);
int32_t query_tab_count(const LiveUnit& u);
int32_t query_tab_cur_sel(const LiveUnit& u);
void    sync_tab_children_visibility(LiveForm& form);
void    write_tab_child_ids_trailer(fb::WireWriter& rep, const LiveForm& form,
                                    const std::vector<uint32_t>& ranks);
void    write_live_units(fb::WireWriter& w, const LiveForm& form);

void ensure_container_clip_children(HWND hwnd, const abi::lib_data_type_info* dt, uint32_t data_type);
bool is_container_unit_type(uint32_t data_type);
HWND find_logical_parent_hwnd(const LiveForm& form, const LiveUnit& u);
bool enforce_child_parent_hwnd(HWND chwnd, HWND parent_hwnd, HWND root_hwnd, HWND host_hwnd);
void move_child_in_logical_parent(HWND chwnd, HWND logical_parent_hwnd,
                                  int32_t x, int32_t y, int32_t w, int32_t h, BOOL repaint);
bool enforce_form_children_parenting(LiveForm& form, bool repaint);
void ensure_descendants_parented(LiveForm& form, const std::vector<size_t>& moved_indices);
void notify_moved_units_and_refresh(LiveForm& form, const std::vector<size_t>& moved_indices);

bool add_unit_to_form(LiveForm& form, uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                      std::string& out_err,
                      const std::string& preferred_name = {},
                      const std::vector<uint8_t>* prop_blob = nullptr,
                      uint32_t requested_parent_id = 0,
                      const UnitBasePropsInput* base_props = nullptr);
bool recreate_live_unit(LiveForm& form, size_t unit_index);

void handle_create_demo_form(RpcContext& ctx);
void handle_set_form_menus(RpcContext& ctx);
void handle_load_form(RpcContext& ctx);
void handle_sync_form(RpcContext& ctx);
void handle_add_unit(RpcContext& ctx);
void handle_add_unit_with_data(RpcContext& ctx);
void handle_remove_unit(RpcContext& ctx);
void handle_remove_units_batch(RpcContext& ctx);
void handle_move_unit(RpcContext& ctx);
void handle_move_units_batch(RpcContext& ctx);
void handle_set_units_zorder(RpcContext& ctx);
void handle_click_tab_header(RpcContext& ctx);

// fne_host_props.cpp: 属性读写、快照导出、DSL 导出与属性编码转换
void write_unit_properties_wire(const LiveForm& form, uint32_t unit_index, fb::WireWriter& rep,
                                std::unordered_map<const abi::lib_data_type_info*, bool>* probe_cache = nullptr);
void write_unit_dsl_props_wire(const LiveForm& form, uint32_t unit_index, fb::WireWriter& rep,
                               std::unordered_map<const abi::lib_data_type_info*, bool>& probe_cache);

void handle_export_snapshot(RpcContext& ctx);
void handle_read_properties(RpcContext& ctx);
void handle_read_properties_batch(RpcContext& ctx);
void handle_export_dsl_snapshot(RpcContext& ctx);
void handle_set_property(RpcContext& ctx);
void handle_set_property_blob(RpcContext& ctx);
void handle_convert_unit_properties(RpcContext& ctx);

// fne_host_dialogs.cpp / fne_host_dialogs_customize.cpp: 子夹管理/列表项目默认对话框与 InvokeCustomize RPC
bool decode_tab_string_array(const uint8_t* data, int32_t size, abi::lang unit_lang,
                             std::vector<std::string>& out);
std::vector<uint8_t> encode_tab_string_array(const std::vector<std::string>& items, abi::lang unit_lang);
bool run_tab_manage_dialog(HWND owner, const std::string& prop_name_utf8,
                           std::vector<std::string>& io_items,
                           std::vector<int>* out_orig_indices = nullptr);
void handle_invoke_customize(RpcContext& ctx);

} // namespace easycore_ide::fne_host
