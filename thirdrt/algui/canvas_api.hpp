#pragma once

#include "algui_internal.hpp"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace algui_lib::detail {

struct PaintBoxSlot;

struct CanvasRuntime {
    std::atomic<bool> alive{true};
    alg_engine engine = 0;
    alg_window window = 0;
    alg_decl_doc* document = nullptr;
    Session* session = nullptr;

    std::mutex mtx;
    std::unordered_map<std::string, std::shared_ptr<PaintBoxSlot>> boxes;
    std::unordered_map<alg_widget, std::shared_ptr<PaintBoxSlot>> by_widget;

    CanvasRuntime();
    ~CanvasRuntime();
};

std::shared_ptr<CanvasRuntime> acquire_canvas_rt();
void init_canvas_runtime(Session& session, const char* layout_json);
void shutdown_canvas_runtime(const std::shared_ptr<CanvasRuntime>& rt);
bool bind_paint_box_paint_event(CanvasRuntime& rt, const std::string& id, Handler handler);
bool bind_paint_box_widget_paint_event(CanvasRuntime& rt, alg_widget widget, Handler handler);
void forget_canvas_subtree(CanvasRuntime& rt, alg_widget root);

bool dispatch_ui_text_set(const std::shared_ptr<CanvasRuntime>& rt,
                          const std::string& id, const std::string& text);
bool dispatch_ui_prop_set(const std::shared_ptr<CanvasRuntime>& rt,
                          const std::string& id, const std::string& key, const std::string& val);
void dispatch_ui_quit(const std::shared_ptr<CanvasRuntime>& rt);
std::string dispatch_ui_text_get(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id);
std::string dispatch_ui_prop_get(const std::shared_ptr<CanvasRuntime>& rt,
                                 const std::string& id, const std::string& key);

#ifndef __E_STATIC_LIB
void append_canvas_object_types(std::vector<abi::lib_data_type_info>& out);
#endif

// ----------------------------------------------------------------------------
// UI 线程跨线程安全派发器
// ----------------------------------------------------------------------------

template <typename Fn>
bool run_on_ui_sync(const std::shared_ptr<CanvasRuntime>& rt, Fn&& fn) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;
    if (current && current == rt->session) {
        fn();
        return true;
    }
    struct SyncJob {
        std::shared_ptr<CanvasRuntime> rt;
        Fn fn;
        std::mutex mtx;
        std::condition_variable cv;
        bool done = false;
        bool ran = false;
        SyncJob(std::shared_ptr<CanvasRuntime> r, Fn f)
            : rt(std::move(r)), fn(std::move(f)) {}
    };
    auto job = std::make_shared<SyncJob>(rt, std::forward<Fn>(fn));
    auto* heap_holder = new (std::nothrow) std::shared_ptr<SyncJob>(job);
    if (!heap_holder) return false;
    const auto exec = [](void* p) {
        auto* holder = static_cast<std::shared_ptr<SyncJob>*>(p);
        if (!holder || !*holder) return;
        auto j = *holder;
        if (j->rt && j->rt->alive.load(std::memory_order_acquire)) {
            j->fn();
            std::lock_guard<std::mutex> lk(j->mtx);
            j->ran = true;
            j->done = true;
        } else {
            std::lock_guard<std::mutex> lk(j->mtx);
            j->done = true;
        }
        j->cv.notify_all();
    };
    const auto release = [](void* p) {
        auto* holder = static_cast<std::shared_ptr<SyncJob>*>(p);
        if (!holder) return;
        if (auto j = *holder) {
            std::lock_guard<std::mutex> lk(j->mtx);
            if (!j->done) {
                j->done = true;
                j->cv.notify_all();
            }
        }
        delete holder;
    };
    if (!alg_engine_post_ex(rt->engine, exec, heap_holder, release)) {
        delete heap_holder;
        return false;
    }
    std::unique_lock<std::mutex> lk(job->mtx);
    job->cv.wait(lk, [&] { return job->done || !rt->alive.load(std::memory_order_acquire); });
    return job->ran;
}

template <typename Fn>
bool post_on_ui_async(const std::shared_ptr<CanvasRuntime>& rt, Fn&& fn) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;
    if (current && current == rt->session) {
        fn();
        return true;
    }
    struct AsyncJob {
        std::shared_ptr<CanvasRuntime> rt;
        Fn fn;
    };
    auto* job = new (std::nothrow) AsyncJob{rt, std::forward<Fn>(fn)};
    if (!job) return false;
    const auto exec = [](void* p) {
        auto* j = static_cast<AsyncJob*>(p);
        if (j && j->rt && j->rt->alive.load(std::memory_order_acquire)) j->fn();
    };
    const auto release = [](void* p) {
        delete static_cast<AsyncJob*>(p);
    };
    if (!alg_engine_post_ex(rt->engine, exec, job, release)) {
        delete job;
        return false;
    }
    return true;
}

} // namespace algui_lib::detail
