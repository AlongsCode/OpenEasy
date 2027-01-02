#include "easy_lang/call_resolver.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const char* expr, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << "[失败] 行 " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

using namespace easy_lang;

void test_qualified_name_helpers() {
    {
        const auto bare = split_qualified_call_name("WriteFile");
        CHECK(!bare.is_qualified() && bare.qualifier.empty() && bare.name == "WriteFile");

        const auto qual = split_qualified_call_name("精易模块::WriteFile");
        CHECK(qual.is_qualified() && qual.qualifier == "精易模块" && qual.name == "WriteFile");

        const auto leading = split_qualified_call_name("::WriteFile");
        CHECK(!leading.is_qualified() && leading.qualifier.empty() && leading.name == "::WriteFile");

        const auto trailing = split_qualified_call_name("ert::");
        CHECK(trailing.is_qualified() && trailing.qualifier == "ert" && trailing.name.empty());

        const auto empty_res = split_qualified_call_name("");
        CHECK(!empty_res.is_qualified() && empty_res.name.empty());
    }
    {
        CHECK(normalize_qualified_call_spelling("ert::WriteFile") == "ert::WriteFile");
        CHECK(normalize_qualified_call_spelling("精易模块：：WriteFile") == "精易模块::WriteFile");
        CHECK(normalize_qualified_call_spelling("spec：:延迟") == "spec::延迟");
        CHECK(normalize_qualified_call_spelling("spec:：延迟") == "spec::延迟");
        CHECK(call_ident_iequal("WriteFile", "writefile"));
        CHECK(!call_ident_iequal("WriteFile", "ReadFile"));
        CHECK(fold_call_ident_ascii("ERT::WriteFile_中文") == "ert::writefile_中文");
    }
}

void test_all_eight_tiers_precedence() {
    // 构造全 8 层均命名的回调适配器，逐层剥离验证严格单调优先级 1 > 2 > 3 > 4 > 5 > 6 > 7 > 8
    bool enable[9] = {false, true, true, true, true, true, true, true, true};
    CallLookupCallbacks cb;
    cb.current_class_method = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[1]) out.add_payload(101);
    };
    cb.current_assembly_handler = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[2]) out.add_payload(202);
    };
    cb.local_dll_command = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[3]) out.add_payload(303);
    };
    cb.imported_module_dll_command = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[4]) out.add_payload(404, 0, "#0");
    };
    cb.cross_assembly_or_module_handler = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[5]) out.add_payload(505);
    };
    cb.sdk_global_command = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[6]) out.add_payload(606);
    };
    cb.implicit_window_root_method = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[7]) {
            CallCandidate c;
            c.payload = 707;
            c.implicit_form_label = "_启动窗口";
            c.implicit_method_label = "目标命令";
            out.add(std::move(c));
        }
    };
    cb.cross_window_private_handler = [&](const QualifiedCallName&, CallCandidateCollector& out) {
        if (enable[8]) out.add_payload(808);
    };

    // Tier 1 beats 2..8
    auto r1 = resolve_call("目标命令", cb);
    CHECK(r1.resolved() && r1.tier == CallTier::CurrentClassMethod && r1.selected->payload == 101);

    // Tier 2 beats 3..8
    enable[1] = false;
    auto r2 = resolve_call("目标命令", cb);
    CHECK(r2.resolved() && r2.tier == CallTier::CurrentAssemblyHandler && r2.selected->payload == 202);

    // Tier 3 beats 4..8
    enable[2] = false;
    auto r3 = resolve_call("目标命令", cb);
    CHECK(r3.resolved() && r3.tier == CallTier::LocalDllCommand && r3.selected->payload == 303);

    // Tier 4 beats 5..8 (returns immediately without conflicting with Tier 5 or Tier 6)
    enable[3] = false;
    auto r4 = resolve_call("目标命令", cb);
    CHECK(r4.resolved() && r4.tier == CallTier::ImportedModuleDllCommand && r4.selected->payload == 404);

    // Tier 5 + Tier 6 both present => cross-tier Ambiguous!
    enable[4] = false;
    auto r56 = resolve_call("目标命令", cb);
    CHECK(r56.status == CallResolveStatus::Ambiguous && !r56.resolved());
    CHECK(r56.error.find("有多个定义") != std::string::npos);

    // Tier 5 alone beats 7..8
    enable[6] = false;
    auto r5 = resolve_call("目标命令", cb);
    CHECK(r5.resolved() && r5.tier == CallTier::CrossAssemblyOrModuleHandler && r5.selected->payload == 505);

    // Tier 6 alone beats 7..8
    enable[5] = false;
    enable[6] = true;
    auto r6 = resolve_call("目标命令", cb);
    CHECK(r6.resolved() && r6.tier == CallTier::SdkGlobalCommand && r6.selected->payload == 606);

    // Tier 7 beats 8 and emits W2001 warning
    enable[6] = false;
    auto r7 = resolve_call("目标命令", cb);
    CHECK(r7.resolved() && r7.tier == CallTier::ImplicitWindowRootMethod && r7.selected->payload == 707);
    CHECK(r7.warnings.size() == 1u && r7.warnings[0].code == "W2001");
    CHECK(r7.warnings[0].message.find("_启动窗口.目标命令 ()") != std::string::npos);

    // Tier 8 unique fallback
    enable[7] = false;
    auto r8 = resolve_call("目标命令", cb);
    CHECK(r8.resolved() && r8.tier == CallTier::CrossWindowPrivateHandler && r8.selected->payload == 808);

    // Nothing left => NotFound
    enable[8] = false;
    auto r0 = resolve_call("目标命令", cb);
    CHECK(r0.status == CallResolveStatus::NotFound && !r0.resolved() && r0.error.empty());
}

void test_imported_module_dll_vs_sdk_english_alias_writefile() {
    // 真实回归场景：精易模块 ($jy_mod.ec) 导出公开 DLL `WriteFile`（含同模块重复桩），
    // 核心库 `ert` 存在 `写到文件 (eg="WriteFile")`；同时还有待解析模块命令 `jy_mod::WriteFile`。
    bool add_second_module = false;
    int preserve_hits = 0;

    CallLookupCallbacks cb;
    cb.on_preserve_fn = [&]() { ++preserve_hits; };

    cb.imported_module_dll_command = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (!call_ident_iequal(key.name, "WriteFile")) return;
        const bool match_mod1 = !key.is_qualified() ||
            call_ident_iequal(key.qualifier, "精易模块") || call_ident_iequal(key.qualifier, "jy_mod");
        if (match_mod1) {
            CallCandidate s1;
            s1.payload = 1001;
            s1.canonical_dedup_key = "#0";
            s1.requires_preserve = true;
            out.add(std::move(s1));
            // 同一模块重复桩，使用相同规范模块键 "#0" 必须自动去重
            CallCandidate s2;
            s2.payload = 1002;
            s2.canonical_dedup_key = "#0";
            s2.requires_preserve = true;
            out.add(std::move(s2));
        }
        if (add_second_module) {
            const bool match_mod2 = !key.is_qualified() ||
                call_ident_iequal(key.qualifier, "另一模块") || call_ident_iequal(key.qualifier, "other_mod");
            if (match_mod2) {
                CallCandidate s3;
                s3.payload = 2001;
                s3.canonical_dedup_key = "#1";
                s3.requires_preserve = true;
                out.add(std::move(s3));
            }
        }
    };

    cb.cross_assembly_or_module_handler = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (call_ident_iequal(key.name, "WriteFile") &&
            (!key.is_qualified() || call_ident_iequal(key.qualifier, "jy_mod") ||
             call_ident_iequal(key.qualifier, "精易模块"))) {
            CallCandidate pending;
            pending.payload = 5001;
            pending.canonical_dedup_key = "mod:#0";
            pending.requires_preserve = true;
            out.add(std::move(pending));
        }
    };

    cb.sdk_global_command = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if ((call_ident_iequal(key.name, "WriteFile") || key.name == "写到文件") &&
            (!key.is_qualified() || call_ident_iequal(key.qualifier, "ert") || key.qualifier == "系统核心支持库")) {
            out.add_payload(6001);
        }
    };

    // 1) 单模块裸调 `WriteFile`：命中模块 DLL（payload 1001），不与 `ert` 英文别名 `写到文件` 冲突！
    preserve_hits = 0;
    const auto bare1 = resolve_call("WriteFile", cb);
    CHECK(bare1.resolved() && bare1.tier == CallTier::ImportedModuleDllCommand && bare1.selected->payload == 1001);
    CHECK(bare1.requires_preserve && preserve_hits == 1);

    // 2) 模块名限定与文件名 stem 限定均命中同一模块 DLL
    const auto by_mod = resolve_call("精易模块::WriteFile", cb);
    CHECK(by_mod.resolved() && by_mod.tier == CallTier::ImportedModuleDllCommand && by_mod.selected->payload == 1001);
    const auto by_stem = resolve_call("jy_mod::writefile", cb);
    CHECK(by_stem.resolved() && by_stem.tier == CallTier::ImportedModuleDllCommand && by_stem.selected->payload == 1001);

    // 3) 显式 `ert::WriteFile` 绕过模块 DLL 精准命中核心库 `写到文件`
    const auto by_ert = resolve_call("ert::WriteFile", cb);
    CHECK(by_ert.resolved() && by_ert.tier == CallTier::SdkGlobalCommand && by_ert.selected->payload == 6001);

    // 4) 双不同模块导出同名公开 DLL `WriteFile`：裸调报标准歧义错误，不静默回退到 SDK！
    add_second_module = true;
    const auto bare2 = resolve_call("WriteFile", cb);
    CHECK(bare2.status == CallResolveStatus::Ambiguous && !bare2.resolved());
    CHECK(bare2.tier == CallTier::ImportedModuleDllCommand);
    CHECK(bare2.error.find("有多个定义") != std::string::npos);

    // 5) 双模块下显式限定消歧均可精确命中
    const auto disamb_m2 = resolve_call("另一模块::WriteFile", cb);
    CHECK(disamb_m2.resolved() && disamb_m2.tier == CallTier::ImportedModuleDllCommand &&
          disamb_m2.selected->payload == 2001);
    const auto disamb_ert = resolve_call("ert::WriteFile", cb);
    CHECK(disamb_ert.resolved() && disamb_ert.tier == CallTier::SdkGlobalCommand &&
          disamb_ert.selected->payload == 6001);
}

void test_tier5_canonical_dedup_and_qualified_calls() {
    CallLookupCallbacks cb;
    // 同一个模块 #0 同时以“已保存模块子程序桩”和“待解析模块文本命令”出现 -> 规范键 "mod:#0" 去重为 1 个
    cb.cross_assembly_or_module_handler = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (key.name == "模块助手") {
            if (!key.is_qualified() || key.qualifier == "工具模块" || key.qualifier == "tool_mod") {
                CallCandidate stub;
                stub.payload = 510;
                stub.canonical_dedup_key = "mod:#0";
                stub.requires_preserve = true;
                out.add(std::move(stub));

                CallCandidate pending;
                pending.payload = 511;
                pending.canonical_dedup_key = "mod:#0";
                pending.requires_preserve = true;
                out.add(std::move(pending));
            }
        }
        if (key.name == "冲突助手") {
            if (!key.is_qualified() || key.qualifier == "程序集A") {
                out.add_payload(520, 0, "asm:程序集a");
            }
            if (!key.is_qualified() || key.qualifier == "程序集B") {
                out.add_payload(521, 0, "asm:程序集b");
            }
        }
    };
    cb.current_assembly_handler = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (key.name == "本集子程序" && (!key.is_qualified() || key.qualifier == "程序集1")) {
            out.add_payload(210);
        }
    };
    cb.current_class_method = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        // 即使回调无条件产出，引擎也必须保证仅在未限定时调用 Tier 1
        if (key.name == "本集子程序") {
            out.add_payload(110);
        }
    };

    // Tier 5 同模块去重：返回首个候选（已保存桩 510），不报歧义
    const auto dedup = resolve_call("模块助手", cb);
    CHECK(dedup.resolved() && dedup.tier == CallTier::CrossAssemblyOrModuleHandler && dedup.selected->payload == 510);
    CHECK(dedup.requires_preserve);

    // 跨程序集重名：裸调报歧义，限定 `程序集A::` / `程序集B::` 消歧
    const auto amb = resolve_call("冲突助手", cb);
    CHECK(amb.status == CallResolveStatus::Ambiguous && amb.error.find("有多个定义") != std::string::npos);
    const auto qa = resolve_call("程序集A::冲突助手", cb);
    CHECK(qa.resolved() && qa.selected->payload == 520);
    const auto qb = resolve_call("程序集B::冲突助手", cb);
    CHECK(qb.resolved() && qb.selected->payload == 521);

    // 显式 `程序集1::本集子程序` 跳过 Tier 1 类方法直达 Tier 2 当前非类程序集
    const auto cur_qual = resolve_call("程序集1::本集子程序", cb);
    CHECK(cur_qual.resolved() && cur_qual.tier == CallTier::CurrentAssemblyHandler && cur_qual.selected->payload == 210);
}

void test_hidden_spec_compat_and_unavailable_platform() {
    CallLookupCallbacks cb;
    cb.sdk_global_command = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        // 1) spec 隐藏兼容命令（如 spec::延迟）
        if (key.name == "延迟" && (!key.is_qualified() || call_ident_iequal(key.qualifier, "spec"))) {
            CallCandidate hidden;
            hidden.payload = 610;
            hidden.is_hidden_compat = true;
            out.add(std::move(hidden));
        }
        // 2) 仅支持 Windows 的命令，在 Linux 目标下不可用
        if (key.name == "窗口弹窗") {
            CallCandidate unavail;
            unavail.payload = 620;
            unavail.is_unavailable = true;
            out.add(std::move(unavail));
        }
        // 3) 两个库均声明不可用命令（验证编译器 Reachability 模式不返回模糊受限符号）
        if (key.name == "双库受限") {
            CallCandidate u1;
            u1.payload = 630;
            u1.is_unavailable = true;
            out.add(std::move(u1));
            CallCandidate u2;
            u2.payload = 631;
            u2.is_unavailable = true;
            out.add(std::move(u2));
        }
        // 4) 同名命令一库受限、一库可用 -> 自动选用可用库，不报歧义也不报受限
        if (key.name == "提示") {
            CallCandidate u;
            u.payload = 640;
            u.is_unavailable = true;
            out.add(std::move(u));
            CallCandidate ok;
            ok.payload = 641;
            out.add(std::move(ok));
        }
        // 5) 双可用 SDK 命令 -> SDK 专属歧义提示
        if (key.name == "载入") {
            out.add_payload(650);
            out.add_payload(651);
        }
    };
    cb.cross_window_private_handler = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        // 即便跨窗口存在同名私有子程序，平台不可用诊断仍优先拦截，不得静默落入 Tier 8
        if (key.name == "窗口弹窗") {
            out.add_payload(820);
        }
    };

    // 隐藏 spec:: 兼容命令：裸调必须被引擎忽略（NotFound），显式 `spec::延迟` 允许回退解析
    const auto bare_delay = resolve_call("延迟", cb);
    CHECK(bare_delay.status == CallResolveStatus::NotFound && !bare_delay.resolved());
    const auto qual_delay = resolve_call("spec::延迟", cb);
    CHECK(qual_delay.resolved() && qual_delay.tier == CallTier::SdkGlobalCommand && qual_delay.selected->payload == 610);

    // IDE 诊断模式：受限平台命令返回 Unavailable + 标准化中文平台错误，且阻止回退到 Tier 8
    CallResolveOptions ide_opts;
    ide_opts.unavailable_sdk_policy = UnavailableSdkPolicy::ReportDiagnostic;
    ide_opts.target_platform_label = "Linux";
    const auto unavail_ide = resolve_call("窗口弹窗", cb, ide_opts);
    CHECK(unavail_ide.status == CallResolveStatus::Unavailable && !unavail_ide.resolved());
    CHECK(unavail_ide.error == "命令「窗口弹窗」不支持当前 Linux 目标平台");

    // 编译器可达性模式：唯一受限符号返回 ResolvedUnavailable 交由下游定位；双受限则不返回受限符号
    CallResolveOptions comp_opts;
    comp_opts.unavailable_sdk_policy = UnavailableSdkPolicy::EmitUniqueForReachability;
    const auto unavail_comp = resolve_call("窗口弹窗", cb, comp_opts);
    CHECK(unavail_comp.status == CallResolveStatus::ResolvedUnavailable && unavail_comp.resolved());
    CHECK(unavail_comp.selected->payload == 620);

    const auto dual_unavail_comp = resolve_call("双库受限", cb, comp_opts);
    CHECK(dual_unavail_comp.status == CallResolveStatus::NotFound && !dual_unavail_comp.resolved());

    // 一库受限 + 一库可用 -> 选中可用库
    const auto mixed = resolve_call("提示", cb, ide_opts);
    CHECK(mixed.resolved() && mixed.status == CallResolveStatus::Resolved && mixed.selected->payload == 641);

    // 双可用 SDK 命令 -> SDK 专属歧义提示
    const auto sdk_amb = resolve_call("载入", cb, ide_opts);
    CHECK(sdk_amb.status == CallResolveStatus::Ambiguous);
    CHECK(sdk_amb.error == "命令“载入”有多个定义，请使用 支持库名::命令。");
}

void test_implicit_window_root_method_and_tier8_ambiguity() {
    std::vector<CallWarning> hooked_warnings;
    CallLookupCallbacks cb;
    cb.on_warning_fn = [&](const CallWarning& w) { hooked_warnings.push_back(w); };
    cb.implicit_window_root_method = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (key.name == "移动") {
            CallCandidate c;
            c.payload = 701;
            c.implicit_form_label = "_启动窗口";
            c.implicit_method_label = "移动";
            out.add(std::move(c));
        } else if (key.name == "销毁") {
            // 空窗口名/方法名回退为默认值
            out.add_payload(702);
        }
    };
    cb.cross_window_private_handler = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (key.name == "跨窗助手") {
            out.add_payload(801);
        } else if (key.name == "双窗重名") {
            out.add_payload(802);
            out.add_payload(803);
        }
    };

    // Tier 7 命中并触发 W2001 警告钩子
    const auto w1 = resolve_call("移动", cb);
    CHECK(w1.resolved() && w1.tier == CallTier::ImplicitWindowRootMethod && w1.selected->payload == 701);
    CHECK(w1.warnings.size() == 1u && hooked_warnings.size() == 1u);
    CHECK(w1.warnings[0].code == "W2001");
    CHECK(w1.warnings[0].message.find("_启动窗口.移动 ()") != std::string::npos);

    // 默认窗口标签“当前窗口”与关闭警告选项
    const auto w2 = resolve_call("销毁", cb);
    CHECK(w2.resolved() && w2.warnings.size() == 1u &&
          w2.warnings[0].message.find("当前窗口.销毁 ()") != std::string::npos);

    CallResolveOptions quiet_opts;
    quiet_opts.emit_implicit_window_warning = false;
    const auto w3 = resolve_call("移动", cb, quiet_opts);
    CHECK(w3.resolved() && w3.warnings.empty());

    // 显式限定调用不得走 Tier 7 或 Tier 8
    CHECK(resolve_call("任意::移动", cb).status == CallResolveStatus::NotFound);
    CHECK(resolve_call("任意::跨窗助手", cb).status == CallResolveStatus::NotFound);

    // Tier 8 唯一命中与双窗重名歧义
    const auto t8_ok = resolve_call("跨窗助手", cb);
    CHECK(t8_ok.resolved() && t8_ok.tier == CallTier::CrossWindowPrivateHandler && t8_ok.selected->payload == 801);

    const auto t8_amb = resolve_call("双窗重名", cb);
    CHECK(t8_amb.status == CallResolveStatus::Ambiguous && !t8_amb.resolved());
    CHECK(t8_amb.tier == CallTier::CrossWindowPrivateHandler);
    CHECK(t8_amb.error.find("有多个定义") != std::string::npos);
}

void test_class_same_level_ambiguity_and_empty_spelling() {
    CallLookupCallbacks cb;
    cb.current_class_method = [&](const QualifiedCallName& key, CallCandidateCollector& out) {
        if (key.name == "重名方法") {
            out.add_payload(1);
            out.add_payload(2);
        }
    };

    const auto cls_amb = resolve_call("重名方法", cb);
    CHECK(cls_amb.status == CallResolveStatus::Ambiguous && cls_amb.tier == CallTier::CurrentClassMethod);

    CHECK(resolve_call("", cb).status == CallResolveStatus::NotFound);
    CHECK(resolve_call("ert::", cb).status == CallResolveStatus::NotFound);
}

} // namespace

int main() {
    test_qualified_name_helpers();
    test_all_eight_tiers_precedence();
    test_imported_module_dll_vs_sdk_english_alias_writefile();
    test_tier5_canonical_dedup_and_qualified_calls();
    test_hidden_spec_compat_and_unavailable_platform();
    test_implicit_window_root_method_and_tier8_ambiguity();
    test_class_same_level_ambiguity_and_empty_spelling();

    std::cout << "test_call_resolver: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
