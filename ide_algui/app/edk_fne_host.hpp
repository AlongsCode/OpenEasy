#pragma once

#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_project_store.hpp"

#include <algui/algui.h>
#include <algui/algui_extras.h>
#include <edk/abi.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide {

struct FneUnitTypeInfo {
    uint32_t    data_type = 0;   // (slot << 16) | (1-based index)
    std::string name;            // UTF-8 中文名（如 "窗口" / "按钮" / "选择夹"）
    std::string english_name;    // UTF-8 英文名
    std::string explain;         // UTF-8 说明
    bool        is_container = false;
    bool        is_window = false;
    bool        is_function_provider = false;
    bool        is_tab_unit = false;
    int32_t     property_count = 0;
    int32_t     event_count = 0;
};

struct FneLibrarySummary {
    std::string file_name;
    std::string path_utf8;
    std::string sha256;          // 磁盘文件只读 SHA-256 指纹（用于加载前校验二进制身份）
    std::string name;
    std::string guid;
    std::string explain;         // 支持库中文说明（来自 LIB_INFO::m_szExplain 或缓存）
    int32_t     major_ver = 0;
    int32_t     minor_ver = 0;
    edk::abi::lang language = edk::abi::lang::gbk;
    int32_t     cmd_count = 0;
    int32_t     type_count = 0;
    int32_t     const_count = 0;
    int32_t     win_unit_count = 0;        // 窗口组件数（优先取实时 win_units.size()，离线/缓存回填自 lib_meta_cache）
    uint32_t    os_mask = 0;            // 0 表示旧缓存或尚未探测（历史 4 位 OsFlag）。
    uint64_t    ext_os_mask = 0;        // 64 位扩展目标平台掩码（edk::platform::ExtOs，含 HarmonyOS/iOS/macOS）。
    bool        loaded = false;            // 是否已执行 GetNewInf 读取在线元数据
    bool        cached = false;            // 是否由本地 lib_meta_cache.json 填充只读摘要（未执行 .fne）
    bool        is_com = false;            // *.npk / *.opk COM 包装支持库（仅列表展示，不调用 LoadLibrary）
    bool        from_project_dir = false;  // 是否来自当前打开工程目录的缺库回退（非全局 lib/，切工程/关闭时清理）
    bool        binary_authorized = false; // 是否已获授权（内置核心库或经 SHA-256 授权）
    bool        supports_cwnd_notify = false;
    uint8_t     bitness = 0;               // 只读 PE 头位宽（32 / 64 / 0 未知），零代码执行
    uint16_t    loaded_slot = 0xFFFFu;     // 0 = ERT；>= 1 = 常驻加载的第三方库槽位；0xFFFF = 未常驻加载
    std::string error;
    std::vector<std::string>     categories;
    std::vector<FneUnitTypeInfo> win_units;
};

struct FnePropertyItem {
    int32_t                  index = 0;         // 属性表原始索引（0..7 为宿主公共属性，>=8 为组件专有属性）
    edk::abi::PropertyKind   kind = edk::abi::PropertyKind::Text;
    uint16_t                 state = 0;         // edk::abi::PropertyState raw value
    std::string              name;              // UTF-8
    std::string              description;       // UTF-8
    std::string              value_utf8;        // UTF-8 当前显示值
    uint32_t                 color_argb = ALGUI_PROP_COLOR_DEFAULT;
    std::vector<std::string> choices;           // 枚举/下拉候选文案
    std::vector<int32_t>     choice_values;     // 枚举/下拉对应整数值
    bool                     is_customize = false;
    bool                     is_readonly = false;
    std::string              extra_utf8;        // 辅助结构化元数据（如 Font 的 __FONT__|... 或二进制字节长度）
};

struct FneLiveUnit {
    uint32_t          id = 0;
    uint32_t          parent_id = 0;
    uint32_t          data_type = 0;
    std::string       name;
    std::string       type_name;
    edk::abi::hunit_t hunit = 0;
    uintptr_t         hwnd = 0;
    int32_t           left = 0, top = 0, width = 0, height = 0;
    uint32_t          z_order = 0; // Live Win32 Z-order rank within parent (0 = topmost)
    bool              design_visible = true; // false when hidden under an inactive TabUnit page
    alg_widget        widget = 0; // AlGUI 设计页当前实例，重建布局后重新取得
};

struct FneProbeRequest {
    std::string file_name;
    std::string path_utf8;
    std::string expected_sha256; // 可选：非空时加载前强校验 SHA-256，不匹配即拒绝
};

struct FneProbeOutcome {
    bool              ok = false;
    FneLibrarySummary summary{};
    std::string       error;
};

struct FneBridgeImpl;

class EdkFneHost {
public:
    EdkFneHost();
    ~EdkFneHost();

    EdkFneHost(const EdkFneHost&) = delete;
    EdkFneHost& operator=(const EdkFneHost&) = delete;

    // Windows 使用 Win32 沙盒和 x86 FNE；元数据目录独立于构建目标。
    void set_preferred_lib_dir(const std::string& dir_utf8) { preferred_lib_dir_utf8_ = dir_utf8; }
    void set_preferred_core_lib(const std::string& core_lib_utf8) { preferred_core_lib_utf8_ = core_lib_utf8; }
    bool init_default_libraries(std::string& out_error);
#ifdef _WIN32
    static bool is_win32_fne(const std::string& path_utf8);
#endif
    // 在独立的一次性隔离探测沙盒进程（easy_fne_host32/64 --probe-only）中批量读取 .fne 中文名与元数据：
    // - 与设计器主沙盒完全隔离，不共享进程/句柄/状态；可在任意后台线程安全调用
    // - JobObject 限制（禁派生子进程、512MB 限额、UI 句柄/剪贴板/桌面隔离、随宿主销毁）+ 降权令牌 + 单库超时看门狗
    // - 自动按 PE 位宽分发至 32/64 位探针；单库崩溃或超时自动重启新探针并继续扫描其余库；完成后立即销毁探针不留文件锁
    static void probe_files_isolated(
        const std::vector<FneProbeRequest>& requests,
        const std::function<void(size_t index, FneProbeOutcome&& outcome)>& on_result,
        const std::atomic<bool>* cancel_flag = nullptr,
        uint32_t per_lib_timeout_ms = 5000u);
    bool load_core_library(const std::string& core_path_utf8, std::string& out_error);
    void scan_library_directory(const std::string& dir_utf8);
    // 设置/切换/清空当前工程目录缺库回退（传空串清空；仅补充 lib/ 未命中的非核心 .fnl/.fne）
    void set_project_library_directory(const std::string& project_dir_utf8);
    // 显式授权探测：加载前实时核对文件 SHA-256 与 authorized_sha256 一致才允许在沙盒内加载
    bool probe_authorized_library(size_t scanned_index, const std::string& authorized_sha256,
                                  std::string& out_error);
    // 将已授权（SHA-256 校验通过）的第三方支持库常驻载入到指定槽位（slot >= 1）
    bool load_authorized_library_slot(size_t scanned_index, uint16_t slot,
                                      const std::string& authorized_sha256,
                                      std::string& out_error);
    // 卸载指定槽位（slot >= 1）或全部非核心第三方支持库
    bool unload_library_slot(uint16_t slot);
    void unload_all_extra_libraries();
    // 导出指定槽位（0 = ERT，>= 1 = 已载入第三方库）元数据到 SdkMetadataIndex
    bool populate_library_metadata(uint16_t slot, core::SdkMetadataIndex& sdk_meta,
                                   eobjparse::text::Charset project_charset = eobjparse::text::Charset::Gbk);
    // 将核心库及全部已常驻加载的第三方库元数据注入跨平台 SdkMetadataIndex
    bool populate_sdk_metadata(core::SdkMetadataIndex& sdk_meta,
                               eobjparse::text::Charset project_charset = eobjparse::text::Charset::Gbk);
    // 获取所有当前常驻加载的支持库（按槽位号升序：slot 0 + slot 1..N）
    std::vector<std::pair<uint16_t, FneLibrarySummary>> active_libraries() const;
    // 在已扫描列表中按文件名/短名或 GUID 查找索引（未命中返回 npos）
    size_t find_scanned_index(std::string_view file_or_stem, std::string_view guid = {}) const;
    std::vector<FneLibrarySummary>& scanned_libraries_mut() noexcept { return scanned_; }

    // 构造/载入设计窗体（Windows 桥接模式在离屏沙盒进程中创建）
    bool create_demo_form(alg_native_handle host_handle, int32_t w, int32_t h,
                          const std::string& title_utf8, std::string& out_error);
    bool load_form_from_project(alg_native_handle host_handle,
                                const eobjparse::sections::Form& form,
                                std::string& out_error);
    bool export_form_snapshot(std::vector<core::FormUnitSnapshot>& out_units) const;
    bool export_dsl_snapshot(
        std::vector<core::FormUnitSnapshot>& out_units,
        std::vector<std::vector<std::pair<std::string, std::string>>>& out_props) const;
    void sync_form_bounds(alg_native_handle host_handle, int32_t w, int32_t h,
                          const std::string& title_utf8);
    bool add_unit_by_type(uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                          std::string& out_error, uint32_t parent_id = 0);
    struct UnitBaseProps {
        std::string          tag;
        bool                 visible = true;
        bool                 disabled = false;
        std::vector<uint8_t> cursor_data;
        int32_t              tab_page = -1;
    };
    bool add_unit_with_data(uint32_t data_type, const std::string& preferred_name,
                            int32_t x, int32_t y, int32_t w, int32_t h,
                            const std::vector<uint8_t>& prop_blob,
                            std::string& out_error, uint32_t parent_id = 0,
                            const UnitBaseProps* base_props = nullptr);
    struct UnitMoveSpec {
        size_t  unit_index = 0;
        int32_t left = 0;
        int32_t top = 0;
        int32_t width = 0;
        int32_t height = 0;
    };
    bool remove_unit(size_t unit_index);
    size_t remove_units_batch(const std::vector<uint32_t>& unit_ids);
    bool move_unit(size_t unit_index, int32_t left, int32_t top, int32_t width, int32_t height);
    bool move_units_batch(const std::vector<UnitMoveSpec>& moves);
    bool set_units_zorder(const std::vector<size_t>& unit_indices, bool bring_to_front);
    void destroy_form();
    void destroy_all_forms();

    // 多窗口设计标签支持 + 点阵配置 + 经共享内存输出 Skia alg_image
    bool     set_active_form(uint32_t form_id);
    bool     has_form(uint32_t form_id) const;
    uint32_t active_form_id() const noexcept { return form_id_; }
    void     set_grid_options(bool show_grid, int32_t grid_w, int32_t grid_h);
    bool     set_form_menus(const std::vector<eobjparse::sections::FormMenu>& menus);
    bool     render_active_form(alg_engine engine, alg_image& in_out_image, bool preview = false,
                                bool hide_nonvisual = false);
    uint64_t active_form_content_revision() const noexcept;
    uint64_t active_form_visual_revision() const noexcept;
    bool     is_rendered_frame_fresh(alg_image current_image, bool preview = false,
                                     bool hide_nonvisual = false) const noexcept;
#ifdef _WIN32
    void set_designer_notify_window(uintptr_t window) noexcept { designer_notify_window_ = window; }
#endif

    // 桥接沙盒状态与崩溃恢复检测
    bool     is_bridged() const noexcept;
    uint32_t bridge_pid() const noexcept;
    uint8_t  bridge_bitness() const noexcept;
    bool     bridge_sandboxed() const noexcept;
    uint32_t crash_recovery_count() const noexcept;
    bool     simulate_bridge_crash_and_recover(std::string& out_error);

    static bool is_property_kind_editable(edk::abi::PropertyKind kind) noexcept;
    static bool is_property_kind_blob_editable(edk::abi::PropertyKind kind) noexcept;

    bool read_unit_properties(size_t unit_index, std::vector<FnePropertyItem>& out) const;
    bool read_units_properties_batch(const std::vector<size_t>& unit_indices,
                                     std::vector<std::vector<FnePropertyItem>>& out) const;
    bool set_unit_property(size_t unit_index, int32_t prop_index,
                           const std::string& value_utf8, uint32_t color_argb,
                           std::string* out_tip_utf8 = nullptr,
                           bool* out_recreated = nullptr);
    bool set_unit_property_blob(size_t unit_index, int32_t prop_index,
                                const std::vector<uint8_t>& blob,
                                std::string* out_tip_utf8 = nullptr,
                                bool* out_recreated = nullptr);
    bool invoke_customize_dialog(size_t unit_index, int32_t prop_index, bool& out_modified,
                                 uintptr_t owner_hwnd = 0);
    bool click_tab_header(size_t unit_index, int32_t local_x, int32_t local_y,
                          bool& out_hit_header, bool& out_switched,
                          int32_t* out_tab_index = nullptr);
    bool convert_unit_properties(uint32_t data_type, eobjparse::bytes& in_out_props, bool to_gbk = false);
    size_t convert_project_win32_properties(eobjparse::Project& project, bool to_gbk = false);

    bool                                  core_loaded() const noexcept { return core_.loaded; }
    std::string                           core_stem() const;
    const edk::abi::lib_info*             core_lib_info() const noexcept;
    const std::string&                    lib_dir_utf8() const noexcept { return lib_dir_utf8_; }
    const std::string&                    project_lib_dir_utf8() const noexcept { return project_lib_dir_utf8_; }
    const FneLibrarySummary&              core() const noexcept { return core_; }
    const std::vector<FneLibrarySummary>& scanned_libraries() const noexcept { return scanned_; }
    const std::vector<FneLiveUnit>&       live_units() const noexcept { return live_units_; }
    int32_t                               form_client_x() const noexcept { return form_client_x_; }
    int32_t                               form_client_y() const noexcept { return form_client_y_; }
    int32_t                               form_client_w() const noexcept { return form_client_w_; }
    int32_t                               form_client_h() const noexcept { return form_client_h_; }

    uint32_t find_unit_type_by_name(const char* name_utf8) const;
    const FneUnitTypeInfo* find_unit_type_info(uint32_t data_type) const noexcept;
    bool is_unit_type_container(uint32_t data_type) const noexcept;
    bool is_unit_type_function_provider(uint32_t data_type) const noexcept;
    bool is_unit_type_tab(uint32_t data_type) const noexcept;

private:
#ifdef _WIN32
    uintptr_t designer_notify_window_ = 0;
#endif
    bool recreate_live_unit(size_t unit_index);
    bool recover_bridge_after_crash(std::string& out_error);
    void refresh_project_library_entries();

    std::string                    preferred_lib_dir_utf8_;
    std::string                    preferred_core_lib_utf8_;
    std::string                    lib_dir_utf8_;
    std::string                    project_lib_dir_utf8_;
    FneLibrarySummary              core_;
    std::vector<FneLibrarySummary> scanned_;
    std::unordered_map<uint16_t, FneLibrarySummary> active_extra_; // slot >= 1 -> 已常驻加载支持库摘要
    std::vector<FneLiveUnit>       live_units_;
    uintptr_t                      host_hwnd_ = 0;
    uint32_t                       form_id_ = 0x52010001u;
    uint32_t                       next_unit_id_ = 0x16010002u;
    bool                           show_grid_ = true;
    int32_t                        grid_w_ = 8;
    int32_t                        grid_h_ = 8;
    int32_t                        form_client_x_ = 8;
    int32_t                        form_client_y_ = 31;
    int32_t                        form_client_w_ = 0;
    int32_t                        form_client_h_ = 0;
    std::unique_ptr<FneBridgeImpl> bridge_;
};

} // namespace easycore_ide
