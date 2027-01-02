#pragma once

#include "shell.h"

#include <cstdint>
#include <string>

namespace setup {

void reset_deploy_progress();
void request_deploy_cancel();
bool is_deploy_cancelled();
int current_deploy_percent();

bool deploy_payload(const fs::path &path, bool remove, bool overwrite, std::string &error);

enum class TargetCheckStatus {
    ReadyFresh,
    ConfirmOverwrite,
    InvalidPath,
    InsufficientSpace,
    CancelledByUser,
};

struct TargetCheckResult {
    TargetCheckStatus status = TargetCheckStatus::InvalidPath;
    fs::path normalized_dest;
    bool overwrite_install = false;
};

TargetCheckResult validate_and_confirm_target(HWND hwnd, const std::string &path_utf8);

int try_handle_cli_deploy_mode(int argc, wchar_t **argv, bool &handled);

bool finalize_installed_target(HWND hwnd, const fs::path &dest, const bool opt_platform[3]);

} // namespace setup
