#include "easy_lang/call_resolver.hpp"

#include <unordered_set>

namespace easy_lang {

namespace {

struct DedupBucket {
    std::vector<CallCandidate> distinct;
    bool                       pre_ambiguous = false;
    bool                       requires_preserve = false;
    std::string                pre_ambiguous_reason;
};

DedupBucket deduplicate_candidates(const std::vector<CallCandidate>& raw) {
    DedupBucket out;
    std::unordered_set<std::string> seen_keys;
    for (const auto& c : raw) {
        if (c.requires_preserve) {
            out.requires_preserve = true;
        }
        if (c.is_pre_ambiguous) {
            out.pre_ambiguous = true;
            if (out.pre_ambiguous_reason.empty() && !c.diagnostic_reason.empty()) {
                out.pre_ambiguous_reason = c.diagnostic_reason;
            }
            continue;
        }
        if (!c.canonical_dedup_key.empty()) {
            if (!seen_keys.insert(c.canonical_dedup_key).second) {
                continue;
            }
        }
        out.distinct.push_back(c);
    }
    return out;
}

void push_deduped(std::vector<CallCandidate>& dst,
                  std::unordered_set<std::string>& seen_keys,
                  const CallCandidate& c) {
    if (!c.canonical_dedup_key.empty()) {
        if (!seen_keys.insert(c.canonical_dedup_key).second) {
            return;
        }
    }
    dst.push_back(c);
}

} // namespace

std::string normalize_qualified_call_spelling(std::string_view raw_utf8) {
    // 仅当包含全角冒号 `：` (UTF-8: EF BC 9A) 时执行替换，避免无谓扫描分配。
    constexpr std::string_view kFullColon = "\xEF\xBC\x9A";
    if (raw_utf8.find(kFullColon) == std::string_view::npos) {
        return std::string(raw_utf8);
    }
    std::string out;
    out.reserve(raw_utf8.size());
    for (size_t i = 0; i < raw_utf8.size();) {
        const std::string_view rem = raw_utf8.substr(i);
        if (rem.size() >= 6u && rem.substr(0u, 3u) == kFullColon && rem.substr(3u, 3u) == kFullColon) {
            out += "::";
            i += 6u;
        } else if (rem.size() >= 4u && rem.substr(0u, 3u) == kFullColon && rem[3u] == ':') {
            out += "::";
            i += 4u;
        } else if (rem.size() >= 4u && rem[0u] == ':' && rem.substr(1u, 3u) == kFullColon) {
            out += "::";
            i += 4u;
        } else {
            out.push_back(raw_utf8[i++]);
        }
    }
    return out;
}

QualifiedCallName split_qualified_call_name(std::string_view spelling_utf8) noexcept {
    const size_t split = spelling_utf8.find("::");
    if (split != std::string_view::npos && split > 0u) {
        return QualifiedCallName{
            spelling_utf8.substr(0u, split),
            spelling_utf8.substr(split + 2u),
        };
    }
    return QualifiedCallName{{}, spelling_utf8};
}

bool call_ident_iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::string fold_call_ident_ascii(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

std::string CallResolver::format_ambiguous_error(std::string_view spelling_utf8, bool sdk_only) {
    if (sdk_only) {
        return "命令“" + std::string(spelling_utf8) + "”有多个定义，请使用 支持库名::命令。";
    }
    return "命令“" + std::string(spelling_utf8) +
           "”有多个定义，请使用 程序集名::子程序、模块名::命令 或 支持库名::命令。";
}

std::string CallResolver::format_unavailable_error(std::string_view spelling_utf8,
                                                   std::string_view platform_label) {
    if (!platform_label.empty()) {
        return "命令「" + std::string(spelling_utf8) + "」不支持当前 " +
               std::string(platform_label) + " 目标平台";
    }
    return "命令「" + std::string(spelling_utf8) + "」不支持当前目标平台";
}

CallWarning CallResolver::format_implicit_window_warning(std::string_view form_label,
                                                         std::string_view method_label) {
    const std::string_view f = !form_label.empty() ? form_label : std::string_view("当前窗口");
    return CallWarning{
        "W2001",
        "省略窗口名隐式调用根窗口方法“" + std::string(method_label) +
            "”，建议指定明确窗口对象（如“" + std::string(f) + "." + std::string(method_label) + " ()”）",
    };
}

CallResolveResult CallResolver::resolve(std::string_view spelling_utf8,
                                        CallLookupAdapter& adapter,
                                        const CallResolveOptions& options) {
    CallResolveResult result;
    const QualifiedCallName key = split_qualified_call_name(spelling_utf8);
    result.split_name = key;
    if (key.name.empty()) {
        return result;
    }

    auto mark_preserve = [&]() {
        if (!result.requires_preserve) {
            result.requires_preserve = true;
            adapter.on_preserve();
        }
    };

    if (key.is_qualified()) {
        mark_preserve();
    }

    CallCandidateCollector collector;

    auto finish_exclusive_tier = [&](CallTier tier) -> bool {
        if (collector.empty()) {
            return false;
        }
        DedupBucket bucket = deduplicate_candidates(collector.items());
        if (bucket.requires_preserve) {
            mark_preserve();
        }
        if (bucket.pre_ambiguous || bucket.distinct.size() > 1u) {
            result.status = CallResolveStatus::Ambiguous;
            result.tier = tier;
            result.error = !bucket.pre_ambiguous_reason.empty()
                ? std::move(bucket.pre_ambiguous_reason)
                : format_ambiguous_error(spelling_utf8, false);
            return true;
        }
        if (bucket.distinct.size() == 1u) {
            result.status = CallResolveStatus::Resolved;
            result.tier = tier;
            result.selected = std::move(bucket.distinct.front());
            return true;
        }
        return false;
    };

    // Tier 1: 当前类及基类方法（仅未限定）
    if (!key.is_qualified()) {
        collector.clear();
        adapter.lookup_current_class_method(key, collector);
        if (finish_exclusive_tier(CallTier::CurrentClassMethod)) {
            return result;
        }
    }

    // Tier 2: 当前非类程序集子程序（裸调或 cur_asm::sub）
    {
        collector.clear();
        adapter.lookup_current_assembly_handler(key, collector);
        if (finish_exclusive_tier(CallTier::CurrentAssemblyHandler)) {
            return result;
        }
    }

    // Tier 3: 宿主工程本地 DLL 命令（仅未限定）
    if (!key.is_qualified()) {
        collector.clear();
        adapter.lookup_local_dll_command(key, collector);
        if (finish_exclusive_tier(CallTier::LocalDllCommand)) {
            return result;
        }
    }

    // Tier 4: 导入易模块公开 DLL 命令（唯一模块立即返回；>1 个不同模块立即报歧义，不回退到支持库英文别名）
    {
        collector.clear();
        adapter.lookup_imported_module_dll_command(key, collector);
        if (finish_exclusive_tier(CallTier::ImportedModuleDllCommand)) {
            return result;
        }
    }

    // Tier 5: 跨程序集子程序、导入模块公开子程序与待解析模块文本命令
    std::optional<CallCandidate> tier5_candidate;
    {
        collector.clear();
        adapter.lookup_cross_assembly_or_module_handler(key, collector);
        if (!collector.empty()) {
            DedupBucket bucket = deduplicate_candidates(collector.items());
            if (bucket.requires_preserve) {
                mark_preserve();
            }
            if (bucket.pre_ambiguous || bucket.distinct.size() > 1u) {
                result.status = CallResolveStatus::Ambiguous;
                result.tier = CallTier::CrossAssemblyOrModuleHandler;
                result.error = !bucket.pre_ambiguous_reason.empty()
                    ? std::move(bucket.pre_ambiguous_reason)
                    : format_ambiguous_error(spelling_utf8, false);
                return result;
            }
            if (bucket.distinct.size() == 1u) {
                tier5_candidate = std::move(bucket.distinct.front());
            }
        }
    }

    // Tier 6: 支持库全局命令（含英文别名 eg、显式 spec:: 隐藏兼容命令与平台可用性）
    bool sdk_pre_ambiguous = false;
    std::string sdk_pre_ambiguous_reason;
    std::vector<CallCandidate> normal_available;
    std::vector<CallCandidate> hidden_available;
    std::vector<CallCandidate> normal_unavailable;
    std::vector<CallCandidate> hidden_unavailable;
    {
        collector.clear();
        adapter.lookup_sdk_global_command(key, collector);
        std::unordered_set<std::string> seen_normal_avail;
        std::unordered_set<std::string> seen_hidden_avail;
        std::unordered_set<std::string> seen_normal_unavail;
        std::unordered_set<std::string> seen_hidden_unavail;
        for (const auto& c : collector.items()) {
            if (c.is_pre_ambiguous) {
                sdk_pre_ambiguous = true;
                if (sdk_pre_ambiguous_reason.empty() && !c.diagnostic_reason.empty()) {
                    sdk_pre_ambiguous_reason = c.diagnostic_reason;
                }
                continue;
            }
            if (c.is_hidden_compat) {
                // 隐藏兼容命令（如 spec::延迟）仅允许在显式支持库限定下回退解析。
                if (!key.is_qualified()) {
                    continue;
                }
                if (c.is_unavailable) {
                    push_deduped(hidden_unavailable, seen_hidden_unavail, c);
                } else {
                    push_deduped(hidden_available, seen_hidden_avail, c);
                }
                continue;
            }
            if (c.is_unavailable) {
                push_deduped(normal_unavailable, seen_normal_unavail, c);
            } else {
                push_deduped(normal_available, seen_normal_avail, c);
            }
        }
    }

    // Tier 5 与 Tier 6 交叉仲裁：
    // - Tier 5 命中且 Tier 6 同时命中常规可用 SDK 命令（或 SDK 内部多义） -> 跨层歧义。
    // - Tier 5 命中且 Tier 6 无常规可用命中（隐藏兼容与受限平台命令不与 Tier 5 冲突） -> 返回 Tier 5。
    if (tier5_candidate.has_value()) {
        if (sdk_pre_ambiguous || !normal_available.empty()) {
            result.status = CallResolveStatus::Ambiguous;
            result.tier = CallTier::SdkGlobalCommand;
            result.error = format_ambiguous_error(spelling_utf8, false);
            return result;
        }
        result.status = CallResolveStatus::Resolved;
        result.tier = CallTier::CrossAssemblyOrModuleHandler;
        result.selected = std::move(tier5_candidate);
        return result;
    }

    // Tier 6 常规可用 SDK 命令
    if (sdk_pre_ambiguous || normal_available.size() > 1u) {
        result.status = CallResolveStatus::Ambiguous;
        result.tier = CallTier::SdkGlobalCommand;
        result.error = !sdk_pre_ambiguous_reason.empty()
            ? std::move(sdk_pre_ambiguous_reason)
            : format_ambiguous_error(spelling_utf8, true);
        return result;
    }
    if (normal_available.size() == 1u) {
        if (normal_available.front().requires_preserve) {
            mark_preserve();
        }
        result.status = CallResolveStatus::Resolved;
        result.tier = CallTier::SdkGlobalCommand;
        result.selected = std::move(normal_available.front());
        return result;
    }

    // Tier 6 隐藏 spec:: 兼容回退（仅在显式限定且无常规命中时可达）
    if (hidden_available.size() > 1u) {
        result.status = CallResolveStatus::Ambiguous;
        result.tier = CallTier::SdkGlobalCommand;
        result.error = format_ambiguous_error(spelling_utf8, true);
        return result;
    }
    if (hidden_available.size() == 1u) {
        if (hidden_available.front().requires_preserve) {
            mark_preserve();
        }
        result.status = CallResolveStatus::Resolved;
        result.tier = CallTier::SdkGlobalCommand;
        result.selected = std::move(hidden_available.front());
        return result;
    }

    // 编译器可达性模式：唯一受限平台符号交由下游可达性检查定位语句
    if (options.unavailable_sdk_policy == UnavailableSdkPolicy::EmitUniqueForReachability) {
        if (normal_unavailable.size() == 1u) {
            result.status = CallResolveStatus::ResolvedUnavailable;
            result.tier = CallTier::SdkGlobalCommand;
            result.selected = std::move(normal_unavailable.front());
            return result;
        }
        if (normal_unavailable.empty() && hidden_unavailable.size() == 1u) {
            result.status = CallResolveStatus::ResolvedUnavailable;
            result.tier = CallTier::SdkGlobalCommand;
            result.selected = std::move(hidden_unavailable.front());
            return result;
        }
    }

    // Tier 7: 经典窗口省略窗口名隐式调用根窗口方法（仅未限定）
    if (!key.is_qualified()) {
        collector.clear();
        adapter.lookup_implicit_window_root_method(key, collector);
        if (!collector.empty()) {
            DedupBucket bucket = deduplicate_candidates(collector.items());
            if (bucket.requires_preserve) {
                mark_preserve();
            }
            if (bucket.pre_ambiguous || bucket.distinct.size() > 1u) {
                result.status = CallResolveStatus::Ambiguous;
                result.tier = CallTier::ImplicitWindowRootMethod;
                result.error = !bucket.pre_ambiguous_reason.empty()
                    ? std::move(bucket.pre_ambiguous_reason)
                    : format_ambiguous_error(spelling_utf8, false);
                return result;
            }
            if (bucket.distinct.size() == 1u) {
                CallCandidate chosen = std::move(bucket.distinct.front());
                if (options.emit_implicit_window_warning) {
                    const std::string_view form_label = !chosen.implicit_form_label.empty()
                        ? std::string_view(chosen.implicit_form_label)
                        : std::string_view("当前窗口");
                    const std::string_view method_label = !chosen.implicit_method_label.empty()
                        ? std::string_view(chosen.implicit_method_label)
                        : key.name;
                    CallWarning w = format_implicit_window_warning(form_label, method_label);
                    adapter.on_warning(w);
                    result.warnings.push_back(std::move(w));
                }
                result.status = CallResolveStatus::Resolved;
                result.tier = CallTier::ImplicitWindowRootMethod;
                result.selected = std::move(chosen);
                return result;
            }
        }
    }

    // IDE 平台不可用诊断：Tier 7 未命中后报告平台限制错误，且阻止回退到 Tier 8 跨窗口非公开子程序
    if (options.unavailable_sdk_policy == UnavailableSdkPolicy::ReportDiagnostic &&
        (!normal_unavailable.empty() || !hidden_unavailable.empty())) {
        std::string reason;
        for (const auto& c : normal_unavailable) {
            if (!c.diagnostic_reason.empty()) {
                reason = c.diagnostic_reason;
                break;
            }
        }
        if (reason.empty()) {
            for (const auto& c : hidden_unavailable) {
                if (!c.diagnostic_reason.empty()) {
                    reason = c.diagnostic_reason;
                    break;
                }
            }
        }
        if (reason.empty()) {
            reason = format_unavailable_error(spelling_utf8, options.target_platform_label);
        }
        result.status = CallResolveStatus::Unavailable;
        result.tier = CallTier::SdkGlobalCommand;
        result.error = std::move(reason);
        return result;
    }

    // Tier 8: 跨窗口非公开子程序默认回退（仅未限定且唯一命中）
    if (!key.is_qualified()) {
        collector.clear();
        adapter.lookup_cross_window_private_handler(key, collector);
        if (finish_exclusive_tier(CallTier::CrossWindowPrivateHandler)) {
            return result;
        }
    }

    return result;
}

} // namespace easy_lang
