#pragma once

// 跨平台离线元数据 ABI 视图桥接模块：
// 将 easy_libmeta::LibraryMeta 按目标架构应用 arch_overrides 后，
// 在内存中投影为只读的标准 edk::abi::lib_info 及命令/类型/常量/静态符号/扩展属性/平台表指针。
// 所有缓冲区生命周期由 MetaAbiView 管理，无需 LoadLibrary，可在任意平台直接供编译器使用。

#include <easy_libmeta/meta_model.hpp>

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace easy_libmeta {

namespace detail {
struct MetaAbiViewStorage;
} // namespace detail

struct MetaAbiViewOptions {
    // 为真时将投影出的 lib_info::m_nLanguage 置为 edk::abi::lang::utf8，
    // 与 LibraryMeta 内存中的 UTF-8 字符串编码保持一致（原始声明语言仍可通过 declared_language() 读取）。
    bool force_utf8_language = true;

    // 为真时为 lib_info::m_pfnNotify 绑定只读静态分发槽位，使调用方经标准 NotifyLib
    // （GetCmdFuncNames / GetNotifyLibFuncName / GetDependentLibs / NasGetAttrSchema / NasGetPlatformTable）
    // 也能透明读取离线元数据，无需改写后端查询逻辑。
    bool enable_notify_bridge = true;

    // 为真时对 has_interface==true 的数据类型设置非空占位函数指针，供静态链接接口符号生成与元数据回写识别。
    bool synthesize_interface_stub = true;
};

class MetaAbiView {
public:
    MetaAbiView() noexcept;
    explicit MetaAbiView(
        const LibraryMeta& meta,
        std::string_view arch = {},
        const MetaAbiViewOptions& opts = {});

    ~MetaAbiView() noexcept;

    MetaAbiView(const MetaAbiView&) = delete;
    MetaAbiView& operator=(const MetaAbiView&) = delete;

    MetaAbiView(MetaAbiView&&) noexcept;
    MetaAbiView& operator=(MetaAbiView&&) noexcept;

    [[nodiscard]] static MetaAbiView from_library_meta(
        const LibraryMeta& meta,
        std::string_view arch = {},
        const MetaAbiViewOptions& opts = {});

    [[nodiscard]] bool valid() const noexcept { return storage_ != nullptr; }
    [[nodiscard]] explicit operator bool() const noexcept { return valid(); }

    // 标准 edk::abi::lib_info 指针与引用（视图移动时底层存储地址保持稳定）。
    [[nodiscard]] const edk::abi::lib_info* data() const noexcept;
    [[nodiscard]] const edk::abi::lib_info& lib_info() const noexcept;

    // 视图上下文信息。
    [[nodiscard]] std::string_view arch() const noexcept;
    [[nodiscard]] std::string_view file_stem() const noexcept;
    [[nodiscard]] std::string_view guid() const noexcept;
    [[nodiscard]] edk::abi::lang   declared_language() const noexcept;
    [[nodiscard]] std::string_view super_template_info() const noexcept;

    // 稠密 ABI 数组只读切片。
    [[nodiscard]] std::span<const edk::abi::cmd_info>           commands() const noexcept;
    [[nodiscard]] std::span<const edk::abi::lib_data_type_info> types() const noexcept;
    [[nodiscard]] std::span<const edk::abi::lib_const_info>     constants() const noexcept;

    // 静态链接元数据视图（对应 NotifyLib 14 / 15 / 16）。
    [[nodiscard]] const char* const*                 cmd_func_names() const noexcept;
    [[nodiscard]] std::span<const char* const>       cmd_func_name_span() const noexcept;
    [[nodiscard]] const char*                        notify_symbol() const noexcept;
    [[nodiscard]] const char*                        dependent_libs_szz() const noexcept;
    [[nodiscard]] std::span<const std::string>       dependent_libs() const noexcept;

    // 扩展属性表视图（对应 NotifyLib::NasGetAttrSchema = 1040）。
    [[nodiscard]] const edk::attrs::attr_schema_table*          attr_schema_table() const noexcept;
    [[nodiscard]] std::span<const edk::attrs::attr_schema_item> attr_schema_items() const noexcept;
    [[nodiscard]] std::span<const AttrSchemaMeta>               attr_schemas() const noexcept;

    // 扩展平台表视图（对应 NotifyLib::NasGetPlatformTable = 1055）。
    [[nodiscard]] const edk::platform::platform_support_table*   platform_table() const noexcept;
    [[nodiscard]] const std::optional<edk::platform::TableSnapshot>& platform_snapshot() const noexcept;

    // 直接查询只读 NotifyLib 负载（不依赖全局分发槽位配额）。
    [[nodiscard]] edk::abi::notify_ret_t query_notify(edk::abi::NotifyLib msg) const noexcept;

private:
    std::unique_ptr<detail::MetaAbiViewStorage> storage_;
};

} // namespace easy_libmeta
