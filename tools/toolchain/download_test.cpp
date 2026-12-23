// 仅用于手工联网验证引导程序下载与取消（不自动执行安装器）。
#include "manager.h"
#include <windows.h>
#include <iostream>

int main() {
    namespace fs = std::filesystem;
    const auto temp = fs::temp_directory_path() / (L"OpenEasy-test-" + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(temp)) return 2;
    int rc = 1;
    try {
        tc::Context ctx{{}, temp, [](auto &msg) { std::cout << tc::utf8(msg) << std::endl; }};
        const auto path = temp / "vs_BuildTools.exe";
        const auto url = L"https://aka.ms/vs/stable/vs_BuildTools.exe";
        tc::download(ctx, url, path, {}, L"Microsoft Corporation");
        std::cout << "verified " << fs::file_size(path) << " bytes\n";
        fs::remove(path);
        bool cancelled = false;
        ctx.cancelled = [&] { return cancelled; };
        ctx.log = [&](auto &msg) {
            if (msg.ends_with(L"MiB")) cancelled = true;
        };
        try {
            tc::download(ctx, url, path, {}, L"Microsoft Corporation");
        } catch (const std::runtime_error &) {
            if (cancelled && !fs::exists(path)) rc = 0;
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
    }
    fs::remove_all(temp);
    return rc;
}
