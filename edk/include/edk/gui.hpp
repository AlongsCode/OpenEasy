#pragma once
#include <edk.hpp>

// Optional process-wide GUI service. GUI ids are tokens, never native pointers or HUNITs.
// Call run on the main thread. Text pointers are borrowed UTF-8 strings. The callback
// and user data remain owned by the caller until run returns. Zero vetoes Closing.
namespace edk::gui {
using Id = std::uintptr_t;
enum Backend : std::uint32_t { Win32 = 1 };
enum Kind : std::uint32_t { Frame = 1, Button = 2, Label = 3, Edit = 4 };
enum Event : std::uint32_t { Ready = 1, Click = 2, Closing = 3 };
struct Rect { std::int32_t x, y, width, height; };
using Callback = std::int32_t (EDK_WINAPI *)(void*, Id, std::uint32_t);

struct Table {
    std::uint32_t version, size, backend, reserved;
    std::int32_t (EDK_WINAPI *run)(Callback, void*);
    Id (EDK_WINAPI *create)(std::uint32_t, Id, Rect, const char*);
    std::int32_t (EDK_WINAPI *set_text)(Id, const char*);
    // Includes the NUL terminator. A short buffer is left untouched.
    std::size_t (EDK_WINAPI *copy_text)(Id, char*, std::size_t);
    std::int32_t (EDK_WINAPI *set_bounds)(Id, Rect);
    std::int32_t (EDK_WINAPI *enable)(Id, std::int32_t);
    std::int32_t (EDK_WINAPI *show)(Id, std::int32_t);
    Id (EDK_WINAPI *native)(Id);
    std::int32_t (EDK_WINAPI *destroy)(Id);
    void (EDK_WINAPI *quit)();
};
static_assert(sizeof(Table) == 16 + 10 * sizeof(void*));
inline const Table* query() noexcept {
    const auto value = host::notify(abi::NotifySys::NasGetGuiVTable);
    if (value < 4096 || value == abi::nr_err || value % alignof(Table)) return nullptr;
    auto table = reinterpret_cast<const Table*>(value);
    return table->version == 1 && table->size >= sizeof(Table) ? table : nullptr;
}
} // namespace edk::gui
