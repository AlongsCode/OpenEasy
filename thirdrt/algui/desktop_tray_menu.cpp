// ============================================================================
// AlGUI 桌面扩展：系统托盘、深浅主题、状态条/列表框辅助命令与弹出菜单（PopupMenu）
// ============================================================================

#include "desktop_ext_internal.hpp"

#include <algui/algui_desktop.h>
#include <algui/algui_fields.h>
#include <algui/algui_list_view.h>
#include <algui/algui_navigation.h>

#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace algui_lib::detail {

namespace {

struct TrayCallbacks {
    std::mutex mu;
    Handler on_click = nullptr;
    Handler on_double_click = nullptr;
    Handler on_context = nullptr;
    int32_t last_x = 0;
    int32_t last_y = 0;
    bool hooked = false;
};

TrayCallbacks& tray_state() {
    static TrayCallbacks st;
    return st;
}

void ALG_CALL on_main_desktop_event(alg_window, int32_t event, int32_t x, int32_t y, void*) {
    Handler fn = nullptr;
    {
        auto& st = tray_state();
        std::lock_guard<std::mutex> lock(st.mu);
        st.last_x = x;
        st.last_y = y;
        if (event == ALG_DESKTOP_TRAY_CLICK) fn = st.on_click;
        else if (event == ALG_DESKTOP_TRAY_DOUBLE_CLICK) fn = st.on_double_click;
        else if (event == ALG_DESKTOP_TRAY_CONTEXT) fn = st.on_context;
    }
    if (fn) fn();
}

} // namespace

void reset_desktop_ext_runtime() {
    auto& st = tray_state();
    std::lock_guard<std::mutex> lock(st.mu);
    st.on_click = nullptr;
    st.on_double_click = nullptr;
    st.on_context = nullptr;
    st.hooked = false;
}

namespace {

// 生成内置 32x32 预乘 BGRA 圆角默认托盘图标
std::vector<uint8_t> make_default_tray_icon_bgra32() {
    constexpr int W = 32, H = 32;
    std::vector<uint8_t> px(static_cast<size_t>(W * H * 4), 0);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const float fx = static_cast<float>(x) + 0.5f;
            const float fy = static_cast<float>(y) + 0.5f;
            const float dx = std::max(0.0f, std::fabs(fx - 16.0f) - 9.0f);
            const float dy = std::max(0.0f, std::fabs(fy - 16.0f) - 9.0f);
            const float dist = std::sqrt(dx * dx + dy * dy) - 6.0f;
            if (dist > 0.7f) continue;
            const float cov = std::clamp(0.7f - dist, 0.0f, 1.0f);
            const float t = (fx + fy) / 64.0f;
            float r = 37.0f + (124.0f - 37.0f) * t;
            float g = 99.0f + (58.0f - 99.0f) * t;
            float b = 235.0f + (237.0f - 235.0f) * t;
            const float rc = std::sqrt((fx - 16.0f) * (fx - 16.0f) + (fy - 16.0f) * (fy - 16.0f));
            if (rc >= 4.2f && rc <= 7.8f) {
                r = 248.0f; g = 250.0f; b = 255.0f;
            }
            const uint8_t a = static_cast<uint8_t>(std::lround(cov * 255.0f));
            const size_t idx = static_cast<size_t>((y * W + x) * 4);
            px[idx + 0] = static_cast<uint8_t>(std::lround(b * cov));
            px[idx + 1] = static_cast<uint8_t>(std::lround(g * cov));
            px[idx + 2] = static_cast<uint8_t>(std::lround(r * cov));
            px[idx + 3] = a;
        }
    }
    return px;
}

// 从外部图片文件（PNG/ICO/BMP/JPG/GIF）解码并缩放为 32x32 预乘 BGRA；失败时返回空数组并使用默认图标
std::vector<uint8_t> load_tray_icon_file_bgra32(const std::string& path_utf8) {
#ifdef _WIN32
    if (path_utf8.empty()) return {};
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, path_utf8.c_str(), -1, nullptr, 0);
    if (wlen <= 1) return {};
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path_utf8.c_str(), -1, wpath.data(), wlen);

    const HRESULT hr_co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool did_co = SUCCEEDED(hr_co);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapScaler* scaler = nullptr;
    IWICFormatConverter* conv = nullptr;
    std::vector<uint8_t> out;

    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) && factory &&
        SUCCEEDED(factory->CreateDecoderFromFilename(wpath.c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnLoad, &decoder)) && decoder &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && frame &&
        SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && scaler &&
        SUCCEEDED(scaler->Initialize(frame, 32, 32, WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(factory->CreateFormatConverter(&conv)) && conv &&
        SUCCEEDED(conv->Initialize(scaler, GUID_WICPixelFormat32bppPBGRA,
                                   WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        out.resize(32u * 32u * 4u, 0);
        if (FAILED(conv->CopyPixels(nullptr, 32u * 4u, static_cast<UINT>(out.size()), out.data()))) {
            out.clear();
        }
    }
    if (conv) conv->Release();
    if (scaler) scaler->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (did_co) CoUninitialize();
    return out;
#else
    (void)path_utf8;
    return {};
#endif
}

// ============================================================================
// 系统托盘与状态条/列表框辅助全局命令（槽位 113..120）
// ============================================================================

// 113: 置托盘图标(提示文本, [图标文件路径]) -> 逻辑型
void cmd_set_tray_icon(Value* out, int count, Value* args) {
    bool ok = false;
    const char* tip = arg_cstr(args, count, 0);
    const char* icon_path = arg_cstr(args, count, 1);
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        std::string tip_s = tip ? tip : "";
        std::string path_s = icon_path ? icon_path : "";
        run_on_ui_sync(rt, [&]() {
            if (!rt->window || !rt->engine) return;
            std::vector<uint8_t> bgra;
            int32_t iw = 32, ih = 32;
            if (!path_s.empty()) {
                bgra = load_tray_icon_file_bgra32(path_s);
            }
            if (bgra.size() != static_cast<size_t>(iw * ih * 4)) {
                bgra = make_default_tray_icon_bgra32();
            }
            ok = alg_window_set_tray_icon(rt->window, bgra.data(), iw, ih, tip_s.c_str()) != 0;
            if (ok) {
                auto& st = tray_state();
                std::lock_guard<std::mutex> lock(st.mu);
                if (!st.hooked) {
                    alg_window_on_desktop_event(rt->window, &on_main_desktop_event, nullptr);
                    st.hooked = true;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 114: 移除托盘图标()
void cmd_remove_tray_icon(Value*, int, Value*) {
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        run_on_ui_sync(rt, [&]() {
            if (rt->window) alg_window_remove_tray_icon(rt->window);
        });
    }
}

// 115: 绑定托盘事件(事件类型, 事件子程序) -> 逻辑型 (1=单击, 2=双击, 3=右键)
void cmd_bind_tray_event(Value* out, int count, Value* args) {
    bool ok = false;
    const int32_t kind = arg_int(args, count, 0, 1);
    Handler fn = (count >= 2 && args && args[1].m_dwSubCodeAdr)
        ? reinterpret_cast<Handler>(args[1].m_dwSubCodeAdr)
        : nullptr;
    if (kind >= 1 && kind <= 3) {
        {
            auto& st = tray_state();
            std::lock_guard<std::mutex> lock(st.mu);
            if (kind == 1) st.on_click = fn;
            else if (kind == 2) st.on_double_click = fn;
            else if (kind == 3) st.on_context = fn;
        }
        auto rt = acquire_canvas_rt();
        if (rt && rt->alive.load(std::memory_order_acquire)) {
            run_on_ui_sync(rt, [&]() {
                if (!rt->window) return;
                auto& st = tray_state();
                std::lock_guard<std::mutex> lock(st.mu);
                if (!st.hooked) {
                    alg_window_on_desktop_event(rt->window, &on_main_desktop_event, nullptr);
                    st.hooked = true;
                }
            });
        }
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 116: 取系统深浅模式() -> 整数型 (1=浅色, 2=深色, 0=未知)
void cmd_get_system_theme(Value* out, int, Value*) {
    int32_t theme = 0;
    auto rt = acquire_canvas_rt();
    if (rt && rt->alive.load(std::memory_order_acquire)) {
        run_on_ui_sync(rt, [&]() {
            if (rt->window) theme = alg_window_system_theme(rt->window);
        });
    }
    if (out) out->m_int = theme;
}

// 117: 置状态条面板文本(组件名称, 面板索引, 文本) -> 逻辑型
void cmd_set_statusbar_panel_text(Value* out, int count, Value* args) {
    bool ok = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t idx = arg_int(args, count, 1, 0);
    const char* text = arg_cstr(args, count, 2);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        std::string t_s(text ? text : "");
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                algui_status_bar_set_panel_text(w, idx, t_s.c_str());
                ok = true;
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// 118: 取状态条面板文本(组件名称, 面板索引) -> 文本型
void cmd_get_statusbar_panel_text(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    const char* name = arg_cstr(args, count, 0);
    const int32_t idx = arg_int(args, count, 1, 0);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                const char* t = algui_status_bar_panel_text(w, idx);
                if (t) res = t;
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

// 119: 取列表框行勾选(组件名称, 行索引) -> 逻辑型
void cmd_get_list_row_checked(Value* out, int count, Value* args) {
    bool checked = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t row = arg_int(args, count, 1, 0);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                checked = algui_list_view_row_checked(w, row) != 0;
            }
        });
    }
    if (out) out->m_bool = checked ? 1 : 0;
}

// 120: 置列表框行勾选(组件名称, 行索引, 是否勾选) -> 逻辑型
void cmd_set_list_row_checked(Value* out, int count, Value* args) {
    bool ok = false;
    const char* name = arg_cstr(args, count, 0);
    const int32_t row = arg_int(args, count, 1, 0);
    const bool checked = arg_bool(args, count, 2, true);
    auto rt = acquire_canvas_rt();
    if (name && *name && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string n_s(name);
        run_on_ui_sync(rt, [&]() {
            if (!rt->document) return;
            if (alg_widget w = alg_decl_find(rt->document, n_s.c_str())) {
                algui_list_view_set_row_checked(w, row, checked ? 1 : 0);
                ok = true;
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

// ============================================================================
// 对象 4：弹出菜单（PopupMenu）实现（槽位 121..132）
// ============================================================================

struct PopupMenuItemSpec {
    int32_t parent_idx = -1;
    std::string text;
    std::string shortcut;
    int32_t command_id = 0;
    bool separator = false;
    bool disabled = false;
    bool checked = false;
};

struct PopupMenuState {
    std::mutex mu;
    std::vector<PopupMenuItemSpec> items;
    alg_widget active_menu = 0;
};

struct PopupMenuObj {
    std::shared_ptr<PopupMenuState> st = std::make_shared<PopupMenuState>();
};

PopupMenuObj* ensure_popup_menu_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) s->ptr = reinterpret_cast<std::intptr_t>(new PopupMenuObj());
    return reinterpret_cast<PopupMenuObj*>(s->ptr);
}

void pmenu_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void pmenu_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new PopupMenuObj(*reinterpret_cast<const PopupMenuObj*>(src->ptr))) : 0;
}

void pmenu_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<PopupMenuObj*>(s->ptr);
    s->ptr = 0;
}

void pmenu_clear(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    obj->st->items.clear();
}

void pmenu_add_item(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = -1;
        it.text = arg_cstr(ua, uc, 0) ? arg_cstr(ua, uc, 0) : "";
        idx = static_cast<int32_t>(obj->st->items.size());
        it.command_id = arg_present(ua, uc, 1) ? arg_int(ua, uc, 1, idx + 1) : (idx + 1);
        it.shortcut = arg_cstr(ua, uc, 2) ? arg_cstr(ua, uc, 2) : "";
        it.disabled = arg_bool(ua, uc, 3, false);
        it.checked = arg_bool(ua, uc, 4, false);
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_add_separator(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = arg_int(ua, uc, 0, -1);
        it.separator = true;
        idx = static_cast<int32_t>(obj->st->items.size());
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_add_sub_item(Value* out, int count, Value* args) {
    int32_t idx = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        PopupMenuItemSpec it;
        it.parent_idx = arg_int(ua, uc, 0, -1);
        it.text = arg_cstr(ua, uc, 1) ? arg_cstr(ua, uc, 1) : "";
        idx = static_cast<int32_t>(obj->st->items.size());
        it.command_id = arg_present(ua, uc, 2) ? arg_int(ua, uc, 2, idx + 1) : (idx + 1);
        it.shortcut = arg_cstr(ua, uc, 3) ? arg_cstr(ua, uc, 3) : "";
        it.disabled = arg_bool(ua, uc, 4, false);
        it.checked = arg_bool(ua, uc, 5, false);
        obj->st->items.push_back(std::move(it));
    }
    if (out) out->m_int = idx;
}

void pmenu_set_checked(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    const bool on = arg_bool(ua, uc, 1, true);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
        obj->st->items[static_cast<size_t>(idx)].checked = on;
    }
}

void pmenu_is_checked(Value* out, int count, Value* args) {
    bool on = false;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->st->mu);
        if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
            on = obj->st->items[static_cast<size_t>(idx)].checked;
        }
    }
    if (out) out->m_bool = on ? 1 : 0;
}

void pmenu_set_disabled(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t idx = arg_int(ua, uc, 0, -1);
    const bool dis = arg_bool(ua, uc, 1, true);
    if (!obj) return;
    std::lock_guard<std::mutex> lock(obj->st->mu);
    if (idx >= 0 && static_cast<size_t>(idx) < obj->st->items.size()) {
        obj->st->items[static_cast<size_t>(idx)].disabled = dis;
    }
}

void pmenu_popup(Value* out, int count, Value* args) {
    int32_t picked_cmd = -1;
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const float px = arg_float(ua, uc, 0, -1.0f);
    const float py = arg_float(ua, uc, 1, -1.0f);
    auto rt = acquire_canvas_rt();

    if (obj && rt && rt->alive.load(std::memory_order_acquire)) {
        std::vector<PopupMenuItemSpec> snapshot;
        {
            std::lock_guard<std::mutex> lock(obj->st->mu);
            snapshot = obj->st->items;
        }
        if (!snapshot.empty()) {
            struct MenuRunCtx {
                std::vector<int32_t> id_to_cmd;
                int32_t picked = -1;
                alg_widget menu = 0;
                alg_timer watch = 0;
                alg_engine eng = 0;
                std::shared_ptr<PopupMenuState> st;
                std::function<void()> finish;
                bool finished = false;
            };
            auto ctx = std::make_shared<MenuRunCtx>();
            ctx->st = obj->st;

            run_modal_dialog_bridge(rt, [&](alg_engine eng, alg_window owner, std::function<void()> finish) -> bool {
                ctx->eng = eng;
                ctx->finish = std::move(finish);
                alg_widget root = alg_window_root(owner);
                if (!root) return false;
                const alg_rect zero{0.0f, 0.0f, 0.0f, 0.0f};
                alg_widget menu = alg_widget_create_ex(root, ALGUI_CLASS_MENU, &zero);
                if (!menu) return false;
                ctx->menu = menu;
                {
                    std::lock_guard<std::mutex> lock(ctx->st->mu);
                    ctx->st->active_menu = menu;
                }

                // 统计哪些项有子项以设置 ALGUI_MENU_ITEM_SUB 标记
                std::vector<bool> has_sub(snapshot.size(), false);
                for (const auto& sp : snapshot) {
                    if (sp.parent_idx >= 0 && static_cast<size_t>(sp.parent_idx) < snapshot.size()) {
                        has_sub[static_cast<size_t>(sp.parent_idx)] = true;
                    }
                }
                std::vector<int32_t> spec_to_alg(snapshot.size(), -1);
                for (size_t i = 0; i < snapshot.size(); ++i) {
                    const auto& sp = snapshot[i];
                    const int32_t parent_alg = (sp.parent_idx >= 0 && static_cast<size_t>(sp.parent_idx) < i)
                                                   ? spec_to_alg[static_cast<size_t>(sp.parent_idx)]
                                                   : -1;
                    int32_t aid = -1;
                    if (sp.separator) {
                        aid = algui_menu_add_separator(menu, parent_alg);
                    } else {
                        int32_t flags = 0;
                        if (sp.disabled) flags |= ALGUI_MENU_ITEM_DISABLED;
                        if (sp.checked) flags |= ALGUI_MENU_ITEM_CHECK;
                        if (has_sub[i]) flags |= ALGUI_MENU_ITEM_SUB;
                        aid = algui_menu_add_item(menu, parent_alg, sp.text.c_str(), flags);
                        if (aid >= 0 && !sp.shortcut.empty()) {
                            algui_menu_set_item_shortcut(menu, aid, sp.shortcut.c_str());
                        }
                    }
                    spec_to_alg[i] = aid;
                    if (aid >= 0) {
                        if (static_cast<size_t>(aid) >= ctx->id_to_cmd.size()) {
                            ctx->id_to_cmd.resize(static_cast<size_t>(aid) + 1, -1);
                        }
                        ctx->id_to_cmd[static_cast<size_t>(aid)] = sp.command_id;
                    }
                }

                auto* holder = new std::shared_ptr<MenuRunCtx>(ctx);
                algui_menu_on_pick(
                    menu,
                    [](alg_widget, int32_t id, void* u) {
                        auto* h = static_cast<std::shared_ptr<MenuRunCtx>*>(u);
                        if (!h || !*h) return;
                        auto c = *h;
                        if (id >= 0 && static_cast<size_t>(id) < c->id_to_cmd.size()) {
                            c->picked = c->id_to_cmd[static_cast<size_t>(id)];
                        }
                    },
                    holder);

                const alg_size ws = alg_window_client_size(owner);
                const float x = (px >= 0.0f) ? px : ws.w * 0.5f;
                const float y = (py >= 0.0f) ? py : ws.h * 0.5f;
                if (!algui_menu_popup(menu, x, y)) {
                    delete holder;
                    alg_widget_destroy(menu);
                    return false;
                }

                // 定时轮询菜单关闭状态（点击外部、Esc 或选中项后 algui_menu_levels 归 0）
                ctx->watch = alg_timer_start(
                    eng, 16, 16,
                    [](alg_engine e, alg_timer t, void* u) {
                        auto* h = static_cast<std::shared_ptr<MenuRunCtx>*>(u);
                        if (!h || !*h) { alg_timer_cancel(e, t); return; }
                        auto c = *h;
                        if (!c->menu || algui_menu_levels(c->menu) <= 0) {
                            alg_timer_cancel(e, t);
                            c->watch = 0;
                            if (!c->finished) {
                                c->finished = true;
                                {
                                    std::lock_guard<std::mutex> lock(c->st->mu);
                                    if (c->st->active_menu == c->menu) c->st->active_menu = 0;
                                }
                                if (c->menu) { alg_widget_destroy(c->menu); c->menu = 0; }
                                auto fn = std::move(c->finish);
                                delete h;
                                if (fn) fn();
                            }
                        }
                    },
                    holder);
                return true;
            });
            picked_cmd = ctx->picked;
        }
    }
    if (out) out->m_int = picked_cmd;
}

void pmenu_close(Value*, int count, Value* args) {
    PopupMenuObj* obj = ensure_popup_menu_obj(args, count);
    auto rt = acquire_canvas_rt();
    if (!obj || !rt || !rt->alive.load(std::memory_order_acquire)) return;
    run_on_ui_sync(rt, [&]() {
        alg_widget m = 0;
        {
            std::lock_guard<std::mutex> lock(obj->st->mu);
            m = obj->st->active_menu;
        }
        if (m) algui_menu_close(m);
    });
}

#ifndef __E_STATIC_LIB
constexpr auto kOptArg = kOpt;

constexpr abi::arg_info tray_set_args[]{
    arg("提示文本", abi::sdt_text, "鼠标悬停托盘图标时的提示文字"),
    arg("图标路径", abi::sdt_text, "可选 PNG/SVG 路径，留空使用内置现代默认图标", kOptArg),
};

constexpr abi::arg_info tray_bind_args[]{
    arg("事件类型", abi::sdt_int, "1=左键单击, 2=左键双击, 3=右键点击"),
    arg("事件子程序", abi::sdt_sub_ptr, "无参数处理子程序"),
};

constexpr abi::arg_info sb_set_panel_args[]{
    arg("组件名称", abi::sdt_text, "状态条组件名称"),
    arg("面板索引", abi::sdt_int, "0 起面板下标"),
    arg("文本", abi::sdt_text, "要设置的新文本"),
};

constexpr abi::arg_info sb_get_panel_args[]{
    arg("组件名称", abi::sdt_text, "状态条组件名称"),
    arg("面板索引", abi::sdt_int, "0 起面板下标"),
};

constexpr abi::arg_info lv_get_chk_args[]{
    arg("组件名称", abi::sdt_text, "列表框组件名称"),
    arg("行索引", abi::sdt_int, "0 起行号"),
};

constexpr abi::arg_info lv_set_chk_args[]{
    arg("组件名称", abi::sdt_text, "列表框组件名称"),
    arg("行索引", abi::sdt_int, "0 起行号"),
    arg("是否勾选", abi::sdt_bool, "真=勾选，假=取消勾选"),
};

constexpr abi::arg_info copy_pmenu_args[]{arg("源菜单", kTypePopupMenu, "被复制的弹出菜单对象")};
constexpr abi::arg_info pmenu_add_args[]{
    arg("标题", abi::sdt_text, "菜单项文字"),
    arg("命令号", abi::sdt_int, "选中时返回的命令编号（省略自动递增）", kOptArg),
    arg("快捷键提示", abi::sdt_text, "右侧快捷键文字（如 Ctrl+S）", kOptArg),
    arg("禁用", abi::sdt_bool, "真=灰显不可选", kOptArg),
    arg("勾选", abi::sdt_bool, "真=左侧显示对勾", kOptArg),
};
constexpr abi::arg_info pmenu_sep_args[]{
    arg("父项索引", abi::sdt_int, "省略或 -1 表示顶层菜单", kOptArg),
};
constexpr abi::arg_info pmenu_sub_args[]{
    arg("父项索引", abi::sdt_int, "由 添加项 返回的父菜单项索引"),
    arg("标题", abi::sdt_text, "子菜单项文字"),
    arg("命令号", abi::sdt_int, "选中时返回的命令编号", kOptArg),
    arg("快捷键提示", abi::sdt_text, "右侧快捷键文字", kOptArg),
    arg("禁用", abi::sdt_bool, "真=灰显不可选", kOptArg),
    arg("勾选", abi::sdt_bool, "真=左侧显示对勾", kOptArg),
};
constexpr abi::arg_info pmenu_idx_bool_args[]{
    arg("项索引", abi::sdt_int, "由 添加项/添加子项 返回的索引"),
    arg("状态", abi::sdt_bool, "真或假"),
};
constexpr abi::arg_info pmenu_idx_args[]{
    arg("项索引", abi::sdt_int, "由 添加项/添加子项 返回的索引"),
};
constexpr abi::arg_info pmenu_popup_args[]{
    arg("X", abi::sdt_double, "弹出横坐标（省略默认窗口居中）", kOptArg),
    arg("Y", abi::sdt_double, "弹出纵坐标（省略默认窗口居中）", kOptArg),
};
#endif

} // namespace

} // namespace algui_lib::detail

using namespace algui_lib::detail;

EDK_DEFINE_NAMED_RAW_CMD(Algui, 113, algui_set_tray_icon, cmd_set_tray_icon,
    command("置托盘图标", "SetTrayIcon", "为主窗口设置系统托盘图标与悬停提示（图标路径留空使用内置图标）。", abi::sdt_bool, 2, tray_set_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 114, algui_remove_tray_icon, cmd_remove_tray_icon,
    command("移除托盘图标", "RemoveTrayIcon", "移除主窗口当前注册的系统托盘图标。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 115, algui_bind_tray_event, cmd_bind_tray_event,
    command("绑定托盘事件", "BindTrayEvent", "绑定系统托盘单击(1)、双击(2)或右键(3)事件子程序。", abi::sdt_bool, 2, tray_bind_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 116, algui_get_system_theme, cmd_get_system_theme,
    command("取系统深浅模式", "GetSystemTheme", "查询当前操作系统深浅色主题偏好（1=浅色，2=深色，0=未知）。", abi::sdt_int, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 117, algui_set_sb_panel_text, cmd_set_statusbar_panel_text,
    command("置状态条面板文本", "SetStatusBarPanelText", "按 0 起下标更新状态条指定面板的显示文本。", abi::sdt_bool, 3, sb_set_panel_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 118, algui_get_sb_panel_text, cmd_get_statusbar_panel_text,
    command("取状态条面板文本", "GetStatusBarPanelText", "按 0 起下标读取状态条指定面板的当前文本。", abi::sdt_text, 2, sb_get_panel_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 119, algui_get_list_row_checked, cmd_get_list_row_checked,
    command("取列表框行勾选", "GetListRowChecked", "读取开启复选框的列表框中指定行的勾选状态。", abi::sdt_bool, 2, lv_get_chk_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 120, algui_set_list_row_checked, cmd_set_list_row_checked,
    command("置列表框行勾选", "SetListRowChecked", "设置开启复选框的列表框中指定行的勾选状态。", abi::sdt_bool, 3, lv_set_chk_args))

EDK_DEFINE_NAMED_RAW_CMD(Algui, 121, algui_pmenu_ctor, pmenu_ctor,
    member_cmd("构造", "PopupMenu_ctor", "构造弹出菜单对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 122, algui_pmenu_copy, pmenu_copy,
    member_cmd("复制", "PopupMenu_copy", "复制弹出菜单对象。", abi::sdt_null, 1, copy_pmenu_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 123, algui_pmenu_dtor, pmenu_dtor,
    member_cmd("析构", "PopupMenu_dtor", "销毁弹出菜单对象。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 124, algui_pmenu_clear, pmenu_clear,
    member_cmd("清空", "Clear", "清空菜单中的全部条目。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 125, algui_pmenu_add_item, pmenu_add_item,
    member_cmd("添加项", "AddItem", "添加顶层菜单项，返回项索引。", abi::sdt_int, 5, pmenu_add_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 126, algui_pmenu_add_sep, pmenu_add_separator,
    member_cmd("添加分隔线", "AddSeparator", "添加菜单分隔条，返回项索引。", abi::sdt_int, 1, pmenu_sep_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 127, algui_pmenu_add_sub, pmenu_add_sub_item,
    member_cmd("添加子项", "AddSubItem", "在指定父菜单项下添加子菜单项，返回项索引。", abi::sdt_int, 6, pmenu_sub_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 128, algui_pmenu_set_chk, pmenu_set_checked,
    member_cmd("置项勾选", "SetItemChecked", "设置指定菜单项的勾选状态。", abi::sdt_null, 2, pmenu_idx_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 129, algui_pmenu_is_chk, pmenu_is_checked,
    member_cmd("取项勾选", "IsItemChecked", "查询指定菜单项是否已勾选。", abi::sdt_bool, 1, pmenu_idx_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 130, algui_pmenu_set_dis, pmenu_set_disabled,
    member_cmd("置项禁用", "SetItemDisabled", "设置指定菜单项是否禁用。", abi::sdt_null, 2, pmenu_idx_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 131, algui_pmenu_popup, pmenu_popup,
    member_cmd("弹出", "Popup", "在窗口指定坐标弹出菜单并等待选择，返回所选命令号（取消返回 -1）。", abi::sdt_int, 2, pmenu_popup_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 132, algui_pmenu_close, pmenu_close,
    member_cmd("关闭", "Close", "主动关闭当前已弹出的菜单。", abi::sdt_null, 0, nullptr))
