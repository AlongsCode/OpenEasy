#pragma once
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <edk.hpp>
#include <array>
#include <cmath>
#include <algorithm>
#include <memory>
#include <vector>
namespace abi = edk::abi;
namespace easygl {
inline HDC dc(int id) { return (HDC)(INT_PTR)id; }
inline HWND window(int id) { return (HWND)(INT_PTR)id; }
bool ok();
template <class T> std::vector<T> values(edk::array_view<T> a, size_t n) {
    if (a.size() < n)
        return {};
    std::vector<T> r(n);
    for (size_t i = 0; i < n; ++i)
        r[i] = a[i];
    return r;
}
using Raw = abi::mdata_inf;
void raw(int, Raw *, int, Raw *) noexcept;
int create(int);
bool current(int, int);
bool destroy(int);
void param(int, int, int, edk::any_arg);
int remove(std::optional<int>, edk::any_arg);
bool upload(int, int, int, int, int, int, edk::bytes_view);
bool image(std::string_view, std::optional<int>, int &, int &, bool);
void bitmap(int, int, float, float, float, float, edk::bytes_view);
bool outline(int, int, int, int, float, float, bool);
void shape(int, double = 0, double = 0, double = 0, int = 0, int = 0);
std::string error();
int curve(double, double, edk::array_view<double>);
int surface(double, double, int, double, double, edk::array_view<double>);
bool project(bool, double, double, double, edk::byref<double>, edk::byref<double>, edk::byref<double>);
bool model(std::string_view, int, void **);
} // namespace easygl
