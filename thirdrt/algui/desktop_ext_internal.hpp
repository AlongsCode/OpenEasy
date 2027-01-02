#pragma once

// AlGUI 桌面扩展内部共享结构与模态桥接辅助

#include "desktop_ext.hpp"
#include "canvas_api.hpp"
#include "page_navigation.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

namespace algui_lib::detail {

inline constexpr abi::data_type_t kTypePopupMenu = abi::local_type(4);
inline constexpr abi::data_type_t kTypeSubWindow = abi::local_type(5);

struct SubWindowCore {
    std::mutex mu;
    std::condition_variable cv;
    std::shared_ptr<CanvasRuntime> rt;
    alg_window win = 0;
    alg_window owner = 0;
    alg_decl_doc* doc = nullptr;
    Events actions;
    WidgetSlots slots;
    EventAdapter confirm = nullptr;
    bool confirming = false;
    Handler on_close_handler = nullptr;
    std::atomic<bool> open{false};
    std::atomic<int32_t> exit_code{0};
    bool modal_flag = false;
};

inline bool is_ui_thread_active() noexcept {
    return current != nullptr;
}

// 在 UI 线程中执行打开回调并等待完成标志（UI 线程走嵌套模态消息循环，后台线程投递到 UI 线程并用条件变量等待）
template <typename OpenFn>
bool run_modal_dialog_bridge(const std::shared_ptr<CanvasRuntime>& rt, OpenFn&& open_on_ui) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;

    struct ModalWait {
        std::mutex mu;
        std::condition_variable cv;
        std::atomic<bool> done{false};
        bool opened = false;
    };
    auto wait = std::make_shared<ModalWait>();
    auto finish = [wait]() {
        {
            std::lock_guard<std::mutex> lock(wait->mu);
            wait->done.store(true, std::memory_order_release);
        }
        wait->cv.notify_all();
    };

    if (is_ui_thread_active()) {
        alg_engine eng = current->engine;
        alg_window owner = current->window;
        if (!eng || !owner) return false;
        if (!open_on_ui(eng, owner, finish)) return false;
        auto pred = [](void* u) -> int32_t {
            auto* w = static_cast<ModalWait*>(u);
            return (w && !w->done.load(std::memory_order_acquire)) ? 1 : 0;
        };
        (void)alg_engine_run_modal(eng, pred, wait.get());
        return wait->done.load(std::memory_order_acquire);
    }

    // 非 UI 线程（例如 @异步 工作线程）：投递到 UI 线程打开，然后等待完成通知
    using OpenFnCopy = std::decay_t<OpenFn>;
    struct PostOpen {
        std::shared_ptr<CanvasRuntime> rt;
        std::shared_ptr<ModalWait> wait;
        OpenFnCopy fn;
        std::function<void()> finish;
    };
    auto* job = new PostOpen{rt, wait, std::forward<OpenFn>(open_on_ui), finish};
    auto exec = [](void* raw) {
        auto* j = static_cast<PostOpen*>(raw);
        if (!j || !j->rt || !j->rt->alive.load(std::memory_order_acquire) || !j->rt->engine || !j->rt->window) {
            if (j && j->finish) j->finish();
            return;
        }
        if (!j->fn(j->rt->engine, j->rt->window, j->finish)) {
            j->finish();
        }
    };
    auto rel = [](void* raw) { delete static_cast<PostOpen*>(raw); };

    alg_engine eng = 0;
    {
        std::lock_guard<std::mutex> lock(rt->mtx);
        eng = rt->engine;
    }
    if (!eng || !alg_engine_post_ex(eng, exec, job, rel)) {
        delete job;
        return false;
    }
    std::unique_lock<std::mutex> lock(wait->mu);
    wait->cv.wait(lock, [&]() {
        return wait->done.load(std::memory_order_acquire) || !rt->alive.load(std::memory_order_acquire);
    });
    return wait->done.load(std::memory_order_acquire);
}

} // namespace algui_lib::detail
