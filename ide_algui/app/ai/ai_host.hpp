#pragma once

#include <algui/algui.h>

#include <cstdint>
#include <functional>
#include <string>

namespace easycore_ide {

struct AiSubsystem;

namespace core {
struct IdeProjectDoc;
class SdkMetadataIndex;
struct AiHostHooks;
} // namespace core

namespace ai {

/// Narrow bridge interface isolating the AI UI subsystem (`ide_algui/app/ai/`)
/// from the monolithic `IdeApp` struct. All UI widgets, dialogs, chat feed
/// rendering, and session logic interact with the IDE exclusively through this
/// contract rather than including `ide_app.hpp` or mutating arbitrary fields.
class IdeAiHost {
public:
    virtual ~IdeAiHost() = default;

    // ---- Windowing, theme, and lightweight UI services ----
    virtual alg_engine engine() const noexcept = 0;
    virtual alg_window main_window() const noexcept = 0;
    virtual alg_widget dock() const noexcept = 0;
    virtual bool is_light_theme() const noexcept = 0;

    virtual void show_toast(const std::string& msg, int32_t kind) = 0;
    virtual alg_widget prepare_context_menu() = 0;
    virtual void add_context_menu_item(int32_t parent_id,
                                       const char* label,
                                       const char* shortcut,
                                       int32_t flags,
                                       std::function<void()> action) = 0;
    virtual void open_image_file_dialog(std::function<void(const std::string&)> on_picked) = 0;

    // ---- Project state and safety guardrails ----
    virtual std::string project_path_utf8() const = 0;
    virtual std::string project_dir_utf8() const = 0;
    virtual bool has_loaded_project() const noexcept = 0;
    virtual bool is_empty_workspace() const noexcept = 0;
    virtual bool is_project_readonly() const noexcept = 0;

    virtual core::IdeProjectDoc& project_doc() = 0;
    virtual const core::IdeProjectDoc& project_doc() const = 0;
    virtual const core::SdkMetadataIndex& sdk_meta() const = 0;

    // ---- IDE action hooks for agent tool execution & undo ----
    virtual core::AiHostHooks build_agent_hooks(AiSubsystem& st) = 0;

    // ---- Owning AI subsystem handle ----
    virtual AiSubsystem* ai_subsystem() noexcept = 0;
    virtual const AiSubsystem* ai_subsystem() const noexcept = 0;
};

} // namespace ai

} // namespace easycore_ide
