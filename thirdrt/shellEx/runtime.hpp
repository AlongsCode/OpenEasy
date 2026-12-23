#pragma once
#include "library.hpp"
namespace shell_ext {
bool add(int, std::string_view, bool, bool);
void erase(int);
void update(int, std::string_view);
void style(int, int, std::string_view = {});
int font(int, void *);
bool drops(int, edk::variadic<int>);
bool tree(int, int, int);
int hotkey(int, int, int, int);
bool cancel(int, int);
std::intptr_t address(edk::variadic<edk::any_arg>);
} // namespace shell_ext
