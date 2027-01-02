#include "saved_statement_internal.hpp"
#include "edk/ids.hpp"
#include "sdk/property.hpp"

#include <algorithm>
#include <stdexcept>

namespace easyc::codegen::saved_statement_detail {

std::optional<easy_lang::ResolvedReference> EasyclStatementCompileEnv::find_reference(std::string_view name_utf8,
                                                                                      bool /*is_assignment_lhs*/,
                                                                                      bool speculative,
                                                                                      std::string & /*out_error*/) {
    if (!speculative)
        ctx.lastName = std::string(name_utf8);
    if (auto ref = variable(ctx.handler.argumentVariables, name_utf8, true))
        return ref;
    if (auto ref = variable(ctx.handler.localVariables, name_utf8, false))
        return ref;
    const auto *a = ctx.program.FindAssembly(ctx.handler.assembly);
    // Class preparation subsequently flattens base fields into the derived assembly.
    const auto *owner = a;
    for (size_t depth = 0; owner && depth <= ctx.program.assemblies.size(); ++depth) {
        if (auto ref = variable(owner->variableList, name_utf8, false))
            return ref;
        owner = (owner->baseClass != 0u && owner->baseClass != 0xFFFFFFFFu)
            ? ctx.program.FindAssembly(owner->baseClass)
            : nullptr;
    }
    // Match IDE precedence: own units are local to the window, while
    // other forms and qualified references follow globals.
    const auto control = std::ranges::find_if(ctx.controls, [&](const auto &c) { return same(name_utf8, c.name); });
    const auto local = control != ctx.controls.end() && a && a->owner &&
        std::ranges::any_of(ctx.resources.forms, [&](const auto &f) {
            return f.id == a->owner && f.name == control->window;
        });
    const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
    if (!local) {
        if (!callerIsImported && ctx.importedDecls && !ctx.importedDecls->globals.empty()) {
            const program::GlobalVariable *hostGlobal = nullptr;
            for (const auto &g : ctx.program.globals)
                if (!ctx.importedDecls->globals.contains(g.id) && same(name_utf8, g.name))
                    addCandidate(hostGlobal, g, name_utf8);
            if (hostGlobal) {
                easy_lang::ResolvedReference out;
                out.id = hostGlobal->id;
                out.type = hostGlobal->type ? hostGlobal->type : abi::sdt_int;
                fillVariableArrayInfo(*hostGlobal, false, out.is_array, out.array_dims);
                return out;
            }
            const program::GlobalVariable *modGlobal = nullptr;
            for (const auto &g : ctx.program.globals)
                if (ctx.importedDecls->publicGlobals.contains(g.id) && same(name_utf8, g.name))
                    addCandidate(modGlobal, g, name_utf8);
            if (modGlobal) {
                easy_lang::ResolvedReference out;
                out.id = modGlobal->id;
                out.type = modGlobal->type ? modGlobal->type : abi::sdt_int;
                fillVariableArrayInfo(*modGlobal, false, out.is_array, out.array_dims);
                return out;
            }
        } else if (auto ref = variable(ctx.program.globals, name_utf8, false)) {
            return ref;
        }
    }
    if (control != ctx.controls.end()) {
        if (!control->id) {
            if (speculative)
                return std::nullopt;
            throw std::runtime_error("窗口或组件没有资源 ID：" + control->name);
        }
        if (!speculative)
            ctx.referencedControl = true;
        easy_lang::ResolvedReference ref;
        ref.id = control->id;
        ref.type = control->type;
        return ref;
    }
    if (a && a->IsClass()) {
        u32 baseId = a->baseClass;
        for (size_t depth = 0; baseId != 0u && baseId != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth) {
            const auto *base = ctx.program.FindAssembly(baseId);
            if (!base)
                break;
            if (same(name_utf8, base->name)) {
                easy_lang::ResolvedReference ref;
                ref.id = base->id;
                ref.type = base->id;
                ref.owner_only = true;
                return ref;
            }
            baseId = base->baseClass;
        }
    }
    if (ctx.target.universal)
        return std::nullopt;
    // 先匹配所有可见顶层窗口名（0x52xxxxxx），再匹配当前窗口子控件/菜单，
    // 避免“主窗口按钮与子窗口同名”（如 载入 (备份还原, , 假)）因窗体遍历顺序被误绑定到按钮。
    for (const auto &f : ctx.resources.forms) {
        if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->forms.contains(f.id))
            continue;
        if (same(name_utf8, f.name)) {
            easy_lang::ResolvedReference ref;
            ref.id = f.id;
            ref.type = f.id;
            return ref;
        }
    }
    for (const auto &f : ctx.resources.forms) {
        if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->forms.contains(f.id))
            continue;
        if (f.record.assemblyId == ctx.handler.assembly || (a && a->owner == f.id)) {
            for (const auto &u : f.units)
                if (same(name_utf8, u.name)) {
                    easy_lang::ResolvedReference ref;
                    ref.id = u.id;
                    ref.type = u.dataType;
                    return ref;
                }
            for (const auto &m : f.menus)
                if (same(name_utf8, m.name)) {
                    easy_lang::ResolvedReference ref;
                    ref.id = m.id;
                    ref.type = m.dataType;
                    return ref;
                }
        }
    }
    // Classic Win32 window code can omit the window name when accessing
    // properties of the current form itself (e.g. 可视 ＝ 真 / 标题 ＝ ...).
    if (a && a->IsWindow()) {
        for (const auto &f : ctx.resources.forms) {
            if (f.record.assemblyId != ctx.handler.assembly && a->owner != f.id) continue;
            const u32 rootUnitId = !f.units.empty() ? f.units.front().id : f.id;
            const u32 rootType = (!f.units.empty() && f.units.front().dataType)
                ? f.units.front().dataType
                : 0x10001u;
            if (const auto *libType = sdkRecord(ctx, rootType)) {
                const size_t lib = (rootType >> 16) - 1;
                if (libType->m_pPropertyBegin) {
                    for (int i = 0; i < libType->m_nPropertyCount; ++i) {
                        const auto &prop = libType->m_pPropertyBegin[i];
                        if (!abi::HasFlag(prop.m_wState, abi::PropertyState::Hidden) &&
                            sdkName(name_utf8, prop, *ctx.libraries[lib])) {
                            u32 propType = propertyType(prop.m_shtType);
                            if (prop.m_shtType == abi::PropertyKind::Font)
                                propType = resolveFontType(ctx, propType);
                            if (!propType)
                                break;
                            easy_lang::ResolvedReference ref;
                            ref.id = rootUnitId;
                            ref.type = propType;
                            ref.implicit_member_id = static_cast<u32>(i + 1);
                            ref.implicit_owner_type = rootType;
                            return ref;
                        }
                    }
                }
            }
            break;
        }
    }
    if (!speculative && !ctx.target.windows)
        ctx.unresolvedReference = std::string(name_utf8);
    return std::nullopt;
}

std::optional<easy_lang::ResolvedMember> EasyclStatementCompileEnv::find_member(uint32_t owner_type,
                                                                                std::string_view member_utf8,
                                                                                bool /*is_assignment_lhs*/,
                                                                                bool speculative,
                                                                                std::string & /*out_error*/) {
    if (!speculative)
        ctx.lastName = std::string(member_utf8);
    u32 sdkOwner = owner_type;
    u32 encodedOwner = 0u;
    for (const auto &f : ctx.resources.forms) {
        if (f.id != owner_type || ctx.target.universal)
            continue;
        for (const auto &u : f.units)
            if (same(member_utf8, u.name)) {
                easy_lang::ResolvedMember res;
                res.member_id = u.id;
                res.value_type = u.dataType;
                return res;
            }
        for (const auto &m : f.menus)
            if (same(member_utf8, m.name)) {
                easy_lang::ResolvedMember res;
                res.member_id = m.id;
                res.value_type = m.dataType;
                return res;
            }
        const auto *winAsm = f.record.assemblyId ? ctx.program.FindAssembly(f.record.assemblyId) : nullptr;
        if (!winAsm) {
            for (const auto &candAsm : ctx.program.assemblies) {
                if (candAsm.IsWindow() && candAsm.owner == f.id) {
                    winAsm = &candAsm;
                    break;
                }
            }
        }
        if (winAsm) {
            for (const auto &v : winAsm->variableList) {
                if (same(member_utf8, v.name)) {
                    easy_lang::ResolvedMember res;
                    res.member_id = v.id;
                    res.encoded_owner_type = f.id;
                    res.value_type = v.type ? v.type : abi::sdt_int;
                    fillVariableArrayInfo(v, false, res.is_array, res.array_dims);
                    return res;
                }
            }
        }
        sdkOwner = (!f.units.empty() && f.units.front().dataType)
            ? f.units.front().dataType
            : 0x10001u;
        encodedOwner = sdkOwner;
        break;
    }
    if (edk::ids::IsUserDataType(sdkOwner)) {
        for (const auto &type : ctx.program.dataTypes) {
            if (type.id != sdkOwner) continue;
            for (const auto &member : type.memberList) {
                if (!same(member_utf8, member.name)) continue;
                easy_lang::ResolvedMember res;
                res.member_id = member.id;
                res.encoded_owner_type = encodedOwner;
                res.value_type = member.type ? member.type : abi::sdt_int;
                fillVariableArrayInfo(member, false, res.is_array, res.array_dims);
                return res;
            }
        }
    }
    if (edk::ids::AssemblyKindOf(sdkOwner) == edk::ids::AssemblyKind::Class) {
        u32 curCls = sdkOwner;
        for (size_t depth = 0; curCls != 0u && curCls != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth) {
            const auto *cls = ctx.program.FindAssembly(curCls);
            if (!cls)
                break;
            for (const auto &v : cls->variableList) {
                if (!same(member_utf8, v.name)) continue;
                easy_lang::ResolvedMember res;
                res.member_id = v.id;
                res.encoded_owner_type = encodedOwner;
                res.value_type = v.type ? v.type : abi::sdt_int;
                fillVariableArrayInfo(v, false, res.is_array, res.array_dims);
                return res;
            }
            curCls = cls->baseClass;
        }
    }
    if (const auto *libType = sdkRecord(ctx, sdkOwner)) {
        const size_t lib = (sdkOwner >> 16) - 1;
        if (libType->m_pPropertyBegin) {
            for (int i = 0; i < libType->m_nPropertyCount; ++i) {
                const auto &prop = libType->m_pPropertyBegin[i];
                if (!abi::HasFlag(prop.m_wState, abi::PropertyState::Hidden) &&
                    sdkName(member_utf8, prop, *ctx.libraries[lib])) {
                    u32 propType = propertyType(prop.m_shtType);
                    if (prop.m_shtType == abi::PropertyKind::Font)
                        propType = resolveFontType(ctx, propType);
                    if (!propType)
                        return std::nullopt;
                    easy_lang::ResolvedMember res;
                    res.member_id = static_cast<u32>(i + 1);
                    res.encoded_owner_type = encodedOwner;
                    res.value_type = propType;
                    return res;
                }
            }
        }
        if (libType->m_pElementBegin) {
            for (int i = 0; i < libType->m_nElementCount; ++i) {
                const auto &el = libType->m_pElementBegin[i];
                if (!abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) &&
                    sdkName(member_utf8, el, *ctx.libraries[lib])) {
                    easy_lang::ResolvedMember res;
                    res.member_id = static_cast<u32>(i + 1);
                    res.encoded_owner_type = encodedOwner;
                    res.value_type = sdkType(el.m_dtType, lib);
                    if (el.m_pArySpec != nullptr && el.m_pArySpec[0] != 0u && el.m_pArySpec[0] <= 127u) {
                        res.is_array = true;
                        res.array_dims = el.m_pArySpec[0];
                    }
                    return res;
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedConstant> EasyclStatementCompileEnv::resolve_constant(std::string_view name_utf8,
                                                                                       std::string & /*out_error*/) {
    ctx.lastName = std::string(name_utf8);
    const auto split = name_utf8.find("::");
    const auto qualifier = split == std::string_view::npos ? std::string_view{} : name_utf8.substr(0, split);
    const auto name = qualifier.empty() ? name_utf8 : name_utf8.substr(split + 2);
    if (const size_t dot = name.find('.'); dot != std::string_view::npos) {
        const std::string_view typeName = name.substr(0, dot);
        const std::string_view elemName = name.substr(dot + 1);
        for (size_t l = 0; l < ctx.libraries.size(); ++l) {
            if (!ctx.libraries[l] || !matchesLibraryQualifier(ctx, l, qualifier)) continue;
            const auto &lib = *ctx.libraries[l];
            if (!lib.m_pDataType || lib.m_nDataTypeCount <= 0) continue;
            for (int t = 0; t < lib.m_nDataTypeCount; ++t) {
                const auto &dt = lib.m_pDataType[t];
                if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) ||
                    !dt.m_pElementBegin || dt.m_nElementCount <= 0)
                    continue;
                if (!sdkName(typeName, dt, lib)) continue;
                for (int e = 0; e < dt.m_nElementCount; ++e) {
                    const auto &el = dt.m_pElementBegin[e];
                    if (!abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) &&
                        sdkName(elemName, el, lib)) {
                        easy_lang::ResolvedConstant res;
                        res.kind = easy_lang::ResolvedConstant::Kind::SdkTypeElement;
                        res.owner_type = u32((l + 1) << 16) | u32(t + 1);
                        res.id = u32(e + 1);
                        res.value_type = sdkType(el.m_dtType, l);
                        return res;
                    }
                }
            }
        }
    }
    const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
    if (!callerIsImported && ctx.importedDecls && !ctx.importedDecls->constants.empty()) {
        if (qualifier.empty()) {
            for (const auto &v : ctx.resources.constants) {
                if (ctx.importedDecls->constants.contains(v.id)) continue;
                if (same(name, v.name)) {
                    easy_lang::ResolvedConstant res;
                    res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                    res.id = v.id;
                    res.value_type = constantValueType(v.decodedValue.kind);
                    return res;
                }
            }
            const eobjparse::sections::ResourceConstant *modConst = nullptr;
            for (const auto &v : ctx.resources.constants) {
                if (!ctx.importedDecls->publicConstants.contains(v.id)) continue;
                if (same(name, v.name))
                    addCandidate(modConst, v, ctx.lastName);
            }
            if (modConst) {
                easy_lang::ResolvedConstant res;
                res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                res.id = modConst->id;
                res.value_type = constantValueType(modConst->decodedValue.kind);
                return res;
            }
        } else {
            const eobjparse::sections::ResourceConstant *modConst = nullptr;
            for (const auto &v : ctx.resources.constants) {
                if (!ctx.importedDecls->publicConstants.contains(v.id)) continue;
                const auto it = ctx.importedDecls->constants.find(v.id);
                if (it == ctx.importedDecls->constants.end() ||
                    !matchesModuleQualifier(ctx, v.id, it->second, &ctx.importedDecls->constantAliases, qualifier))
                    continue;
                if (same(name, v.name))
                    addCandidate(modConst, v, ctx.lastName);
            }
            if (modConst) {
                easy_lang::ResolvedConstant res;
                res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                res.id = modConst->id;
                res.value_type = constantValueType(modConst->decodedValue.kind);
                return res;
            }
        }
    } else if (qualifier.empty()) {
        for (const auto &v : ctx.resources.constants) {
            if (same(name, v.name)) {
                easy_lang::ResolvedConstant res;
                res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                res.id = v.id;
                res.value_type = constantValueType(v.decodedValue.kind);
                return res;
            }
        }
    }
    for (size_t l = 0; l < ctx.libraries.size(); ++l) {
        if (!ctx.libraries[l] || !matchesLibraryQualifier(ctx, l, qualifier)) continue;
        const auto &lib = *ctx.libraries[l];
        if (!lib.m_pLibConst) continue;
        for (int i = 0; i < lib.m_nLibConstCount; ++i) {
            const auto &c = lib.m_pLibConst[i];
            if (sdkName(name, c, lib)) {
                easy_lang::ResolvedConstant res;
                res.kind = easy_lang::ResolvedConstant::Kind::LibraryConstant;
                res.id = u32((i + 1) << 16) | u32(l + 1);
                res.value_type = libConstValueType(c.m_shtType);
                return res;
            }
        }
    }
    return std::nullopt;
}

std::optional<uint32_t> EasyclStatementCompileEnv::resolve_subprogram_address(std::string_view name_utf8,
                                                                              std::string & /*out_error*/) {
    ctx.lastName = std::string(name_utf8);
    const auto split = name_utf8.find("::");
    const auto qualifier = split == std::string_view::npos ? std::string_view{} : name_utf8.substr(0, split);
    const auto name = qualifier.empty() ? name_utf8 : name_utf8.substr(split + 2);
    const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
    if (const auto *curAsm = ctx.program.FindAssembly(ctx.handler.assembly);
        curAsm && !curAsm->IsClass() &&
        (qualifier.empty() || (!callerIsImported && same(qualifier, curAsm->name)))) {
        for (const auto &h : ctx.program.handlers) {
            if (h.assembly == curAsm->id && same(name, h.name))
                return h.id;
        }
    }
    for (const auto &h : ctx.program.handlers) {
        if (!same(name, h.name)) continue;
        const auto *a = ctx.program.FindAssembly(h.assembly);
        if (!a || (!a->IsOrdinary() && !a->IsWindow())) continue;
        const auto it = ctx.importedHandlers.find(h.id);
        const bool imported = (it != ctx.importedHandlers.end());
        const bool isPublic = imported && ctx.importedPublicHandlers
            ? ctx.importedPublicHandlers->contains(h.id)
            : h.IsPublic();
        if (imported && !isPublic && h.assembly != ctx.handler.assembly)
            continue;
        if (qualifier.empty())
            return h.id;
        if (imported
                ? matchesModuleQualifier(ctx, h.id, it->second,
                                         ctx.importedDecls ? &ctx.importedDecls->handlerAliases : nullptr,
                                         qualifier)
                : same(qualifier, a->name))
            return h.id;
    }
    return std::nullopt;
}

} // namespace easyc::codegen::saved_statement_detail
