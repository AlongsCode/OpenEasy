#include "checker_attrs_internal.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "easyc/program/decode.hpp"
#include "edk/abi.hpp"

namespace easyc::semantics::detail {

namespace {

edk::attrs::TargetMask AttrKindToTargetMask(eobjparse::sections::AttrTargetKind kind) noexcept {
    using K = eobjparse::sections::AttrTargetKind;
    using M = edk::attrs::TargetMask;
    switch (kind) {
        case K::Assembly:    return M::Assembly;
        case K::Class:       return M::Class;
        case K::Handler:     return M::Handler;
        case K::Param:       return M::Param;
        case K::Local:       return M::Local;
        case K::AssemblyVar: return M::AssemblyVar;
        case K::Global:      return M::Global;
        case K::DataType:    return M::DataType;
        case K::Member:      return M::Member;
        case K::DllCommand:  return M::DllCommand;
        case K::DllParam:    return M::DllParam;
        default:             return M::None;
    }
}

bool IsTopLevelTargetMask(edk::attrs::TargetMask mask) noexcept {
    using M = edk::attrs::TargetMask;
    return mask == M::Assembly || mask == M::Class || mask == M::Handler ||
           mask == M::Global || mask == M::DataType || mask == M::DllCommand;
}

}  // namespace

bool HandlerHasBoolAttr(const eobjparse::sections::ExtendedAttributes& attributes,
                        const program::Handler& handler,
                        std::string_view attrName,
                        std::string_view attrAlias) {
    auto checkScope = [&](u32 ownerId) -> std::optional<bool> {
        for (const auto* ea : attributes.FindForTarget(handler.id, ownerId)) {
            if (edk::attrs::matches_attr_name(attrName, attrAlias, ea->name)) {
                const auto parsed = edk::attrs::try_parse_bool_attr_value(ea->value, true);
                if (parsed) return *parsed;
            }
        }
        return std::nullopt;
    };
    if (auto v = checkScope(0u)) return *v;
    if (auto v = checkScope(handler.assembly)) return *v;
    return false;
}

void AppendAttrDiagnostic(std::vector<Diagnostic>& diagnostics,
                          Severity severity,
                          std::string code,
                          const AttrTargetInfo& target,
                          std::string message) {
    Diagnostic d = (severity == Severity::Warning)
        ? Warning(std::move(code), target.where, std::move(message))
        : Error(std::move(code), target.where, std::move(message));
    d.targetKind = target.diagKind;
    d.handlerId = target.handlerId;
    d.ownerId = target.ownerId;
    d.itemId = target.targetId;
    d.itemIndex = target.itemIndex;
    diagnostics.push_back(std::move(d));
}

}  // namespace easyc::semantics::detail

namespace easyc::semantics {

using namespace detail;

std::vector<Diagnostic> CheckExtendedAttributes(
    const program::ProgramModel& model,
    const eobjparse::sections::ExtendedAttributes* attributes,
    text::Charset charset,
    const std::vector<project::LibraryAttrSchema>& librarySchemas,
    bool isWindowsTarget,
    std::vector<u32>* outAutoTimerRoots,
    const eobjparse::sections::ProgramResource* resource,
    const LibraryCommandLookup& findLibraryCommand,
    const LibraryTypeStateLookup& findLibraryTypeState) {
    (void)findLibraryTypeState;
    std::vector<Diagnostic> diagnostics;
    if (!attributes || attributes->entries.empty())
        return diagnostics;

    std::unordered_map<u32, AttrTargetInfo> topTargets;
    std::map<std::pair<u32, u32>, AttrTargetInfo> childTargets;

    for (const auto& a : model.assemblies) {
        const bool isCls = a.IsClass();
        const std::string asmLabel = (isCls ? "类模块 " : "程序集 ") + Quote(a.name);
        topTargets.emplace(a.id, AttrTargetInfo{
            isCls ? edk::attrs::TargetMask::Class : edk::attrs::TargetMask::Assembly,
            asmLabel, nullptr, &a, DiagnosticTargetKind::None, 0, a.id, a.id, -1});
        for (std::size_t i = 0; i < a.variableList.size(); ++i) {
            const auto& v = a.variableList[i];
            childTargets.emplace(std::pair{a.id, v.id}, AttrTargetInfo{
                edk::attrs::TargetMask::AssemblyVar,
                asmLabel + " › 变量 " + VariableLabel(v),
                nullptr, &a, DiagnosticTargetKind::AssemblyVariable, 0, a.id, v.id, static_cast<i32>(i)});
        }
    }
    for (std::size_t i = 0; i < model.globals.size(); ++i) {
        const auto& g = model.globals[i];
        topTargets.emplace(g.id, AttrTargetInfo{
            edk::attrs::TargetMask::Global,
            "全局变量 " + VariableLabel(g),
            nullptr, nullptr, DiagnosticTargetKind::GlobalVariable, 0, 0, g.id, static_cast<i32>(i)});
    }
    for (const auto& dt : model.dataTypes) {
        const std::string dtLabel = "自定义数据类型 " + Quote(dt.name);
        topTargets.emplace(dt.id, AttrTargetInfo{
            edk::attrs::TargetMask::DataType,
            dtLabel, nullptr, nullptr, DiagnosticTargetKind::DataType, 0, dt.id, dt.id, -1});
        const auto members = eobjparse::sections::DecodeVariables(
            dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset);
        for (std::size_t i = 0; i < members.size(); ++i) {
            const auto& m = members[i];
            childTargets.emplace(std::pair{dt.id, m.id}, AttrTargetInfo{
                edk::attrs::TargetMask::Member,
                dtLabel + " › 成员 " + VariableLabel(m),
                nullptr, nullptr, DiagnosticTargetKind::DataTypeMember, 0, dt.id, m.id, static_cast<i32>(i)});
        }
    }
    for (const auto& dll : model.dllCommands) {
        const std::string dllLabel = "DLL 命令 " + Quote(dll.name);
        topTargets.emplace(dll.id, AttrTargetInfo{
            edk::attrs::TargetMask::DllCommand,
            dllLabel, nullptr, nullptr, DiagnosticTargetKind::None, 0, dll.id, dll.id, -1});
        const auto params = eobjparse::sections::DecodeVariables(
            dll.parameterCount, {dll.parametersRaw.data(), dll.parametersRaw.size()}, charset);
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto& p = params[i];
            childTargets.emplace(std::pair{dll.id, p.id}, AttrTargetInfo{
                edk::attrs::TargetMask::DllParam,
                dllLabel + " › 参数 " + VariableLabel(p),
                nullptr, nullptr, DiagnosticTargetKind::DllParameter, 0, dll.id, p.id, static_cast<i32>(i)});
        }
    }
    for (const auto& h : model.handlers) {
        const auto* owner = model.FindAssembly(h.assembly);
        const std::string asmName = owner ? owner->name : "(未归属程序集)";
        const std::string hLabel = "程序集 " + Quote(asmName) + " › 子程序 " + Quote(h.name);
        topTargets.emplace(h.id, AttrTargetInfo{
            edk::attrs::TargetMask::Handler,
            hLabel, &h, owner, DiagnosticTargetKind::Subroutine, h.id, h.assembly, h.id, -1});
        for (std::size_t i = 0; i < h.argumentVariables.size(); ++i) {
            const auto& p = h.argumentVariables[i];
            childTargets.emplace(std::pair{h.id, p.id}, AttrTargetInfo{
                edk::attrs::TargetMask::Param,
                hLabel + " › 参数 " + VariableLabel(p),
                &h, owner, DiagnosticTargetKind::Parameter, h.id, h.assembly, p.id, static_cast<i32>(i)});
        }
        for (std::size_t i = 0; i < h.localVariables.size(); ++i) {
            const auto& l = h.localVariables[i];
            childTargets.emplace(std::pair{h.id, l.id}, AttrTargetInfo{
                edk::attrs::TargetMask::Local,
                hLabel + " › 局部变量 " + VariableLabel(l),
                &h, owner, DiagnosticTargetKind::LocalVariable, h.id, h.assembly, l.id, static_cast<i32>(i)});
        }
    }

    // 汇总内置 Schema + 支持库 NasGetAttrSchema(1040)
    std::vector<edk::attrs::AttrSchemaView> schemas;
    const auto builtins = edk::attrs::builtin_attr_schemas();
    schemas.reserve(builtins.size() + librarySchemas.size() + 1u);
    for (const auto& item : builtins)
        schemas.push_back(edk::attrs::AttrSchemaView::from_item(item));
    bool hasInternetRoute = false;
    bool hasPatch = false;
    for (const auto& ls : librarySchemas) {
        if (ls.name == "GET" || ls.name == "请求路由") hasInternetRoute = true;
        if (edk::attrs::ascii_iequals(ls.name, "PATCH")) hasPatch = true;
        schemas.push_back(edk::attrs::AttrSchemaView{
            ls.name, ls.alias, ls.defaultValue, ls.enumOptions,
            ls.targetMask, ls.valueKind, ls.flags});
    }
    if (hasInternetRoute && !hasPatch) {
        schemas.push_back(edk::attrs::AttrSchemaView{
            "PATCH", {}, "/", {},
            edk::attrs::Raw(edk::attrs::TargetMask::Handler),
            static_cast<u8>(edk::attrs::ValueKind::RoutePath),
            edk::attrs::Raw(edk::attrs::SchemaFlags::Repeatable)});
    }

    auto findSchema = [&](std::string_view name) -> const edk::attrs::AttrSchemaView* {
        for (const auto& s : schemas) {
            if (edk::attrs::matches_attr_name(s.name, s.alias, name))
                return &s;
        }
        return nullptr;
    };

    // 去重键：(canonicalOwnerId, targetId, canonicalSchemaName)
    std::set<std::tuple<u32, u32, std::string>> seenNonRepeatable;
    std::set<u32> timerRootSet;

    for (const auto& ea : attributes->entries) {
        const AttrTargetInfo* ti = nullptr;
        if (ea.ownerId != 0u) {
            if (auto it = childTargets.find({ea.ownerId, ea.targetId}); it != childTargets.end())
                ti = &it->second;
        }
        if (!ti) {
            if (auto it = topTargets.find(ea.targetId); it != topTargets.end()) {
                // 顶层声明要求 ownerId == 0，或子程序兼容 ownerId == h.assembly
                if (ea.ownerId == 0u || (it->second.handler && ea.ownerId == it->second.handler->assembly))
                    ti = &it->second;
            }
        }
        if (!ti)
            continue;  // 已被条件编译/隐藏模块摘除的声明，跳过

        const edk::attrs::TargetMask actualMask =
            ti->mask != edk::attrs::TargetMask::None ? ti->mask : AttrKindToTargetMask(ea.targetKind);

        const std::string_view normName = edk::attrs::normalize_attr_name(ea.name);
        if (normName.empty()) {
            AppendAttrDiagnostic(diagnostics, Severity::Error, "10240", *ti, "扩展属性缺少属性名称。");
            continue;
        }

        const auto* schema = findSchema(normName);
        if (!schema) {
            AppendAttrDiagnostic(diagnostics, Severity::Warning, kExtendedAttrWarning, *ti,
                                 "未知扩展属性“@" + std::string(normName) + "”，请确认属性名是否拼写正确。");
            continue;
        }

        const u32 canonicalOwner = IsTopLevelTargetMask(actualMask) ? 0u : ea.ownerId;
        if (!edk::attrs::HasSchemaFlag(schema->flags, edk::attrs::SchemaFlags::Repeatable)) {
            if (!seenNonRepeatable.emplace(canonicalOwner, ea.targetId, std::string(schema->name)).second) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10242", *ti,
                                     "扩展属性“@" + std::string(schema->name) + "”在同一声明上重复定义。");
            }
        }

        const auto targetRes = edk::attrs::validate_attr_target(*schema, actualMask);
        if (!targetRes.ok) {
            AppendAttrDiagnostic(diagnostics, Severity::Error, "10241", *ti, targetRes.message);
            continue;
        }

        if (schema->name == "定时执行" && ti->handler != nullptr) {
            const auto& h = *ti->handler;
            if (!ti->ownerAssembly || ti->ownerAssembly->IsClass()) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10230", *ti,
                                     "@定时执行 只能标记普通程序集或窗口程序集中的无参子程序，不能用于类方法：" + h.name);
                continue;
            }
            if (!edk::attrs::try_parse_int_attr_value(ea.value, /*require_positive=*/true)) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10231", *ti,
                                     "@定时执行 的间隔毫秒数必须为正整数：" + h.name);
                continue;
            }
            if (!h.argumentVariables.empty()) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10232", *ti,
                                     "@定时执行 子程序不能有参数：" + h.name);
                continue;
            }
            if (h.resultType != 0u && h.resultType != edk::abi::sdt_bool) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10233", *ti,
                                     "@定时执行 子程序返回值仅支持留空或逻辑型（返回假自动停止）：" + h.name);
                continue;
            }
            if (HandlerHasBoolAttr(*attributes, h, "可错误", "fallible")) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10234", *ti,
                                     "@定时执行 子程序不支持直接标记 @可错误，请在子程序内使用 .尝试/.出错 块：" + h.name);
                continue;
            }
            if (outAutoTimerRoots && timerRootSet.insert(h.id).second)
                outAutoTimerRoots->push_back(h.id);
            continue;
        }

        const auto valueRes = edk::attrs::validate_attr_value(*schema, ea.value);
        if (!valueRes.ok) {
            AppendAttrDiagnostic(diagnostics, Severity::Error, "10243", *ti, valueRes.message);
            continue;
        }

        if (schema->name == "调用约定" && ti->handler != nullptr) {
            const auto& h = *ti->handler;
            if (ti->ownerAssembly && ti->ownerAssembly->IsClass()) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10250", *ti,
                                     "@调用约定 不能用于类方法，仅支持普通程序集/窗口程序集子程序或 DLL 命令：" + h.name);
                continue;
            }
            if (HandlerHasBoolAttr(*attributes, h, "异步", "async")) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10251", *ti,
                                     "@调用约定 不能与 @异步 组合使用：" + h.name);
                continue;
            }
            if (HandlerHasBoolAttr(*attributes, h, "可错误", "fallible")) {
                AppendAttrDiagnostic(diagnostics, Severity::Error, "10252", *ti,
                                     "@调用约定 不能与 @可错误 组合使用：" + h.name);
                continue;
            }
        }

        if (schema->name == "边界编码") {
            const auto enc = edk::attrs::try_parse_boundary_encoding(
                ea.value, edk::attrs::BoundaryEncoding::Utf8);
            if (enc && *enc != edk::attrs::BoundaryEncoding::Utf8) {
                if (!isWindowsTarget) {
                    const std::string_view trimmed = edk::attrs::trim_attr_ws(edk::attrs::strip_attr_quotes(ea.value));
                    AppendAttrDiagnostic(diagnostics, Severity::Error, "10244", *ti,
                                         "扩展属性“@边界编码 = " + std::string(trimmed) +
                                         "”仅支持 Windows 目标平台，非 Windows 平台仅支持 UTF-8。");
                    continue;
                }
                if (actualMask == edk::attrs::TargetMask::Handler && ti->handler != nullptr) {
                    CheckBoundaryEncodingLeafHandler(
                        model, *attributes, *ti, *enc, charset, resource, findLibraryCommand, diagnostics);
                }
            }
        }
    }

    return diagnostics;
}

}  // namespace easyc::semantics
