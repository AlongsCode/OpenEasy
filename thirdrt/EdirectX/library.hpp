#pragma once
#include <windows.h>
#include <commctrl.h>
#include <edk.hpp>
#include <edk/archive.hpp>
namespace abi = edk::abi;
// EDK only uses these markers to omit the receiver in typed command metadata.
namespace support_types {
struct CDXSurface {};
struct CDXScreen {};
} // namespace support_types
namespace dx {
using V = abi::mdata_inf;
void dispatch(int, V &, int, V *);
void clear();
template <int id> void entry(V *out, int count, V *args) noexcept {
    V result{};
    try {
        if (count && args)
            dispatch(id, result, count, args);
    } catch (...) {
        result = {};
    }
    if (out)
        *out = result;
}
} // namespace dx
