#pragma once

#include "ide_core/ide_git_service.hpp"
#include "ide_diff_view.hpp"

#include <algui/algui.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

struct DialogSession;
struct IdeGitPanelState;

namespace git {

enum class GitLogLevel : uint8_t {
    Info = 0,
    Warn = 1,
    Error = 2,
};

/// Narrow bridge interface isolating the Git UI subsystem (`ide_algui/app/git/`)
/// from the monolithic `IdeApp` struct. All panel widgets, diff triggers, and
/// cloud hosting dialogs interact with the IDE exclusively through this contract
/// rather than including `ide_app.hpp`.
class IdeGitHost {
public:
    virtual ~IdeGitHost() = default;

    // ---- Windowing, dock slot, and theme ----
    virtual alg_engine engine() const noexcept = 0;
    virtual alg_window main_window() const noexcept = 0;
    virtual alg_widget dock() const noexcept = 0;
    virtual alg_widget git_slot() const noexcept = 0;
    virtual bool is_light_theme() const noexcept = 0;

    // ---- Status, notifications, output console, and context menus ----
    virtual void show_toast(const std::string& msg, int32_t kind = 0) = 0;
    virtual void log_output(GitLogLevel level, const std::string& msg) = 0;
    virtual void sync_status_and_title() = 0;
    virtual alg_widget prepare_context_menu() = 0;
    virtual void add_context_menu_item(int32_t parent_id,
                                       const char* label,
                                       const char* shortcut,
                                       int32_t flags,
                                       std::function<void()> action) = 0;

    // ---- Modal dialogs & folder pickers ----
    virtual void open_confirm_dialog(const char* title,
                                     const std::string& message,
                                     std::function<void()> on_confirm) = 0;
    virtual void open_text_input_dialog(const char* title,
                                        const char* prompt,
                                        const char* initial_value,
                                        std::function<void(const std::string&)> on_accept) = 0;
    virtual std::unique_ptr<DialogSession> open_inline_dialog(
        const char* title,
        int32_t width,
        int32_t height,
        bool resizable,
        const char* layout_json,
        std::function<void(DialogSession&)> on_setup,
        std::function<void(DialogSession&, const char*, const char*)> on_command,
        bool show = true) = 0;
    virtual std::string default_clone_dir_utf8() const = 0;
    virtual bool pick_folder(const char* title, std::string& out_dir_utf8) = 0;

    // ---- Active project metadata & IDE actions ----
    virtual bool has_loaded_project() const noexcept = 0;
    virtual std::string project_path_utf8() const = 0;
    virtual std::string active_project_workdir_utf8() const = 0;
    virtual std::string project_program_name_utf8() const = 0;
    virtual bool is_legacy_binary_project() const noexcept = 0;

    virtual void open_diff_tab(DiffTabRequest req) = 0;
    virtual void reload_after_working_tree_change(const std::string& repo_root,
                                                  const std::string& rel_path) = 0;
    virtual void open_project(const std::string& path_utf8, bool prompt_trust) = 0;
    virtual void request_export_ez_project() = 0;
    virtual bool launch_toolchain_manager(const char* section) = 0;

    // ---- AI commit-message hook ----
    // Returns true if async generation started; invokes on_complete on the UI thread.
    virtual bool request_ai_commit_message(
        const std::vector<core::GitFileStatus>& files,
        std::function<void(bool ok, const std::string& text_or_error)> on_complete) = 0;

    // ---- Owning Git panel state handle ----
    virtual std::shared_ptr<IdeGitPanelState> git_state() const noexcept = 0;
};

} // namespace git

} // namespace easycore_ide
