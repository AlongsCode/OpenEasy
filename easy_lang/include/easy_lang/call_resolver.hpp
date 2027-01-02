#pragma once

// 易语言统一调用解析优先级规则实现（供 easycl、IDE 实时检查、签名提示与悬停提示共用）。
// 无第三方依赖，仅使用 C++20 标准库（同时兼容 C++20 / C++23）。

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang {

// ---------------------------------------------------------------------------
// 1. Canonical Qualified Name Helpers (`qualifier::name`)
// ---------------------------------------------------------------------------

struct QualifiedCallName {
    std::string_view qualifier; // 非空表示显式限定调用（程序集名:: / 模块名:: / 支持库名::）
    std::string_view name;      // 裸调用名（命令名 / 子程序名 / 方法名 / 英文别名）

    [[nodiscard]] constexpr bool is_qualified() const noexcept {
        return !qualifier.empty();
    }
};

// 将全角/混合双冒号（`：：`、`：:`、`:：`）规范化为 ASCII `::`。
[[nodiscard]] std::string normalize_qualified_call_spelling(std::string_view raw_utf8);

// 统一拆分 `qualifier::name`（仅按首次出现的 `::` 拆分；前缀为空时视为未限定）。
[[nodiscard]] QualifiedCallName split_qualified_call_name(std::string_view spelling_utf8) noexcept;

// ASCII 大小写不敏感比较与折叠（UTF-8 多字节字符按字节原样比较）。
[[nodiscard]] bool call_ident_iequal(std::string_view a, std::string_view b) noexcept;
[[nodiscard]] std::string fold_call_ident_ascii(std::string_view text);

// ---------------------------------------------------------------------------
// 2. Canonical 8-Tier Call-Resolution Precedence Model
// ---------------------------------------------------------------------------

enum class CallTier : uint8_t {
    None = 0,
    CurrentClassMethod = 1,           // Tier 1: 当前类及基类方法（未限定）
    CurrentAssemblyHandler = 2,       // Tier 2: 当前非类程序集子程序（裸调或 cur_asm::sub）
    LocalDllCommand = 3,              // Tier 3: 宿主工程本地 DLL 命令（未限定）
    ImportedModuleDllCommand = 4,     // Tier 4: 导入易模块公开 DLL 命令（唯一模块立即返回；多模块报歧义）
    CrossAssemblyOrModuleHandler = 5, // Tier 5: 跨程序集/导入模块公开子程序与待解析模块文本命令（含规范去重与跨层冲突检测）
    SdkGlobalCommand = 6,             // Tier 6: 支持库全局命令（含英文别名 eg、显式 spec:: 隐藏兼容命令、平台可用性检查）
    ImplicitWindowRootMethod = 7,     // Tier 7: 经典窗口省略窗口名隐式调用根窗口方法（触发 W2001 警告钩子）
    CrossWindowPrivateHandler = 8,    // Tier 8: 跨窗口非公开子程序默认回退（未限定且唯一命中）
};

enum class CallResolveStatus : uint8_t {
    NotFound = 0,
    Resolved,            // 唯一命中可用候选
    ResolvedUnavailable, // 编译器可达性模式：唯一命中受限平台 SDK 命令，交由下游可达性诊断定位
    Ambiguous,           // 多个不同候选冲突，`error` 携带标准化中文歧义诊断
    Unavailable,         // 符号存在但不支持当前目标平台，`error` 携带标准化中文平台诊断
};

struct CallWarning {
    std::string code;
    std::string message;
};

struct CallCandidate {
    uint64_t    payload = 0;                 // 消费端不透明句柄 / 索引 / 指针编码
    uint32_t    tag = 0;                     // 消费端可选子类型标签
    std::string canonical_dedup_key;         // 非空规范去重键（如模块索引 "#0" 或 "asm:foo"），同键去重不误报歧义
    bool        is_hidden_compat = false;    // Tier 6: 隐藏兼容命令（如 spec::延迟），仅在显式限定且无常规命中时生效
    bool        is_unavailable = false;      // Tier 6: 命令存在但不支持当前目标平台
    bool        is_pre_ambiguous = false;    // 适配器在预索引查询中已发现多义（如 SdkMetadataIndex 内部歧义）
    bool        requires_preserve = false;   // IDE 布局保留提示（如导入模块 / 待解析模块文本命令）
    std::string diagnostic_reason;           // 可选消费端诊断说明（如平台不支持详情）
    std::string implicit_form_label;         // Tier 7: W2001 窗口名标签（空则默认为“当前窗口”）
    std::string implicit_method_label;       // Tier 7: W2001 方法名标签（空则默认使用裸调用名）
};

class CallCandidateCollector {
public:
    void add(CallCandidate candidate) {
        items_.push_back(std::move(candidate));
    }

    void add_payload(uint64_t payload, uint32_t tag = 0, std::string canonical_dedup_key = {}) {
        CallCandidate c;
        c.payload = payload;
        c.tag = tag;
        c.canonical_dedup_key = std::move(canonical_dedup_key);
        items_.push_back(std::move(c));
    }

    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] const std::vector<CallCandidate>& items() const noexcept { return items_; }
    void clear() noexcept { items_.clear(); }

private:
    std::vector<CallCandidate> items_;
};

enum class UnavailableSdkPolicy : uint8_t {
    // IDE 实时检查 / 签名提示 / 悬停提示：
    // Tier 5/6 无可用命中时，先尝试 Tier 7（经典窗口根方法）；若仍未命中且 Tier 6 存在受限平台命令，
    // 返回 CallResolveStatus::Unavailable 并携带平台诊断（且不再回退到 Tier 8 跨窗口非公开子程序）。
    ReportDiagnostic = 0,

    // 编译器（easycl）可达性诊断模式：
    // Tier 5/6 无可用命中时，若 Tier 6 存在唯一受限平台命令（常规优先于隐藏兼容），
    // 直接返回 CallResolveStatus::ResolvedUnavailable，使下游可达性检查能精准定位语句。
    EmitUniqueForReachability = 1,
};

struct CallResolveOptions {
    UnavailableSdkPolicy unavailable_sdk_policy = UnavailableSdkPolicy::ReportDiagnostic;
    bool                 emit_implicit_window_warning = true; // Tier 7 命中时生成 W2001 警告
    std::string_view     target_platform_label;               // 默认平台诊断用标签（如 "Linux" / "Windows"）
};

struct CallResolveResult {
    CallResolveStatus            status = CallResolveStatus::NotFound;
    CallTier                     tier = CallTier::None;
    QualifiedCallName            split_name;
    std::optional<CallCandidate> selected;
    bool                         requires_preserve = false;
    std::string                  error;
    std::vector<CallWarning>     warnings;

    [[nodiscard]] bool resolved() const noexcept {
        return (status == CallResolveStatus::Resolved ||
                status == CallResolveStatus::ResolvedUnavailable) &&
               selected.has_value();
    }
};

// ---------------------------------------------------------------------------
// 3. Consumer Adapter Interface & Callback Convenience Adapter
// ---------------------------------------------------------------------------

class CallLookupAdapter {
public:
    virtual ~CallLookupAdapter() = default;

    // Tier 1: 当前类及基类方法（仅当 `!key.is_qualified()` 时调用）。
    // 沿继承链查找时应仅输出首个命中层级的全部候选（子类覆盖父类；同层同名则冲突）。
    virtual void lookup_current_class_method(const QualifiedCallName& /*key*/,
                                             CallCandidateCollector& /*out*/) {}

    // Tier 2: 当前非类程序集子程序（裸调或 cur_asm::sub 均调用）。
    virtual void lookup_current_assembly_handler(const QualifiedCallName& /*key*/,
                                                 CallCandidateCollector& /*out*/) {}

    // Tier 3: 宿主工程本地 DLL 命令（仅当 `!key.is_qualified()` 时调用）。
    virtual void lookup_local_dll_command(const QualifiedCallName& /*key*/,
                                          CallCandidateCollector& /*out*/) {}

    // Tier 4: 导入易模块公开 DLL 命令（裸调与模块限定均调用）。
    // 同一规范模块建议设置相同 `canonical_dedup_key`（如 "#0"），多模块导出同名时自动报歧义。
    virtual void lookup_imported_module_dll_command(const QualifiedCallName& /*key*/,
                                                    CallCandidateCollector& /*out*/) {}

    // Tier 5: 跨程序集子程序、导入模块公开子程序与待解析模块文本命令。
    // 参与规范模块去重，并与 Tier 6 可用支持库全局命令共同参与跨层歧义检测。
    virtual void lookup_cross_assembly_or_module_handler(const QualifiedCallName& /*key*/,
                                                         CallCandidateCollector& /*out*/) {}

    // Tier 6: 支持库全局命令（含英文别名 eg、隐藏 spec:: 兼容命令、不可用平台候选与预判歧义）。
    virtual void lookup_sdk_global_command(const QualifiedCallName& /*key*/,
                                           CallCandidateCollector& /*out*/) {}

    // Tier 7: 经典窗口省略窗口名隐式调用根窗口方法（仅当 `!key.is_qualified()` 时调用）。
    virtual void lookup_implicit_window_root_method(const QualifiedCallName& /*key*/,
                                                    CallCandidateCollector& /*out*/) {}

    // Tier 8: 跨窗口非公开子程序默认回退（仅当 `!key.is_qualified()` 时调用）。
    virtual void lookup_cross_window_private_handler(const QualifiedCallName& /*key*/,
                                                     CallCandidateCollector& /*out*/) {}

    // 策略钩子：需要保留源码布局时 / Tier 7 触发 W2001 警告时由引擎回调。
    virtual void on_preserve() {}
    virtual void on_warning(const CallWarning& /*warning*/) {}
};

struct CallLookupCallbacks final : CallLookupAdapter {
    using LookupFn = std::function<void(const QualifiedCallName&, CallCandidateCollector&)>;

    LookupFn                               current_class_method;
    LookupFn                               current_assembly_handler;
    LookupFn                               local_dll_command;
    LookupFn                               imported_module_dll_command;
    LookupFn                               cross_assembly_or_module_handler;
    LookupFn                               sdk_global_command;
    LookupFn                               implicit_window_root_method;
    LookupFn                               cross_window_private_handler;
    std::function<void()>                  on_preserve_fn;
    std::function<void(const CallWarning&)> on_warning_fn;

    void lookup_current_class_method(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (current_class_method) current_class_method(key, out);
    }
    void lookup_current_assembly_handler(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (current_assembly_handler) current_assembly_handler(key, out);
    }
    void lookup_local_dll_command(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (local_dll_command) local_dll_command(key, out);
    }
    void lookup_imported_module_dll_command(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (imported_module_dll_command) imported_module_dll_command(key, out);
    }
    void lookup_cross_assembly_or_module_handler(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (cross_assembly_or_module_handler) cross_assembly_or_module_handler(key, out);
    }
    void lookup_sdk_global_command(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (sdk_global_command) sdk_global_command(key, out);
    }
    void lookup_implicit_window_root_method(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (implicit_window_root_method) implicit_window_root_method(key, out);
    }
    void lookup_cross_window_private_handler(const QualifiedCallName& key, CallCandidateCollector& out) override {
        if (cross_window_private_handler) cross_window_private_handler(key, out);
    }
    void on_preserve() override {
        if (on_preserve_fn) on_preserve_fn();
    }
    void on_warning(const CallWarning& warning) override {
        if (on_warning_fn) on_warning_fn(warning);
    }
};

// ---------------------------------------------------------------------------
// 4. Unified Call Resolver Entry Point
// ---------------------------------------------------------------------------

class CallResolver {
public:
    [[nodiscard]] static CallResolveResult resolve(std::string_view spelling_utf8,
                                                   CallLookupAdapter& adapter,
                                                   const CallResolveOptions& options = {});

    // 标准化中文诊断构造（供引擎与测试共享）。
    [[nodiscard]] static std::string format_ambiguous_error(std::string_view spelling_utf8,
                                                            bool sdk_only = false);
    [[nodiscard]] static std::string format_unavailable_error(std::string_view spelling_utf8,
                                                              std::string_view platform_label = {});
    [[nodiscard]] static CallWarning format_implicit_window_warning(std::string_view form_label,
                                                                    std::string_view method_label);
};

[[nodiscard]] inline CallResolveResult resolve_call(std::string_view spelling_utf8,
                                                    CallLookupAdapter& adapter,
                                                    const CallResolveOptions& options = {}) {
    return CallResolver::resolve(spelling_utf8, adapter, options);
}

} // namespace easy_lang
