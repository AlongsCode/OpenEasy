#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide {

struct IdeApp;
struct FneLiveUnit;
struct FnePropertyItem;

namespace core {
struct DesignerFormState;
struct UnitEventOption;
} // namespace core

enum class DesignerKind : uint8_t {
    Win32 = 0,
    Universal = 1,
    MobileNative = 2,
};

struct DesignerClientSize {
    int32_t offset_x = 0;
    int32_t offset_y = 0;
    int32_t width = 0;
    int32_t height = 0;
};

struct IDesignerProvider {
    virtual ~IDesignerProvider() = default;

    // ---- Capabilities ----
    [[nodiscard]] virtual DesignerKind kind() const noexcept = 0;
    [[nodiscard]] virtual bool is_ready(const IdeApp& app) const = 0;
    [[nodiscard]] virtual bool is_editable(const IdeApp& app) const = 0;
    [[nodiscard]] virtual bool supports_pages() const noexcept = 0;
    [[nodiscard]] virtual bool supports_preview(const IdeApp& app) const = 0;
    [[nodiscard]] virtual bool supports_layout_modes() const noexcept = 0;
    [[nodiscard]] virtual bool supports_touch_sim() const noexcept = 0;
    [[nodiscard]] virtual bool supports_presets() const noexcept = 0;
    [[nodiscard]] virtual DesignerClientSize client_size(const IdeApp& app) const = 0;

    // ---- Lifecycle ----
    virtual void reset(IdeApp& app) const = 0;
    virtual void mount(IdeApp& app, int32_t tab_index = 0) const = 0;
    virtual void activate(IdeApp& app, int32_t tab_index) const = 0;
    virtual void sync(IdeApp& app) const = 0;
    virtual bool flush_to_doc(IdeApp& app) const = 0;

    // ---- Inspection ----
    [[nodiscard]] virtual const std::vector<FneLiveUnit>& units(const IdeApp& app) const = 0;
    virtual bool read_properties(IdeApp& app, size_t unit_index,
                                 std::vector<FnePropertyItem>& out) const = 0;
    virtual bool apply_property(IdeApp& app, int32_t row, const std::string& value,
                                uint32_t color_argb = 0xFFFFFFFFu) const = 0;
    [[nodiscard]] virtual std::vector<core::UnitEventOption> unit_events(
        IdeApp& app, size_t unit_index) const = 0;

    // ---- Editing ----
    virtual bool place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t data_type,
                            int32_t x, int32_t y, int32_t w, int32_t h,
                            bool use_default_size, uint32_t parent_id = 0u) const = 0;
    struct UnitMoveReq {
        size_t  unit_index = 0;
        int32_t left = 0;
        int32_t top = 0;
        int32_t width = 0;
        int32_t height = 0;
    };
    virtual bool move_unit(IdeApp& app, size_t unit_index,
                           int32_t x, int32_t y, int32_t w, int32_t h) const = 0;
    virtual bool move_units_batch(IdeApp& app, const std::vector<UnitMoveReq>& moves) const {
        bool any = false;
        for (const auto& m : moves) {
            if (move_unit(app, m.unit_index, m.left, m.top, m.width, m.height)) any = true;
        }
        return any;
    }
    virtual bool set_units_zorder(IdeApp&, const std::vector<size_t>&, bool) const { return false; }
    virtual void resize_form(IdeApp& app, int32_t w, int32_t h) const = 0;
    virtual bool erase_selected(IdeApp& app) const = 0;
    [[nodiscard]] virtual bool has_clipboard(const IdeApp& app) const = 0;
    virtual bool copy_selected(IdeApp& app, bool cut) const = 0;
    virtual bool paste(IdeApp& app) const = 0;
    virtual bool capture_undo(const IdeApp& app, const char* label,
                              core::DesignerFormState& out) const = 0;
    virtual bool restore_undo(IdeApp& app, const core::DesignerFormState& state) const = 0;
};

class Win32DesignerProvider final : public IDesignerProvider {
public:
    DesignerKind kind() const noexcept override { return DesignerKind::Win32; }
    bool is_ready(const IdeApp& app) const override;
    bool is_editable(const IdeApp& app) const override;
    bool supports_pages() const noexcept override { return false; }
    bool supports_preview(const IdeApp& app) const override;
    bool supports_layout_modes() const noexcept override { return false; }
    bool supports_touch_sim() const noexcept override { return false; }
    bool supports_presets() const noexcept override { return false; }
    DesignerClientSize client_size(const IdeApp& app) const override;

    void reset(IdeApp& app) const override;
    void mount(IdeApp& app, int32_t tab_index = 0) const override;
    void activate(IdeApp& app, int32_t tab_index) const override;
    void sync(IdeApp& app) const override;
    bool flush_to_doc(IdeApp& app) const override;

    const std::vector<FneLiveUnit>& units(const IdeApp& app) const override;
    bool read_properties(IdeApp& app, size_t unit_index,
                         std::vector<FnePropertyItem>& out) const override;
    bool apply_property(IdeApp& app, int32_t row, const std::string& value,
                        uint32_t color_argb = 0xFFFFFFFFu) const override;
    std::vector<core::UnitEventOption> unit_events(IdeApp& app, size_t unit_index) const override;

    bool place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t data_type,
                    int32_t x, int32_t y, int32_t w, int32_t h,
                    bool use_default_size, uint32_t parent_id = 0u) const override;
    bool move_unit(IdeApp& app, size_t unit_index,
                   int32_t x, int32_t y, int32_t w, int32_t h) const override;
    bool move_units_batch(IdeApp& app, const std::vector<UnitMoveReq>& moves) const override;
    bool set_units_zorder(IdeApp& app, const std::vector<size_t>& unit_indices, bool bring_to_front) const override;
    void resize_form(IdeApp& app, int32_t w, int32_t h) const override;
    bool erase_selected(IdeApp& app) const override;
    bool has_clipboard(const IdeApp& app) const override;
    bool copy_selected(IdeApp& app, bool cut) const override;
    bool paste(IdeApp& app) const override;
    bool capture_undo(const IdeApp& app, const char* label,
                      core::DesignerFormState& out) const override;
    bool restore_undo(IdeApp& app, const core::DesignerFormState& state) const override;
};

class UniversalDesignerProvider final : public IDesignerProvider {
public:
    DesignerKind kind() const noexcept override { return DesignerKind::Universal; }
    bool is_ready(const IdeApp& app) const override;
    bool is_editable(const IdeApp& app) const override;
    bool supports_pages() const noexcept override { return true; }
    bool supports_preview(const IdeApp& app) const override;
    bool supports_layout_modes() const noexcept override { return true; }
    bool supports_touch_sim() const noexcept override { return true; }
    bool supports_presets() const noexcept override { return true; }
    DesignerClientSize client_size(const IdeApp& app) const override;

    void reset(IdeApp& app) const override;
    void mount(IdeApp& app, int32_t tab_index = 0) const override;
    void activate(IdeApp& app, int32_t tab_index) const override;
    void sync(IdeApp& app) const override;
    bool flush_to_doc(IdeApp& app) const override;

    const std::vector<FneLiveUnit>& units(const IdeApp& app) const override;
    bool read_properties(IdeApp& app, size_t unit_index,
                         std::vector<FnePropertyItem>& out) const override;
    bool apply_property(IdeApp& app, int32_t row, const std::string& value,
                        uint32_t color_argb = 0xFFFFFFFFu) const override;
    std::vector<core::UnitEventOption> unit_events(IdeApp& app, size_t unit_index) const override;

    bool place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t data_type,
                    int32_t x, int32_t y, int32_t w, int32_t h,
                    bool use_default_size, uint32_t parent_id = 0u) const override;
    bool move_unit(IdeApp& app, size_t unit_index,
                   int32_t x, int32_t y, int32_t w, int32_t h) const override;
    bool set_units_zorder(IdeApp& app, const std::vector<size_t>& unit_indices, bool bring_to_front) const override;
    void resize_form(IdeApp& app, int32_t w, int32_t h) const override;
    bool erase_selected(IdeApp& app) const override;
    bool has_clipboard(const IdeApp& app) const override;
    bool copy_selected(IdeApp& app, bool cut) const override;
    bool paste(IdeApp& app) const override;
    bool capture_undo(const IdeApp& app, const char* label,
                      core::DesignerFormState& out) const override;
    bool restore_undo(IdeApp& app, const core::DesignerFormState& state) const override;
};

[[nodiscard]] IDesignerProvider& win32_designer_provider() noexcept;
[[nodiscard]] IDesignerProvider& universal_designer_provider() noexcept;
[[nodiscard]] IDesignerProvider& mobile_native_designer_provider() noexcept;
[[nodiscard]] IDesignerProvider& active_designer(IdeApp& app) noexcept;
[[nodiscard]] const IDesignerProvider& active_designer(const IdeApp& app) noexcept;

} // namespace easycore_ide
