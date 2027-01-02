#include "setup_deploy.hpp"
#include "../../branding/product.h"
#include "release.h"

#include <atomic>
#include <cwchar>

extern "C" bool setup_payload_ex(bool, bool, const char *, const char *, uint64_t,
                                 bool (*)(uint64_t, uint64_t), char *, size_t);

namespace setup {
namespace {

std::atomic_int g_percent{};
std::atomic_bool g_cancel{};

bool progress_cb(uint64_t done, uint64_t total) {
    if (total > 0) g_percent = static_cast<int>(done * 100 / total);
    return !g_cancel.load();
}

} // namespace

void reset_deploy_progress() {
    g_cancel = false;
    g_percent = 0;
}

void request_deploy_cancel() {
    g_cancel = true;
}

bool is_deploy_cancelled() {
    return g_cancel.load();
}

int current_deploy_percent() {
    return g_percent.load();
}

bool deploy_payload(const fs::path &path, bool remove, bool overwrite, std::string &error) {
    if (running(path)) {
        error = "请先关闭此目录下正在运行的易镜及相关程序。";
        return false;
    }
    char message[2048]{};
    const bool ok = setup_payload_ex(remove, overwrite, utf8(path.native()).c_str(),
                                     index_hash, installed_size,
                                     progress_cb, message, sizeof(message));
    error = message;
    return ok;
}

TargetCheckResult validate_and_confirm_target(HWND hwnd, const std::string &path_utf8) {
    TargetCheckResult out;
    fs::path dest = fs::path(wide(path_utf8)).lexically_normal();
    if (dest.has_relative_path() && dest.filename().empty()) dest = dest.parent_path();
    out.normalized_dest = dest;

    if (!dest.is_absolute() || dest == dest.root_path()) {
        MessageBoxW(hwnd, L"请选择安装文件夹，不能直接安装到磁盘根目录。", L"安装位置", MB_ICONWARNING);
        out.status = TargetCheckStatus::InvalidPath;
        return out;
    }

    std::error_code ec;
    auto disk = fs::space(dest.root_path(), ec);
    if (!ec && disk.available < installed_size + (32ULL << 20)) {
        MessageBoxW(hwnd, L"安装盘剩余空间不足。", OE_PRODUCT_W, MB_ICONWARNING);
        out.status = TargetCheckStatus::InsufficientSpace;
        return out;
    }

    if (fs::exists(dest, ec)) {
        if (!fs::is_directory(dest, ec)) {
            MessageBoxW(hwnd, L"安装路径已存在且不是目录，请重新选择安装位置。", L"安装位置", MB_ICONWARNING);
            out.status = TargetCheckStatus::InvalidPath;
            return out;
        }
        const bool hasEntries = fs::directory_iterator(dest, ec) != fs::directory_iterator();
        if (!ec && hasEntries) {
            std::wstring existingVer;
            const bool isExistingInstall = is_existing_easylens_dir(dest, &existingVer);
            if (isExistingInstall) {
                std::wstring prompt = L"检测到以下目录已安装" OE_IDE_W L"：\n" + dest.native();
                if (!existingVer.empty()) {
                    prompt += L"\n当前版本：v" + existingVer + L"  →  目标版本：" OE_WIDE_LITERAL(OE_VERSION_LABEL);
                }
                prompt +=
                    L"\n\n覆盖安装将自动更新程序文件，并保留您的个人文件、ecom 模块与配置。\n"
                    L"是否立即覆盖安装到此目录？（选择“否”可重新选择其他安装路径）";
                if (MessageBoxW(hwnd, prompt.c_str(), L"检测到已安装易镜 — 覆盖升级确认",
                                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) != IDYES) {
                    out.status = TargetCheckStatus::CancelledByUser;
                    return out;
                }
                out.overwrite_install = true;
                out.status = TargetCheckStatus::ConfirmOverwrite;
                return out;
            } else {
                const std::wstring prompt =
                    L"目标目录已有其他文件：\n" + dest.native() +
                    L"\n\n继续覆盖安装将仅替换易镜自身程序文件，保留您原有的其他文件。\n是否继续覆盖安装到此目录？";
                if (MessageBoxW(hwnd, prompt.c_str(), L"覆盖安装确认",
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                    out.status = TargetCheckStatus::CancelledByUser;
                    return out;
                }
                out.overwrite_install = true;
                out.status = TargetCheckStatus::ConfirmOverwrite;
                return out;
            }
        }
    }

    out.status = TargetCheckStatus::ReadyFresh;
    return out;
}

int try_handle_cli_deploy_mode(int argc, wchar_t **argv, bool &handled) {
    handled = false;
    if (argc == 1 && !_wcsicmp(executable().filename().c_str(), L"Uninstall.exe")) {
        handled = true;
        return launch_remover(executable().parent_path());
    }
    if (argc == 3) {
        const bool silent = !wcscmp(argv[1], L"--silent-remove");
        const bool remove = silent || !wcscmp(argv[1], L"--remove");
        const bool extractOverwrite = !wcscmp(argv[1], L"--extract-overwrite");
        if (remove || !wcscmp(argv[1], L"--extract") || extractOverwrite) {
            handled = true;
            auto root = fs::path(argv[2]).lexically_normal();
            if (root.has_relative_path() && root.filename().empty()) root = root.parent_path();
            std::string error;
            if (remove && running(root))
                error = "请先关闭此目录下正在运行的易镜及相关程序。";
            else if (remove && !silent)
                Sleep(400);
            const bool ok = error.empty() && deploy_payload(root, remove, extractOverwrite, error);
            if (ok && remove) unregister_install(root);
            if (remove && !silent) {
                MessageBoxW(nullptr, ok ? L"卸载完成，已保留个人文件。" : wide(error).c_str(), OE_PRODUCT_W,
                            ok ? MB_OK : MB_ICONERROR);
            }
            return ok ? 0 : 1;
        }
    }
    return 0;
}

bool finalize_installed_target(HWND hwnd, const fs::path &dest, const bool opt_platform[3]) {
    const bool registered = register_install(dest);
    if (!registered) {
        MessageBoxW(hwnd, L"未能登记此安装目录。可直接运行其中的 Uninstall.exe 卸载。", OE_PRODUCT_W,
                    MB_ICONWARNING);
    }
    std::wstring targets;
    static constexpr const wchar_t *kIds[3] = {L"windows", L"linux", L"android"};
    for (int i = 0; i < 3; ++i) {
        if (!opt_platform[i]) continue;
        if (!targets.empty()) targets += L',';
        targets += kIds[i];
    }
    if (!targets.empty()) {
        launch(dest / L"tools/easy_toolchain.exe", (L"--select " + targets + L" --install").c_str());
    }
    return registered;
}

} // namespace setup
