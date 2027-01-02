#include "workspace_internal.h"
#include <edk/window_service.hpp>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace workspace {
namespace {
using namespace detail;

HWND resolve_window_arg(const abi::mdata_inf &arg) {
    const auto dt = arg.m_dtDataType & ~abi::dt_is_var;
    const bool is_var = (arg.m_dtDataType & abi::dt_is_var) != 0u;
    if (dt == abi::sdt_int) {
        int32_t v = is_var ? (arg.m_pInt ? *arg.m_pInt : 0) : arg.m_int;
        return reinterpret_cast<HWND>(static_cast<uintptr_t>(static_cast<uint32_t>(v)));
    }
    if (dt == abi::sdt_int64) {
        int64_t v = is_var ? (arg.m_pInt64 ? *arg.m_pInt64 : 0) : arg.m_int64;
        return reinterpret_cast<HWND>(static_cast<uintptr_t>(v));
    }
    // Accept a Window unit directly (e.g. 菜单条.绑定窗口 (_启动窗口))
    abi::munit u = is_var ? (arg.m_pUnit ? *arg.m_pUnit : abi::munit{}) : arg.m_unit;
    if (u.form_id || u.unit_id) {
        auto hunit = static_cast<abi::hunit_t>(notify(N::NrsGetUnitPtr, u.form_id, u.unit_id));
        if (hunit && hunit != abi::nr_err) {
            return reinterpret_cast<HWND>(notify(N::NasGetHwndOfCwndObject, hunit));
        }
    }
    return nullptr;
}

bool read_opt_bool(const abi::mdata_inf *args, int count, int idx, bool fallback) {
    if (idx >= count || args[idx].m_dtDataType == abi::sdt_null) return fallback;
    const bool is_var = (args[idx].m_dtDataType & abi::dt_is_var) != 0u;
    return (is_var ? (args[idx].m_pBool ? *args[idx].m_pBool : 0) : args[idx].m_bool) != 0;
}

int read_opt_int(const abi::mdata_inf *args, int count, int idx, int fallback) {
    if (idx >= count || args[idx].m_dtDataType == abi::sdt_null) return fallback;
    const bool is_var = (args[idx].m_dtDataType & abi::dt_is_var) != 0u;
    return is_var ? (args[idx].m_pInt ? *args[idx].m_pInt : fallback) : args[idx].m_int;
}

void apply_classic_theme_tree(HWND root, bool classic) {
    if (!root || !IsWindow(root)) return;
    using SetThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
    static SetThemeFn pSetWindowTheme = []() -> SetThemeFn {
        HMODULE uxt = LoadLibraryW(L"uxtheme.dll");
        return uxt ? reinterpret_cast<SetThemeFn>(GetProcAddress(uxt, "SetWindowTheme")) : nullptr;
    }();
    if (!pSetWindowTheme) return;
    const wchar_t *sub = classic ? L"" : nullptr;
    pSetWindowTheme(root, sub, sub);
    struct Ctx {
        SetThemeFn fn;
        const wchar_t *sub;
    } ctx{pSetWindowTheme, sub};
    EnumChildWindows(
        root,
        [](HWND ch, LPARAM lp) -> BOOL {
            auto *c = reinterpret_cast<Ctx *>(lp);
            c->fn(ch, c->sub, c->sub);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

} // namespace

void execute(Op op, abi::mdata_inf *ret, int count, abi::mdata_inf *args) {
    // Non-visual DynamicMenuBar handle operations (args[0] is compound handle slot holding HWND)
    if (op >= DynBindWindow && op <= DynDockSide) {
        auto *slot = edk::get_compound_param<HWND>(args[0]);
        if (!slot) return;
        switch (op) {
        case DynBindWindow: {
            if (count < 2) return;
            HWND target = resolve_window_arg(args[1]);
            if (!target || !IsWindow(target)) return;
            HWND root = GetAncestor(target, GA_ROOT);
            if (!root || !IsWindow(root)) root = target;
            const bool allow_float = read_opt_bool(args, count, 2, true);
            const bool allow_vert = read_opt_bool(args, count, 3, true);
            HWND host = root;
            if (auto dock = find_dock_in_frame(root)) host = dock->hwnd;
            auto bar = attach_menubar_internal(root, host, allow_float, allow_vert);
            if (bar && bar->hwnd) {
                *slot = bar->hwnd;
                ret->m_bool = TRUE;
            }
            return;
        }
        case DynUnbind: {
            if (*slot && IsWindow(*slot)) {
                auto bar = state(*slot);
                HWND owner = bar ? bar->owner : nullptr;
                DestroyWindow(*slot);
                if (owner && IsWindow(owner)) {
                    if (auto dock = state(owner); dock && dock->kind == Kind::Dock)
                        arrange(dock);
                    else
                        refit_siblings(owner);
                }
            }
            *slot = nullptr;
            return;
        }
        case DynFloat:
            if (auto bar = state(*slot); bar && bar->menu) floating(*bar, true);
            return;
        case DynDock:
            if (auto bar = state(*slot); bar && bar->menu) {
                dock_bar_to_side(*bar, read_opt_int(args, count, 1, 0));
            }
            return;
        case DynRefresh:
            if (auto bar = state(*slot); bar && bar->menu) {
                bar->menu->update();
                if (is_dock_parent(*bar))
                    arrange(state(bar->owner));
                else
                    place_standalone_menubar(*bar);
                fill_single(*bar);
            }
            return;
        case DynIsFloating:
            if (auto bar = state(*slot); bar && bar->menu) ret->m_bool = bar->floating ? TRUE : FALSE;
            return;
        case DynDockSide:
            if (auto bar = state(*slot); bar && bar->menu) ret->m_int = bar->edge ? bar->edge : 3;
            return;
        default:
            return;
        }
    }

    auto s = lookup(args[0].m_unit);
    if (!s || !s->ready) return;
    HWND client = s->client;
    if ((op <= Previous || op == CreateFromTemplate || op == DocumentCount) && !client) return;
    if (((op >= Close && op <= Size) || op == SetTabColor) && !s->document) return;
    if ((op == Float || op == Dock || op == DockBeside || op == IsFloating || op == DockSide ||
         op == CombineWith || op == Uncombine || op == PaneClientSize) &&
        s->kind != Kind::Pane)
        return;
    if ((op == FloatMenu || op == DockMenu || op == RefreshMenu || op == SaveLayout || op == LoadLayout ||
         op == AttachStatusBar || op == SetClassicTheme) &&
        s->kind != Kind::Dock)
        return;

    auto instantiate_from = [&](const Ref &source, const char *opt_title) {
        if (!source || source->kind != Kind::Document || source->document || GetParent(source->hwnd) != s->hwnd)
            return;
        ShowWindow(source->hwnd, SW_HIDE);
        auto id = notify(edk::runtime::instantiate_unit_tree, source->id.form, source->id.unit);
        if (!id || id == abi::nr_err) return;
        abi::munit ref{source->id.form, static_cast<abi::dword_t>(id)};
        auto child = lookup(ref);
        if (!child || !child->document) return;
        if (opt_title) set_title(*child, opt_title);
        if (auto manager = child->workspace.lock(); manager && manager->classic_theme)
            apply_classic_theme_tree(child->hwnd, true);
        s->doc_order.push_back(child->hwnd);
        ShowWindow(child->hwnd, SW_SHOW);
        if (child->maximized)
            SendMessageW(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(child->hwnd), 0);
        SendMessageW(client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(child->hwnd), 0);
        if (!child->hwnd) return;
        child->ready = true;
        child->fire(0);
        if (child->ready &&
            reinterpret_cast<HWND>(SendMessageW(client, WM_MDIGETACTIVE, 0, 0)) == child->hwnd)
            child->fire(4);
        sync_doc_tabs(*s);
        if (child->ready) ret->m_unit = ref;
    };

    switch (op) {
    case Create: {
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto source = state(w);
            if (!source || source->kind != Kind::Document) continue;
            const char *title = (count > 1 && args[1].m_dtDataType == abi::sdt_text) ? args[1].m_pText : nullptr;
            instantiate_from(source, title);
            return;
        }
        break;
    }
    case CreateFromTemplate: {
        if (count < 2) break;
        auto source = lookup(args[1].m_unit);
        const char *title = (count > 2 && args[2].m_dtDataType == abi::sdt_text) ? args[2].m_pText : nullptr;
        instantiate_from(source, title);
        break;
    }
    case DocumentCount: {
        int n = 0;
        for (HWND ch = GetWindow(client, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
            if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
            if (auto doc = state(ch); doc && doc->document) ++n;
        }
        ret->m_int = n;
        break;
    }
    case SetTabColor: {
        if (count < 2) break;
        int col = read_opt_int(args, count, 1, -1);
        s->tab_color = (col < 0) ? CLR_INVALID : static_cast<COLORREF>(col & 0x00FFFFFF);
        if (HWND mdi_parent = GetParent(s->owner); mdi_parent && IsWindow(mdi_parent)) {
            if (auto host = state(mdi_parent); host && host->kind == Kind::Client)
                PostMessageW(mdi_parent, layout_tabs, 0, 0);
        }
        break;
    }
    case Current:
        if (auto child = state(reinterpret_cast<HWND>(SendMessageW(client, WM_MDIGETACTIVE, 0, 0))))
            ret->m_unit = {child->id.form, child->id.unit};
        break;
    case Cascade:
        SendMessageW(client, WM_MDICASCADE, 0, 0);
        break;
    case Horizontal:
    case Vertical:
        SendMessageW(client, WM_MDITILE, op == Horizontal ? MDITILE_HORIZONTAL : MDITILE_VERTICAL, 0);
        break;
    case Icons:
        SendMessageW(client, WM_MDIICONARRANGE, 0, 0);
        break;
    case Next:
    case Previous:
        SendMessageW(client, WM_MDINEXT, 0, op == Previous);
        break;
    case Close:
        SendMessageW(s->hwnd, WM_CLOSE, 0, 0);
        break;
    case Activate:
        SendMessageW(s->owner, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(s->hwnd), 0);
        break;
    case FindControl: {
        if (count < 3 || !args[2].m_pUnit) break;
        auto ref = args[0].m_unit;
        auto source = args[1].m_unit;
        if (source.form_id != ref.form_id) break;
        auto type = notify(N::NrsGetUnitDataType, source.form_id, source.unit_id);
        if (!type || type == abi::nr_err || type != args[1].m_dtDataType ||
            type != (args[2].m_dtDataType & ~abi::dt_is_var))
            break;
        auto id = notify(edk::runtime::find_unit_copy, abi::NotifyPtr(&ref), source.unit_id);
        if (id && id != abi::nr_err) {
            abi::munit match{ref.form_id, static_cast<abi::dword_t>(id)};
            memcpy(args[2].m_pUnit, &match, sizeof(match));
            ret->m_bool = TRUE;
        }
        break;
    }
    case Size:
    case PaneClientSize: {
        auto r = area(s->hwnd);
        if (count >= 3 && args[1].m_pInt && args[2].m_pInt) {
            *args[1].m_pInt = r.right;
            *args[2].m_pInt = r.bottom;
        }
        break;
    }
    case Float:
    case Dock:
        floating(*s, op == Float);
        break;
    case Arrange:
        arrange(s);
        break;
    case FloatMenu:
        if (auto bar = state(s->menu_bar); bar && bar->menu) floating(*bar, true);
        break;
    case DockMenu:
        if (auto bar = state(s->menu_bar); bar && bar->menu) {
            dock_bar_to_side(*bar, read_opt_int(args, count, 1, 0));
        }
        break;
    case RefreshMenu: {
        HWND old_bar = s->menu_bar;
        auto before = state(old_bar);
        const int old_thick = (before && before->menu) ? before->menu->thickness() : -1;
        sync_menu(s);
        auto after = state(s->menu_bar);
        const int new_thick = (after && after->menu) ? after->menu->thickness() : -1;
        if (s->menu_bar != old_bar || new_thick != old_thick) {
            arrange(s);
        }
        break;
    }
    case DockBeside: {
        if (count < 2) break;
        auto target = lookup(args[1].m_unit);
        if (!target || target->kind != Kind::Pane || target->hwnd == s->hwnd || target->owner != s->owner) break;
        const bool on_right = read_opt_bool(args, count, 2, true);
        if (!target->measured) measure(*target);
        if (!s->measured) measure(*s);
        s->edge = target->edge;
        s->row_id = target->row_id;
        s->col_order = on_right ? (target->col_order + 5) : (target->col_order - 5);
        if (s->floating) {
            floating(*s, false);
        } else {
            SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                         SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (is_dock_parent(*s)) arrange(state(s->owner));
        }
        break;
    }
    case IsFloating:
        ret->m_bool = s->floating ? TRUE : FALSE;
        break;
    case DockSide:
        ret->m_int = s->edge ? s->edge : s->props.side;
        break;
    case CombineWith: {
        if (count < 2 || s->band()) break;
        auto master = lookup(args[1].m_unit);
        if (!master || master->kind != Kind::Pane || master->band() || master->hwnd == s->hwnd ||
            master->owner != s->owner)
            break;
        // Avoid cycle if master was previously secondary to s
        if (master->combo_master.lock() == s) master->combo_master.reset();
        if (!master->measured) measure(*master);
        if (!s->measured) measure(*s);
        master->combo_permille = std::clamp<int>(read_opt_int(args, count, 2, 500), 150, 850);
        if (master->floating) floating(*master, false);
        s->edge = master->edge ? master->edge : 1;
        s->combo_master = master;
        if (s->floating) {
            floating(*s, false);
            s->combo_master = master;
        }
        SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(*s)) arrange(state(s->owner));
        break;
    }
    case Uncombine: {
        s->combo_master.reset();
        if (is_dock_parent(*s)) {
            for (auto ch = GetWindow(s->owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (auto u = state(ch); u && u->combo_master.lock() == s) {
                    u->combo_master.reset();
                    SetWindowPos(u->hwnd, nullptr, 0, 0, 0, 0,
                                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
        SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(*s)) arrange(state(s->owner));
        break;
    }
    case AttachStatusBar: {
        HWND sb = (count >= 2) ? resolve_window_arg(args[1]) : nullptr;
        s->status_bar = (sb && IsWindow(sb)) ? sb : nullptr;
        if (s->classic_theme && s->status_bar) apply_classic_theme_tree(s->status_bar, true);
        fit(*s);
        arrange(s);
        break;
    }
    case SetClassicTheme: {
        s->classic_theme = read_opt_bool(args, count, 1, true);
        apply_classic_theme_tree(s->hwnd, s->classic_theme);
        if (s->status_bar && IsWindow(s->status_bar)) apply_classic_theme_tree(s->status_bar, s->classic_theme);
        if (s->owner && IsWindow(s->owner)) {
            for (HWND ch = GetWindow(s->owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (ch == s->hwnd) continue;
                wchar_t cls[64]{};
                if (GetClassNameW(ch, cls, 64) > 0 && _wcsicmp(cls, STATUSCLASSNAMEW) == 0)
                    apply_classic_theme_tree(ch, s->classic_theme);
            }
        }
        break;
    }
    case SaveLayout: {
        std::ostringstream oss;
        oss << "WKS_LAYOUT_V1\n";
        if (auto bar = state(s->menu_bar); bar && bar->menu) {
            RECT wr{};
            GetWindowRect(outer_hwnd(*bar), &wr);
            oss << "MENU|" << (bar->edge ? bar->edge : 3) << '|' << (bar->floating ? 1 : 0) << '|' << wr.left
                << '|' << wr.top << '|' << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << '\n';
        }
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = state(w);
            if (!p || p->kind != Kind::Pane || p->menu) continue;
            if (!p->measured) measure(*p);
            RECT wr{};
            GetWindowRect(outer_hwnd(*p), &wr);
            auto master = p->combo_master.lock();
            const uint32_t mid = master ? master->id.unit : 0u;
            oss << "PANE|" << p->id.unit << '|' << (p->edge ? p->edge : p->props.side) << '|' << p->row_id
                << '|' << p->col_order << '|' << p->width << '|' << p->height << '|' << (p->floating ? 1 : 0)
                << '|' << (IsWindowVisible(outer_hwnd(*p)) ? 1 : 0) << '|' << wr.left << '|' << wr.top << '|'
                << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << '|' << mid << '|'
                << p->combo_permille << '\n';
        }
        // Also serialize currently floating panes owned by this DockManager
        for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = mini_frame_unit(w);
            if (!p) p = state(w);
            if (!p || p->kind != Kind::Pane || p->menu || !p->floating || p->owner != s->hwnd) continue;
            RECT wr{};
            GetWindowRect(outer_hwnd(*p), &wr);
            oss << "PANE|" << p->id.unit << '|' << (p->edge ? p->edge : p->props.side) << '|' << p->row_id
                << '|' << p->col_order << '|' << p->width << '|' << p->height << "|1|"
                << (IsWindowVisible(outer_hwnd(*p)) ? 1 : 0) << '|' << wr.left << '|' << wr.top << '|'
                << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << "|0|" << p->combo_permille << '\n';
        }
        ret->m_pText = edk::host::clone_text(oss.str());
        break;
    }
    case LoadLayout: {
        if (count < 2 || args[1].m_dtDataType == abi::sdt_null) break;
        const bool is_var = (args[1].m_dtDataType & abi::dt_is_var) != 0u;
        const char *raw = is_var ? (args[1].m_ppText ? *args[1].m_ppText : nullptr) : args[1].m_pText;
        if (!raw || std::strncmp(raw, "WKS_LAYOUT_V1", 13) != 0) break;

        // Collect all panes belonging to this DockManager (docked + currently floating)
        std::map<uint32_t, Ref> pane_by_id;
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            if (auto p = state(w); p && p->kind == Kind::Pane && !p->menu && p->id.unit)
                pane_by_id[p->id.unit] = p;
        }
        for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = mini_frame_unit(w);
            if (!p) p = state(w);
            if (p && p->kind == Kind::Pane && !p->menu && p->floating &&
                p->owner == s->hwnd && p->id.unit) {
                pane_by_id[p->id.unit] = p;
            }
        }

        std::istringstream iss(raw);
        std::string line;
        std::getline(iss, line); // header
        struct PendingCombo {
            Ref sec;
            uint32_t master_id;
        };
        std::vector<PendingCombo> combos;

        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> tok;
            std::istringstream ls(line);
            std::string part;
            while (std::getline(ls, part, '|')) tok.push_back(part);

            if (tok.size() >= 7 && tok[0] == "MENU") {
                if (auto bar = state(s->menu_bar); bar && bar->menu) {
                    int edge = std::clamp(std::atoi(tok[1].c_str()), 1, 4);
                    bool fl = std::atoi(tok[2].c_str()) != 0;
                    int fx = std::atoi(tok[3].c_str()), fy = std::atoi(tok[4].c_str());
                    int fw = std::atoi(tok[5].c_str()), fh = std::atoi(tok[6].c_str());
                    bar->edge = edge;
                    floating(*bar, fl);
                    if (fl && fw > 40 && fh > 20) {
                        SetWindowPos(outer_hwnd(*bar), HWND_TOP, fx, fy, fw, fh, SWP_NOACTIVATE);
                    }
                }
            } else if (tok.size() >= 15 && tok[0] == "PANE") {
                uint32_t uid = static_cast<uint32_t>(std::strtoul(tok[1].c_str(), nullptr, 10));
                auto it = pane_by_id.find(uid);
                if (it == pane_by_id.end()) continue;
                auto &p = it->second;
                p->measured = true;
                p->edge = std::clamp(std::atoi(tok[2].c_str()), 1, 4);
                p->row_id = std::atoi(tok[3].c_str());
                p->col_order = std::atoi(tok[4].c_str());
                p->width = std::max(48, std::atoi(tok[5].c_str()));
                p->height = std::max(24, std::atoi(tok[6].c_str()));
                bool fl = std::atoi(tok[7].c_str()) != 0;
                bool vis = std::atoi(tok[8].c_str()) != 0;
                int fx = std::atoi(tok[9].c_str()), fy = std::atoi(tok[10].c_str());
                int fw = std::atoi(tok[11].c_str()), fh = std::atoi(tok[12].c_str());
                uint32_t mid = static_cast<uint32_t>(std::strtoul(tok[13].c_str(), nullptr, 10));
                p->combo_permille = std::clamp(std::atoi(tok[14].c_str()), 150, 850);
                p->combo_master.reset();
                floating(*p, fl);
                if (fl && fw > 40 && fh > 24) {
                    SetWindowPos(outer_hwnd(*p), HWND_TOP, fx, fy, fw, fh, SWP_NOACTIVATE);
                }
                ShowWindow(outer_hwnd(*p), vis ? SW_SHOWNA : SW_HIDE);
                ShowWindow(p->hwnd, vis ? SW_SHOWNA : SW_HIDE);
                if (mid && !fl) combos.push_back({p, mid});
            }
        }
        for (auto &c : combos) {
            auto mit = pane_by_id.find(c.master_id);
            if (mit != pane_by_id.end() && mit->second != c.sec) {
                c.sec->combo_master = mit->second;
                c.sec->edge = mit->second->edge;
                SetWindowPos(c.sec->hwnd, nullptr, 0, 0, 0, 0,
                             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        s->bands_normalized = true;
        arrange(s);
        ret->m_bool = TRUE;
        break;
    }
    default:
        break;
    }
}

} // namespace workspace
