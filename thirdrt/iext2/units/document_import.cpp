#include "rich.hpp"
#include <filesystem>
namespace iext2 {
namespace {
using Key = std::unique_ptr<HKEY__, decltype(&RegCloseKey)>;
struct GlobalBuffer {
    HGLOBAL value;
    explicit GlobalBuffer(size_t size) : value(GlobalAlloc(GHND, size)) {}
    ~GlobalBuffer() {
        if (value)
            GlobalFree(value);
    }
    GlobalBuffer(const GlobalBuffer &) = delete;
};
struct Output {
    HGLOBAL buffer;
    std::string value;
};
thread_local Output *active_output{};
int WINAPI collect_rtf(int count, int) {
    auto ctx = active_output;
    if (!ctx || count < 0 || size_t(count) > GlobalSize(ctx->buffer))
        return -9;
    if (!count)
        return 0;
    auto data = static_cast<const char *>(GlobalLock(ctx->buffer));
    if (!data)
        return -9;
    int error = 0;
    try {
        ctx->value.append(data, count);
    } catch (...) {
        error = -9;
    }
    GlobalUnlock(ctx->buffer);
    return error;
}
bool import_one(HWND owner, const wchar_t *converter_path, const wchar_t *input, std::string &result) {
    using Init = int(WINAPI *)(HWND, const char *);
    using Probe = int(WINAPI *)(HGLOBAL, HGLOBAL);
    using Import = int(WINAPI *)(HGLOBAL, void *, HGLOBAL, HGLOBAL, HGLOBAL, int(WINAPI *)(int, int));
    if (!std::filesystem::path(converter_path).is_absolute())
        return false;
    std::unique_ptr<HINSTANCE__, decltype(&FreeLibrary)> module(
        LoadLibraryExW(converter_path, nullptr,
                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
        FreeLibrary);
    if (!module)
        return false;
    auto probe = reinterpret_cast<Probe>(GetProcAddress(module.get(), "IsFormatCorrect32"));
    auto import = reinterpret_cast<Import>(GetProcAddress(module.get(), "ForeignToRtf32"));
    if (!probe || !import)
        return false;
    if (auto init = reinterpret_cast<Init>(GetProcAddress(module.get(), "InitConverter32")))
        init(owner, "EASY");
    int len = WideCharToMultiByte(CP_OEMCP, 0, input, -1, nullptr, 0, nullptr, nullptr);
    if (!len)
        return false;
    GlobalBuffer path(len), format(256), out(4096), subset(256), version(256);
    if (!path.value || !format.value || !out.value || !subset.value || !version.value)
        return false;
    auto name = static_cast<char *>(GlobalLock(path.value));
    if (!name)
        return false;
    BOOL lossy = FALSE;
    WideCharToMultiByte(CP_OEMCP, 0, input, -1, name, len, nullptr, &lossy);
    GlobalUnlock(path.value);
    if (lossy || probe(path.value, format.value) != 1)
        return false;
    Output target{out.value};
    auto previous = std::exchange(active_output, &target);
    int rc = import(path.value, nullptr, out.value, subset.value, version.value, collect_rtf);
    active_output = previous;
    if (rc || target.value.empty())
        return false;
    result = std::move(target.value);
    return true;
}
bool scan(HWND owner, HKEY root, const std::wstring &path, const wchar_t *input, std::string &out) {
    HKEY raw{};
    if (RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &raw) != ERROR_SUCCESS)
        return false;
    Key key(raw, RegCloseKey);
    for (DWORD i = 0;; ++i) {
        wchar_t name[256];
        DWORD size = std::size(name);
        auto rc = RegEnumKeyExW(raw, i, name, &size, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc != ERROR_SUCCESS)
            continue;
        wchar_t module[32768];
        DWORD bytes = sizeof module;
        if (RegGetValueW(raw, name, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, module, &bytes) ==
                ERROR_SUCCESS &&
            import_one(owner, module, input, out))
            return true;
    }
    return false;
}
} // namespace
bool import_registered(HWND owner, const wchar_t *input, std::string &out) {
    if (scan(owner, HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Shared Tools\\Text Converters\\Import", input, out))
        return true;
    HKEY raw{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Office", 0, KEY_READ, &raw) != ERROR_SUCCESS)
        return false;
    Key office(raw, RegCloseKey);
    for (DWORD i = 0;; ++i) {
        wchar_t version[256];
        DWORD n = std::size(version);
        auto rc = RegEnumKeyExW(raw, i, version, &n, nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS)
            break;
        if (rc == ERROR_SUCCESS &&
            scan(owner, raw, std::wstring(version) + L"\\Word\\Text Converters\\Import", input, out))
            return true;
    }
    return false;
}
} // namespace iext2
