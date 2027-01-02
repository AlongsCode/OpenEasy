#pragma once
#ifndef EDK_OS_WIN32_UI_HELP_HPP
#define EDK_OS_WIN32_UI_HELP_HPP

// 按需引入的 Win32 UI 辅助入口（聚合 ui_handle / utf8 / subclass / window_registry / unit_base）。

#ifndef _WIN32
#error "edk/os/win32/ui_help.hpp is Windows-only. Include edk/os/ui_handle.hpp for OS-neutral code."
#endif

#include "../ui_handle.hpp"
#include "utf8.hpp"
#include "subclass.hpp"
#include "window_registry.hpp"
#include "unit_base.hpp"

#endif // EDK_OS_WIN32_UI_HELP_HPP
