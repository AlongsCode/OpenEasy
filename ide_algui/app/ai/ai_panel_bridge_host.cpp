#include "ai/ai_panel_bridge_internal.hpp"
#include "ide_app.hpp"
#include "dialogs_ide.h"

#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace easycore_ide {

AiSubsystem::~AiSubsystem() {
    if (channel) {
        channel->abort_and_clear_pending();
    }
    if (worker.joinable()) {
        worker.join();
    }
    mcp_manager.shutdown();
}

void AiSubsystemDeleter::operator()(AiSubsystem* ptr) const noexcept {
    delete ptr;
}

namespace ai {

namespace {

class IdeAppAiHost final : public IdeAiHost {
public:
    explicit IdeAppAiHost(IdeApp& app) noexcept : app_(app) {}

    alg_engine engine() const noexcept override { return app_.engine; }
    alg_window main_window() const noexcept override { return app_.window; }
    alg_widget dock() const noexcept override { return app_.dock; }
    bool is_light_theme() const noexcept override { return app_.light_theme; }

    void show_toast(const std::string& msg, int32_t kind) override {
        show_ide_toast(app_, msg, kind);
    }

    alg_widget prepare_context_menu() override {
        return easycore_ide::prepare_context_menu(app_);
    }

    void add_context_menu_item(int32_t parent_id,
                               const char* label,
                               const char* shortcut,
                               int32_t flags,
                               std::function<void()> action) override {
        (void)ctx_menu_add(app_, parent_id, label, shortcut, flags, std::move(action));
    }

    void open_image_file_dialog(std::function<void(const std::string&)> on_picked) override {
#ifndef _WIN32
        (void)open_ide_file_dialog(
            app_, ALGUI_FILE_DLG_OPEN, "选择图片",
            "图片文件 (*.png;*.jpg;*.jpeg;*.webp;*.bmp)|*.png;*.jpg;*.jpeg;*.webp;*.bmp|所有文件 (*.*)|*.*",
            std::move(on_picked), true, app_.window, nullptr, "png");
#else
        (void)on_picked;
#endif
    }

    std::string project_path_utf8() const override { return app_.project_doc.path_utf8; }
    std::string project_dir_utf8() const override { return detail::resolve_project_dir_from_app(app_); }
    bool has_loaded_project() const noexcept override { return app_.has_loaded_project; }
    bool is_empty_workspace() const noexcept override { return app_.empty_workspace; }
    bool is_project_readonly() const noexcept override { return app_.safe_view_only || is_debug_readonly(app_); }

    core::IdeProjectDoc& project_doc() override { return app_.project_doc; }
    const core::IdeProjectDoc& project_doc() const override { return app_.project_doc; }
    const core::SdkMetadataIndex& sdk_meta() const override { return app_.sdk_meta; }

    AiSubsystem* ai_subsystem() noexcept override { return app_.ai.get(); }
    const AiSubsystem* ai_subsystem() const noexcept override { return app_.ai.get(); }

    core::AiHostHooks build_agent_hooks(AiSubsystem& st) override {
        core::AiHostHooks hooks;
        std::weak_ptr<AiWorkerChannel> weak_ch = st.channel;
        const std::string easycl_path = core::resolve_easycl_path();
        const std::string toolchain_root = easycl_path.empty()
            ? std::string{}
            : core::resolve_toolchain_root(easycl_path);

        hooks.run_on_ui_thread = [weak_ch](std::function<void()> fn) {
            if (!fn) return;
            auto ch = weak_ch.lock();
            if (!ch) return;
            if (std::this_thread::get_id() == ch->ui_thread_id) {
                fn();
                return;
            }
            auto task = std::make_shared<UiSyncTask>();
            task->fn = std::move(fn);
            std::exception_ptr ex;
            {
                std::unique_lock<std::mutex> lk(ch->ui_mtx);
                if (ch->shutting_down) return;
                ch->sync_tasks.push_back(task);
                ch->ui_cv.wait(lk, [&] { return task->done || ch->shutting_down; });
                ex = task->exception;
            }
            if (ex) {
                std::rethrow_exception(ex);
            }
        };

        IdeApp& app = app_;
        IdeAiHost* host_ptr = this;
        AiSubsystem* st_ptr = &st;

        hooks.commit_universal_ui = [&app](size_t form_idx,
                                           const std::string& layout_json,
                                           const std::string* style_css,
                                           const char* desc,
                                           std::string& out_err) -> bool {
            return detail::commit_universal_ui_hook(app, form_idx, layout_json, style_css, desc, out_err);
        };

        hooks.capture_designer_preview = [&app, st_ptr](size_t form_idx,
                                                        std::string& out_png_path,
                                                        int& out_w,
                                                        int& out_h,
                                                        std::string& out_err) -> bool {
            return detail::capture_designer_preview_hook(app, *st_ptr, form_idx, out_png_path, out_w, out_h, out_err);
        };

        hooks.run_external_check = [easycl_path, toolchain_root](const core::IdeProjectDoc& doc,
                                                                 std::vector<core::BuildDiagnostic>& out_diags,
                                                                 std::string& out_summary) {
            detail::run_external_easycl_check_hook(doc, easycl_path, toolchain_root, out_diags, out_summary);
        };

        hooks.on_project_mutated = [&app, host_ptr]() {
            detail::on_project_mutated_hook(app, *host_ptr);
        };

        hooks.list_available_libraries = [&app]() {
            return detail::list_available_libraries_hook(app);
        };

        hooks.enable_library = [&app](const std::string& stem, std::string& out_err) {
            return detail::enable_library_hook(app, stem, out_err);
        };

        hooks.list_local_modules = [&app]() {
            return detail::list_local_modules_hook(app);
        };

        hooks.add_module = [&app](const std::string& name_or_path,
                                  const std::string& password,
                                  std::string& out_name,
                                  std::string& out_path,
                                  std::string& out_err) {
            return detail::add_module_hook(app, name_or_path, password, out_name, out_path, out_err);
        };

        hooks.remove_module = [&app](const std::string& name_or_path,
                                     std::string& out_name,
                                     std::string& out_err) {
            return detail::remove_module_hook(app, name_or_path, out_name, out_err);
        };

        hooks.reload_module = [&app](const std::string& name_or_path,
                                     const std::string& password,
                                     std::string& out_name,
                                     bool& out_changed,
                                     std::string& out_err) {
            return detail::reload_module_hook(app, name_or_path, password, out_name, out_changed, out_err);
        };

        hooks.apply_win32_properties = [&app](
            size_t form_idx,
            const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& unit_props,
            std::string& out_err) {
            return detail::apply_win32_properties_hook(app, form_idx, unit_props, out_err);
        };

        hooks.read_win32_properties = [&app](
            size_t form_idx,
            std::vector<std::vector<std::pair<std::string, std::string>>>& out_unit_props) {
            return detail::read_win32_properties_hook(app, form_idx, out_unit_props);
        };

        const std::string mcp_project_dir = detail::resolve_project_dir_from_app(app);
        const core::IdeAiSettings mcp_settings_snap = st.settings;
        hooks.list_external_tools = [weak_ch, st_ptr, mcp_settings_snap, mcp_project_dir](std::atomic<bool>* cancel) {
            auto ch = weak_ch.lock();
            if (!ch || ch->shutting_down) return std::vector<core::AiToolDefinition>{};
            const auto eff_servers = core::load_effective_ai_mcp_servers(mcp_settings_snap, mcp_project_dir);
            if (eff_servers.empty()) {
                st_ptr->mcp_manager.shutdown();
                return std::vector<core::AiToolDefinition>{};
            }
            return st_ptr->mcp_manager.sync_and_list_tools(eff_servers, mcp_project_dir, cancel);
        };

        hooks.execute_external_tool = [weak_ch, st_ptr](const std::string& tool_name,
                                                        const std::string& arguments_json,
                                                        std::vector<core::AiImageAttachment>& out_images,
                                                        std::atomic<bool>* cancel) {
            auto ch = weak_ch.lock();
            if (!ch || ch->shutting_down) {
                core::AiToolExecutionResult r;
                r.result_json = R"({"ok":false,"error":"AI 面板已关闭"})";
                return r;
            }
            return st_ptr->mcp_manager.execute_tool(tool_name, arguments_json, out_images, cancel);
        };

        return hooks;
    }

private:
    IdeApp& app_;
};

} // namespace

std::unique_ptr<IdeAiHost> create_ide_app_ai_host(IdeApp& app) {
    return std::make_unique<IdeAppAiHost>(app);
}

} // namespace ai

} // namespace easycore_ide
