#pragma once

// UnitBase 按需分配的反射/原生消息回调表与签名适配器。

#ifndef _WIN32
#error "edk/os/win32/detail/unit_callbacks.hpp is Windows-only."
#endif

#include "../subclass.hpp"

#include <functional>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace edk::os::win32::detail {

struct UnitCallbackTable {
    std::unordered_map<WORD, std::function<bool(WORD, LRESULT&)>>                command_handlers;
    std::unordered_map<UINT, std::function<bool(const NMHDR*, LRESULT&)>>        notify_handlers;
    std::function<bool(UINT, HDC, LRESULT&)>                                     ctlcolor_handler;
    std::function<bool(DRAWITEMSTRUCT*, LRESULT&)>                               draw_item_handler;
    std::function<bool(MEASUREITEMSTRUCT*, LRESULT&)>                            measure_item_handler;
    std::function<bool(DELETEITEMSTRUCT*, LRESULT&)>                             delete_item_handler;
    std::function<bool(COMPAREITEMSTRUCT*, LRESULT&)>                            compare_item_handler;
    std::function<bool(UINT, WORD, WORD, LRESULT&)>                              scroll_handler;
    std::unordered_map<UINT, std::function<bool(HWND, WPARAM, LPARAM, LRESULT&)>> raw_msg_handlers;

    template <typename Fn>
    void set_command(WORD notifyCode, Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        command_handlers[notifyCode] = [f = DecayFn(std::forward<Fn>(fn))](WORD ctrlId, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, WORD, LRESULT&>) {
                return f(ctrlId, res);
            } else if constexpr (std::is_invocable_r_v<bool, DecayFn&, LRESULT&>) {
                (void)ctrlId;
                return f(res);
            } else if constexpr (std::is_invocable_v<DecayFn&, WORD>) {
                using R = std::invoke_result_t<DecayFn&, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(ctrlId);
                } else if constexpr (std::is_void_v<R>) {
                    f(ctrlId);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(ctrlId));
                    return true;
                }
            } else {
                (void)ctrlId;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_notify(UINT notifyCode, Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        notify_handlers[notifyCode] = [f = DecayFn(std::forward<Fn>(fn))](const NMHDR* nm, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_v<DecayFn&, const NMHDR*, LRESULT&>) {
                using R = std::invoke_result_t<DecayFn&, const NMHDR*, LRESULT&>;
                if constexpr (std::is_same_v<R, bool>) {
                    return f(nm, res);
                } else if constexpr (std::is_void_v<R>) {
                    f(nm, res);
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(nm, res));
                    return true;
                }
            } else if constexpr (std::is_invocable_v<DecayFn&, const NMHDR*>) {
                using R = std::invoke_result_t<DecayFn&, const NMHDR*>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(nm);
                } else if constexpr (std::is_void_v<R>) {
                    f(nm);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(nm));
                    return true;
                }
            } else {
                (void)nm;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_ctlcolor(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        ctlcolor_handler = [f = DecayFn(std::forward<Fn>(fn))](UINT origMsg, HDC hdc, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, UINT, HDC, LRESULT&>) {
                return f(origMsg, hdc, res);
            } else if constexpr (std::is_invocable_r_v<HBRUSH, DecayFn&, UINT, HDC>) {
                HBRUSH br = f(origMsg, hdc);
                if (!br) return false;
                res = reinterpret_cast<LRESULT>(br);
                return true;
            } else {
                (void)origMsg;
                HBRUSH br = f(hdc);
                if (!br) return false;
                res = reinterpret_cast<LRESULT>(br);
                return true;
            }
        };
    }

    template <typename Fn>
    void set_draw_item(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        draw_item_handler = [f = DecayFn(std::forward<Fn>(fn))](DRAWITEMSTRUCT* dis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, DRAWITEMSTRUCT*, LRESULT&>) {
                return f(dis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, DRAWITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(dis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(dis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(dis));
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_measure_item(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        measure_item_handler = [f = DecayFn(std::forward<Fn>(fn))](MEASUREITEMSTRUCT* mis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, MEASUREITEMSTRUCT*, LRESULT&>) {
                return f(mis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, MEASUREITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(mis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(mis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(mis));
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_delete_item(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        delete_item_handler = [f = DecayFn(std::forward<Fn>(fn))](DELETEITEMSTRUCT* dis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, DELETEITEMSTRUCT*, LRESULT&>) {
                return f(dis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, DELETEITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(dis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(dis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(dis));
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_compare_item(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        compare_item_handler = [f = DecayFn(std::forward<Fn>(fn))](COMPAREITEMSTRUCT* cis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, COMPAREITEMSTRUCT*, LRESULT&>) {
                return f(cis, res);
            } else {
                res = static_cast<LRESULT>(f(cis));
                return true;
            }
        };
    }

    template <typename Fn>
    void set_scroll(Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        scroll_handler = [f = DecayFn(std::forward<Fn>(fn))](UINT origMsg, WORD scrollCode, WORD pos, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, UINT, WORD, WORD, LRESULT&>) {
                return f(origMsg, scrollCode, pos, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, UINT, WORD, WORD>) {
                using R = std::invoke_result_t<DecayFn&, UINT, WORD, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(origMsg, scrollCode, pos);
                } else if constexpr (std::is_void_v<R>) {
                    f(origMsg, scrollCode, pos);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(origMsg, scrollCode, pos));
                    return true;
                }
            } else {
                (void)origMsg;
                using R = std::invoke_result_t<DecayFn&, WORD, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(scrollCode, pos);
                } else if constexpr (std::is_void_v<R>) {
                    f(scrollCode, pos);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(scrollCode, pos));
                    return true;
                }
            }
        };
    }

    template <typename Fn>
    void set_msg(UINT msg, Fn&& fn) {
        using DecayFn = std::decay_t<Fn>;
        raw_msg_handlers[msg] = [f = DecayFn(std::forward<Fn>(fn))](HWND hWnd, WPARAM wParam, LPARAM lParam, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, HWND, WPARAM, LPARAM, LRESULT&>) {
                return f(hWnd, wParam, lParam, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, HWND, WPARAM, LPARAM>) {
                using R = std::invoke_result_t<DecayFn&, HWND, WPARAM, LPARAM>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(hWnd, wParam, lParam);
                } else if constexpr (std::is_void_v<R>) {
                    f(hWnd, wParam, lParam);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(hWnd, wParam, lParam));
                    return true;
                }
            } else if constexpr (std::is_invocable_r_v<bool, DecayFn&, WPARAM, LPARAM, LRESULT&>) {
                (void)hWnd;
                return f(wParam, lParam, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, WPARAM, LPARAM>) {
                (void)hWnd;
                using R = std::invoke_result_t<DecayFn&, WPARAM, LPARAM>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(wParam, lParam);
                } else if constexpr (std::is_void_v<R>) {
                    f(wParam, lParam);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(wParam, lParam));
                    return true;
                }
            } else {
                (void)hWnd;
                (void)wParam;
                (void)lParam;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

    static void dispatch_nc_destroy(
        const std::unique_ptr<UnitCallbackTable>& table,
        HWND hWnd, WPARAM wParam, LPARAM lParam)
    {
        if (!table) return;
        if (const auto it = table->raw_msg_handlers.find(WM_NCDESTROY);
            it != table->raw_msg_handlers.end() && it->second) {
            auto fn = it->second;
            LRESULT ignored = 0;
            fn(hWnd, wParam, lParam, ignored);
        }
    }

    static bool dispatch(
        const std::unique_ptr<UnitCallbackTable>& table,
        HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result)
    {
        if (!table) return false;

        // 1. Check raw message lambda first (copy std::function to stay re-entrancy safe).
        if (const auto it = table->raw_msg_handlers.find(msg);
            it != table->raw_msg_handlers.end() && it->second) {
            auto fn = it->second;
            if (fn(hWnd, wParam, lParam, result)) return true;
        }

        // 2. Check semantic reflected lambda callbacks.
        if (!is_reflected_msg(msg) || !table) return false;

        const UINT origMsg = unreflect_msg(msg);
        switch (origMsg) {
        case WM_COMMAND: {
            const WORD notifyCode = HIWORD(wParam);
            const WORD ctrlId = LOWORD(wParam);
            if (const auto it = table->command_handlers.find(notifyCode);
                it != table->command_handlers.end() && it->second) {
                auto fn = it->second;
                if (fn(ctrlId, result)) return true;
            }
            return false;
        }
        case WM_NOTIFY: {
            if (lParam == 0) return false;
            const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
            if (const auto it = table->notify_handlers.find(nm->code);
                it != table->notify_handlers.end() && it->second) {
                auto fn = it->second;
                if (fn(nm, result)) return true;
            }
            return false;
        }
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC: {
            if (table->ctlcolor_handler) {
                auto fn = table->ctlcolor_handler;
                if (fn(origMsg, reinterpret_cast<HDC>(wParam), result)) return true;
            }
            return false;
        }
        case WM_DRAWITEM: {
            if (lParam != 0 && table->draw_item_handler) {
                auto fn = table->draw_item_handler;
                if (fn(reinterpret_cast<DRAWITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_MEASUREITEM: {
            if (lParam != 0 && table->measure_item_handler) {
                auto fn = table->measure_item_handler;
                if (fn(reinterpret_cast<MEASUREITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_DELETEITEM: {
            if (lParam != 0 && table->delete_item_handler) {
                auto fn = table->delete_item_handler;
                if (fn(reinterpret_cast<DELETEITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_COMPAREITEM: {
            if (lParam != 0 && table->compare_item_handler) {
                auto fn = table->compare_item_handler;
                if (fn(reinterpret_cast<COMPAREITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_HSCROLL:
        case WM_VSCROLL: {
            if (table->scroll_handler) {
                auto fn = table->scroll_handler;
                if (fn(origMsg, LOWORD(wParam), HIWORD(wParam), result)) return true;
            }
            return false;
        }
        default:
            return false;
        }
    }
};

} // namespace edk::os::win32::detail
