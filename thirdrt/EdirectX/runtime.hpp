#pragma once
#include "library.hpp"
#include <windows.h>
#include <edk/text.hpp>
#include <memory>
#include <array>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <utility>

namespace dx {
struct Args {
    V *data;
    int count;
    bool has(int i) const { return i >= 0 && i < count && data[i].m_dtDataType != abi::sdt_null; }
    int n(int i, int d = 0) const { return has(i) ? data[i].m_int : d; }
    float f(int i) const { return has(i) ? data[i].m_float : 0; }
    double real(int i) const { return has(i) ? data[i].m_double : 0; }
    std::wstring str(int i) const { return has(i) && data[i].m_pText ? edk::os::to_wide(data[i].m_pText) : L""; }
    HWND hwnd(int i) const {
        return reinterpret_cast<HWND>(
            has(i) && (data[i].m_dtDataType == abi::sdt_int_ptr || data[i].m_dtDataType == abi::sdt_int64)
                ? uintptr_t(data[i].m_intptr)
                : uintptr_t(uint32_t(n(i))));
    }
    void put(int i, int x) const {
        if (has(i) && data[i].m_pInt)
            *data[i].m_pInt = x;
    }
    template <class T> T *ptr(int i) const {
        return (i == 0 || has(i)) ? static_cast<T *>(data[i].m_pCompoundData) : nullptr;
    }
};
struct Object {
    virtual ~Object() = default;
};
using Ref = std::shared_ptr<Object>;
Ref get(int token);
int store(Ref obj);
template <class T> std::shared_ptr<T> object(Args a, int i = 0) {
    auto p = a.ptr<int>(i);
    return p ? std::dynamic_pointer_cast<T>(get(*p)) : nullptr;
}
void give(V &, Ref);
Ref visual(int);
Ref audio(int);
void graphics(int, V &, Args);
void input(int, V &, Args);
void sound(int, V &, Args);
} // namespace dx
