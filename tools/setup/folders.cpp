#include "shell.h"
#include "../toolchain/android_paths.hpp"
#include <shobjidl.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

fs::path browse(HWND owner, const wchar_t *title) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT);
    dialog->SetTitle(title);
    ComPtr<IShellItem> item;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item))) return {};
    PWSTR name{};
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) return {};
    fs::path path(name);
    CoTaskMemFree(name);
    return path;
}
void select_ndk(HWND owner, const fs::path &root) {
    namespace paths = openeasy::android_paths;
    bool forced = false;
    auto sdk = paths::sdk_home();
    auto found = paths::ndk_home(root, sdk, forced);
    if (forced || (!found.empty() && found.parent_path() == sdk / L"ndk")) {
        MessageBoxW(owner,
                    (L"环境变量、内置目录或 SDK 已指定 NDK，优先于本地配置。\n" + found.wstring()).c_str(),
                    L"Android NDK", MB_ICONINFORMATION);
        return;
    }
    auto path = browse(owner, L"选择 Android NDK 根目录");
    if (path.empty()) return;
    if (!paths::complete_ndk(path)) {
        MessageBoxW(owner, L"请选择包含 ARM64 和 x86_64 工具及平台库的完整 NDK。", L"Android NDK",
                    MB_ICONWARNING);
        return;
    }
    auto data = path.u8string();
    std::ofstream out(root / L"tools/android-ndk.path", std::ios::binary);
    out.write(reinterpret_cast<const char *>(data.data()), data.size()) << '\n';
    out.close();
    if (!out)
        MessageBoxW(owner, L"无法保存配置，请检查安装目录的写入权限。", L"Android NDK", MB_ICONWARNING);
    else
        MessageBoxW(owner, L"已保存到此安装目录的工具链配置。", L"Android NDK", MB_OK);
}
