#pragma once
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <filesystem>
#include <string>
namespace fs = std::filesystem;
std::string utf8(const std::wstring &s);
std::wstring wide(const std::string &s);
struct ResolvedInstallTarget {
    fs::path     path;
    std::wstring source_hint;      // 例如 L"环境变量 OPENEASY_HOME" / L"已安装记录" / L""
    bool         existing_install = false;
    std::wstring existing_version; // 例如 L"0.1.4"（如可读取）
};

fs::path executable();
fs::path default_path();
ResolvedInstallTarget detect_default_install_target();
bool is_existing_easylens_dir(const fs::path &dir, std::wstring *out_version = nullptr);
fs::path browse(HWND owner, const wchar_t *title);
void select_ndk(HWND owner, const fs::path &root);
bool register_install(const fs::path &root);
bool create_shortcuts(const fs::path &root, bool desktop, bool start);
void unregister_install(const fs::path &root);
int launch_remover(const fs::path &root);
bool running(const fs::path &root);
void launch(const fs::path &app, const wchar_t *args = nullptr);
