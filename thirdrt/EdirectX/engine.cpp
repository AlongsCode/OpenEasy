#include "runtime.hpp"
#include <unordered_map>
#include <mutex>
namespace dx {
namespace {
// The original hidden fields are four bytes even on x64. Never truncate a pointer.
std::mutex guard;
std::unordered_map<int, Ref> objects;
unsigned serial = 0;
} // namespace
Ref get(int id) {
    std::lock_guard lock(guard);
    auto i = objects.find(id);
    return i == objects.end() ? nullptr : i->second;
}
int store(Ref obj) {
    if (!obj)
        return 0;
    std::lock_guard lock(guard);
    do {
        serial = (serial + 1) & 0x7fffffff;
    } while (!serial || objects.contains(int(serial)));
    objects.emplace(int(serial), std::move(obj));
    return int(serial);
}
void clear() {
    decltype(objects) expired;
    {
        std::lock_guard lock(guard);
        objects.swap(expired);
    }
}
void give(V &out, Ref obj) {
    auto *p = static_cast<int *>(edk::host::alloc(sizeof(int)));
    if (!p)
        return;
    try {
        *p = store(std::move(obj));
    } catch (...) {
        edk::host::free(p);
        throw;
    }
    out.m_pCompoundData = p;
}
void dispatch(int id, V &out, int count, V *args) {
    Args a{args, count};
    if (id >= 12 && id <= 60) {
        input(id, out, a);
        return;
    }
    auto *p = a.ptr<int>(0);
    if (!p)
        return;
    switch (id) {
    case 0:
    case 61:
    case 107:
    case 245:
        *p = store(visual(id));
        return;
    case 193:
    case 201:
    case 211:
    case 228:
        *p = store(audio(id));
        return;
    case 102:
    case 109: {
        auto *other = a.ptr<int>(1);
        if (other != p)
            *p = other ? store(get(*other)) : 0;
        return;
    }
    case 1:
    case 62:
    case 108:
    case 194:
    case 202:
    case 212:
    case 229:
    case 246: {
        decltype(objects)::node_type stale;
        {
            std::lock_guard lock(guard);
            stale = objects.extract(*p);
            *p = 0;
        }
        return;
    }
    }
    if (id >= 193 && id <= 244)
        sound(id, out, a);
    else
        graphics(id, out, a);
}
} // namespace dx
