#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ide::core {

enum class UpdateSource : int {
    Mirror = 0, // 国内镜像（默认，失败自动回退 GitHub 直连）
    GitHub = 1, // GitHub Releases 直连
    Custom = 2, // 用户自定义镜像前缀
};

struct UpdatePackage {
    std::string id;
    std::string name;
    std::string file;
    uint64_t    size = 0;
    std::string sha256;
};

struct UpdateCheckResult {
    bool                       ok = false;
    bool                       has_update = false;
    bool                       requires_reinstall = false;
    std::string                current_version;
    std::string                latest_version;
    std::string                min_incremental_version;
    std::string                reinstall_hint;
    std::string                tag;
    std::string                date;
    std::string                repo;
    std::string                notes;
    std::string                used_mirror;
    std::string                error;
    std::vector<UpdatePackage> pending_packages;
    size_t                     skipped_packages = 0;
    uint64_t                   download_bytes = 0;
};

struct UpdateProgress {
    size_t      pkg_index = 0;
    size_t      pkg_total = 0;
    std::string pkg_name;
    uint64_t    done_bytes = 0;
    uint64_t    total_bytes = 0;
    double      speed_bps = 0.0;
};

// 从安装目录 CHANGELOG.md 提取当前版本号，读不到返回内置默认值。
std::string current_ide_version(const std::string& app_dir_utf8);

// 读取安装目录 CHANGELOG.md 原文。
std::string read_local_changelog(const std::string& app_dir_utf8);

// 比较语义版本号（如 0.0.20 vs 0.0.21），a < b 返回 -1，相等 0，a > b 返回 1。
int compare_semver(const std::string& a, const std::string& b);

// 检查更新并按本地 ert-manifest.json 筛出真正变动的增量组件。
UpdateCheckResult check_for_updates(
    UpdateSource source,
    const std::string& custom_mirror_prefix,
    const std::string& app_dir_utf8,
    const std::atomic<bool>* cancel = nullptr);

// 下载增量更新包到临时目录并逐包校验 SHA-256；成功返回临时目录路径。
bool download_update_packages(
    const UpdateCheckResult& info,
    UpdateSource source,
    const std::string& custom_mirror_prefix,
    const std::atomic<bool>& cancel,
    const std::function<void(const UpdateProgress&)>& on_progress,
    std::string& out_stage_dir_utf8,
    std::string& out_error);

// 拉起独立原生更新进程（复制当前主程序为临时更新器，绕开 PowerShell 执行策略与中文路径编码问题）。
bool launch_update_applier(
    const std::string& stage_dir_utf8,
    const std::string& app_dir_utf8,
    const std::string& exe_path_utf8,
    std::string& out_error);

// 纯原生 ZIP 解压（支持 STORE / DEFLATE、UTF-8 路径、CRC-32 校验与路径穿越拦截）。
bool extract_zip_file_native(
    const std::string& zip_path_utf8,
    const std::string& dest_dir_utf8,
    std::string& out_error);

// 将暂存目录中的全部增量 .zip 解压并以重试原子替换方式写入安装目录。
bool apply_staged_update_directory(
    const std::string& stage_dir_utf8,
    const std::string& app_dir_utf8,
    std::string& out_log,
    std::string& out_error);

// 由 `EasyLens_updater.exe --apply-update <task.json>` 入口调用：等原进程退出 -> 原生解压覆盖 -> 重启新版 IDE。
int run_update_applier_worker(const std::string& task_json_utf8);

// 由新版 `EasyLens.exe --cleanup-update-stage <stage_dir>` 启动后异步清理临时更新目录。
void schedule_cleanup_update_stage(const std::string& stage_dir_utf8);

} // namespace ide::core
