// AlGUI owns the program and its modal loops on one thread. Android's Looper
// only sends input and consumes completed pixels, even during a nested 载入.
#ifdef __ANDROID__

#include "android_scene.hpp"
#include "scene_editor.hpp"

#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <new>
#include <sys/eventfd.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

extern "C" int EStartup();
extern "C" void krnl_ShutdownUserProgram();

struct alg_mobile_scene {
    // The display slot remains immutable until the next scene_step. A reused
    // slot normally trails by two frames, so repair both dirty rectangles.
    struct Buffer {
        std::vector<uint8_t> pixels;
        uint64_t serial{};
        int stride{};

        void update(const alg_host_frame& f, const alg_host_frame& last) {
            const size_t bytes = size_t(f.stride_bytes) * f.height_px;
            const auto copy = [&](alg_rect r) {
                const int x = int(r.x), right = int(std::ceil(r.x + r.w));
                for (int y = int(r.y); y < r.y + r.h; ++y) {
                    const size_t offset = size_t(y) * f.stride_bytes + x * 4;
                    std::memcpy(pixels.data() + offset, f.bgra + offset, (right - x) * 4);
                }
            };
            if (pixels.size() != bytes || stride != f.stride_bytes ||
                last.width_px != f.width_px || last.height_px != f.height_px ||
                last.serial + 1 != f.serial || serial + 2 < f.serial) {
                pixels.assign(f.bgra, f.bgra + bytes);
            } else {
                if (serial != last.serial) copy(last.dirty_px);
                copy(f.dirty_px);
            }
            serial = f.serial;
            stride = f.stride_bytes;
        }
    };
    std::thread owner;
    int ready = -1;
    std::mutex mutex;
    int width, height;
    float scale;
    alg_engine engine{};
    bool stopping{}, finished{};
    alg_host_frame pending{};
    Buffer writing, displayed;
    SceneEditor editor{true};

    void notify() const {
        const uint64_t one = 1;
        while (write(ready, &one, sizeof one) < 0 && errno == EINTR) {}
    }
};

namespace {

using algui_lib::detail::creating;
using algui_lib::detail::current;

// The ERT program state is process-wide, including its shutdown callbacks.
std::atomic_flag program_active = ATOMIC_FLAG_INIT;

void ALG_CALL publish_frame(const alg_host_frame* frame, void* user) {
    auto& s = *static_cast<alg_mobile_scene*>(user);
    if (current) s.editor.sync(current->window);
    std::lock_guard lock(s.mutex);
    if (s.stopping || s.width != frame->width_px || s.height != frame->height_px) return;
    const bool notify = !s.pending.bgra;
    s.writing.update(*frame, s.pending);
    s.pending = *frame;
    s.pending.bgra = s.writing.pixels.data();
    if (notify) s.notify();
}

void run_program(alg_mobile_scene* s) {
    creating = s;
    EStartup();
    creating = nullptr;
    krnl_ShutdownUserProgram();
    {
        std::lock_guard lock(s->mutex);
        s->engine = 0;
        s->finished = true;
    }
    s->notify();
}

struct Input {
    enum Kind { Resize, Pointer, Cancel, Back, Edit } kind;
    int width{}, height{};
    float scale{};
    alg_pointer_event pointer{};
    SceneEdit edit{};
};

void ALG_CALL deliver_input(void* data) {
    const auto& input = *static_cast<Input*>(data);
    if (!current || current->main_closed || !creating) return;
    const auto window = current->window;
    bool tap = false;
    switch (input.kind) {
    case Input::Resize:
        alg_window_cancel_contacts(window);
        if (!alg_host_resize(window, input.width, input.height, input.scale)) alg_quit(current->engine);
        break;
    case Input::Pointer:
        tap = alg_window_inject_pointer(window, &input.pointer) && input.pointer.phase == ALG_POINTER_UP;
        break;
    case Input::Cancel: alg_window_cancel_contacts(window); break;
    case Input::Back: alg_host_back(window); break;
    case Input::Edit: creating->editor.apply(window, input.edit); break;
    }
    if (current && !current->main_closed &&
        creating->editor.sync(window, tap, &input.edit))
        creating->notify();
}

// Queue individual samples. A handler can enter a nested pump before returning.
int post_input(alg_mobile_scene* s, const Input& input) {
    if (!s) return 0;
    std::lock_guard lock(s->mutex);
    if (s->stopping || s->finished) return 0;
    if (input.kind == Input::Resize) {
        s->width = input.width;
        s->height = input.height;
        s->scale = input.scale;
        s->pending = {};
        if (!s->engine) return 1;
    }
    if (!s->engine) return 0;
    auto* data = new (std::nothrow) Input(input);
    if (data && alg_engine_post_ex(s->engine, deliver_input, data,
            [](void* p) { delete static_cast<Input*>(p); })) return 1;
    delete data;
    return 0;
}

} // namespace

namespace algui_lib::detail {

thread_local alg_mobile_scene* creating = nullptr;

bool attach_android_scene(alg_mobile_scene& s, Session& session) {
    if (!alg_host_set_present(session.window, publish_frame, &s)) return false;
    int w, h;
    float scale;
    {
        std::lock_guard lock(s.mutex);
        if (s.stopping) return false;
        // Publish before 创建完毕, which can itself open a modal window.
        s.engine = session.engine;
        w = s.width;
        h = s.height;
        scale = s.scale;
    }
    return alg_host_resize(session.window, w, h, scale) != 0;
}

} // namespace algui_lib::detail

alg_mobile_scene* scene_create(int width, int height, float scale) {
    if (program_active.test_and_set()) return nullptr;
    auto* s = new (std::nothrow) alg_mobile_scene;
    if (s && (s->ready = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) >= 0) {
        s->width = width;
        s->height = height;
        s->scale = scale;
        try {
            s->owner = std::thread(run_program, s);
            return s;
        } catch (const std::system_error&) {
            close(s->ready);
        }
    }
    delete s;
    program_active.clear();
    return nullptr;
}

int scene_resize(alg_mobile_scene* s, int width, int height, float scale) {
    return post_input(s, {Input::Resize, width, height, scale});
}
int scene_pointer(alg_mobile_scene* s, const alg_pointer_event* event) {
    return event && post_input(s, {Input::Pointer, 0, 0, 0, *event});
}
void scene_cancel(alg_mobile_scene* s) { post_input(s, {Input::Cancel}); }
int scene_back(alg_mobile_scene* s) { return post_input(s, {Input::Back}); }
int scene_wake_fd(alg_mobile_scene* s) { return s ? s->ready : -1; }
bool scene_editor_state(alg_mobile_scene* s, SceneEditorState& state) {
    return s && s->editor.take(state);
}
bool scene_edit(alg_mobile_scene* s, const SceneEdit& edit) {
    Input input{Input::Edit};
    input.edit = edit;
    return post_input(s, input);
}

int scene_step(alg_mobile_scene* s, alg_host_frame* frame) {
    if (!s || !frame) return -2;
    *frame = {};
    std::lock_guard lock(s->mutex);
    uint64_t count;
    while (read(s->ready, &count, sizeof count) < 0 && errno == EINTR) {}
    if (s->finished) return -2;
    if (s->pending.bgra) {
        std::swap(s->writing, s->displayed);
        *frame = s->pending;
        s->pending.bgra = nullptr;
    }
    return -1;
}

void scene_destroy(alg_mobile_scene* s) {
    if (!s) return;
    {
        std::lock_guard lock(s->mutex);
        s->stopping = true;
        if (s->engine) alg_engine_post(s->engine, [](void*) {
            if (current) alg_quit(current->engine);
        }, nullptr);
    }
    s->owner.join();
    close(s->ready);
    delete s;
    program_active.clear();
}

#endif
