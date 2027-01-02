#pragma once

#include "shell.h"
#include <shlobj.h>

namespace setup_internal {

inline constexpr auto kUninstallKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\EasyMaxCore";
inline constexpr auto kEnvHomeName  = L"OPENEASY_HOME";

fs::path known_folder(REFKNOWNFOLDERID id);
bool file_exists(const fs::path &p);
bool dir_exists(const fs::path &p);
std::wstring trim_ws(std::wstring s);
fs::path clean_dir_path(const std::wstring &raw);
bool reg_put_sz(const std::wstring &subkey, const wchar_t *name, const std::wstring &value);
bool reg_read_sz(const std::wstring &subkey, const wchar_t *name, std::wstring &out);

} // namespace setup_internal
