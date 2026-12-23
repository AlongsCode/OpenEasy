#pragma once
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <filesystem>
#include <string>
namespace fs = std::filesystem;
std::string utf8(const std::wstring &s);
std::wstring wide(const std::string &s);
fs::path executable();
fs::path default_path();
fs::path browse(HWND owner, const wchar_t *title);
void select_ndk(HWND owner, const fs::path &root);
bool register_install(const fs::path &root);
bool create_shortcuts(const fs::path &root, bool desktop, bool start);
void unregister_install(const fs::path &root);
int launch_remover(const fs::path &root);
bool running(const fs::path &root);
void launch(const fs::path &app, const wchar_t *args = nullptr);
