#include "driver/compile_internal.hpp"
#include "driver/event_binding.hpp"
#include "driver/restore_statements.hpp"
#include "driver/universal_events.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/classes.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/util/reader.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/universal_controls.hpp"
#include "llvm/saved_references.hpp"
#include <edk/runtime_identity.hpp>
#if defined(_WIN32)
#include "../../../../tools/toolchain/desktop_paths.hpp"
#endif

#include <algorithm>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace easyc::codegen {

namespace compile_detail {
namespace {

bool containsNonAsciiBytes(const u8 *data, size_t len) noexcept {
    for (size_t i = 0; i < len; ++i) {
        if (data[i] >= 0x80u)
            return true;
    }
    return false;
}

edk::bytes convertLegacyFormUnitToUtf8(const edk::bytes &rawPayload,
                                       text::Charset sourceCharset,
                                       u32 win32Slot,
                                       bool &warnedLegacyWin32Props) {
    if (sourceCharset == text::Charset::Utf8 || rawPayload.size() < edk::form::kCommonHeaderSize)
        return rawPayload;
    edk::form::UnitRecordSpans spans{};
    if (!edk::form::ParseUnitRecordSpans(rawPayload.data(), rawPayload.size(), spans))
        return rawPayload;

    auto decodeText = [&](size_t off, size_t len) -> std::string {
        if (len == 0) return {};
        return text::DecodeToUtf8(
            std::string_view(reinterpret_cast<const char *>(rawPayload.data() + off), len),
            sourceCharset);
    };
    const std::string nameUtf8 = decodeText(spans.nameOffset, spans.nameLength);
    const std::string remarkUtf8 = decodeText(spans.remarkOffset, spans.remarkLength);
    const std::string tagUtf8 = decodeText(spans.tagOffset, spans.tagLength);

    const u8 *propsPtr = rawPayload.data() + spans.propertiesOffset;
    const size_t propsLen = spans.propertiesLength;
    const bool legacyGbk =
        sourceCharset == text::Charset::Gbk || sourceCharset == text::Charset::Unknown;
    if (legacyGbk && win32Slot != 0 && propsLen > 0 && !warnedLegacyWin32Props) {
        const u32 rawType = ReadU32At(rawPayload, 0u);
        const u32 libSlot = rawType >> 16;
        if (libSlot == win32Slot + 1u && containsNonAsciiBytes(propsPtr, propsLen)) {
            warnedLegacyWin32Props = true;
            std::cerr << "警告：检测到未迁移的旧 GBK 窗体控件二进制设计属性（组件“"
                      << (nameUtf8.empty() ? std::string("<未命名>") : nameUtf8)
                      << "”）。easycl 不再在进程内加载 win32.fne 执行旧版属性转码，请先运行 easy_migrate 升级为 UTF-8 工程（*.eproj 或 UTF-8 .e）。\n";
        }
    }

    edk::bytes out;
    auto appendRaw = [&](const void *p, size_t n) {
        if (!n) return;
        const size_t at = out.size();
        out.resize(at + n);
        std::memcpy(out.mutable_data() + at, p, n);
    };
    auto appendZStr = [&](const std::string &s) {
        appendRaw(s.data(), s.size());
        out.push_back(0);
    };
    appendRaw(rawPayload.data(), spans.nameOffset);
    appendZStr(nameUtf8);
    appendZStr(remarkUtf8);
    appendRaw(rawPayload.data() + spans.bodyOffset, spans.tagOffset - spans.bodyOffset);
    appendZStr(tagUtf8);
    appendRaw(rawPayload.data() + spans.afterTagOffset, spans.propertiesOffset - spans.afterTagOffset);
    appendRaw(propsPtr, propsLen);
    return out;
}

void serializeFormsForLlvm(const std::vector<PackageSourceForm> &forms,
                           const LibrarySession &session,
                           EncodedProgram &generated) {
    if (forms.empty())
        return;
    std::vector<u32> selected;
    for (const auto &form : forms) {
        selected.push_back(form.id);
        if (!form.units.empty())
            generated.units[form.id] = {form.id, form.units.front().id, PackageFormGet(form.units.front().payload, 0)};
        for (const auto &unit : form.units) {
            const auto type = PackageFormGet(unit.payload, 0);
            generated.units[unit.id] = {form.id, unit.id, type};
            const u32 lib = (type & ~0x20000000u) >> 16, index = type & 0xffff;
            if (lib && lib <= session.bindings.info.size() && index)
                generated.usedTypes.emplace(lib - 1, index - 1);
            generated.usesOdbc |= type == 0x1002e || type == 0x1002f;
        }
    }
    if (!SerializeForms(forms, selected, generated.ids, generated.ids, generated.forms,
                        &generated.formHandlers, &generated.formHandlerUnitTypes))
        throw std::runtime_error("cannot serialize LLVM form events");
}

}  // namespace

PendingStatementState InspectPendingSavedStatements(const program::ProgramModel &model,
                                                    text::Charset charset) {
    PendingStatementState state = PendingStatementState::None;
    for (const auto &handler : model.handlers) {
        const edk::bytes::view original(handler.code.statements);
        if (original.empty()) continue;

        auto classifyRow = [&](size_t at) -> PendingStatementState {
            if (at >= original.size() || original.size() - at < 19 ||
                !eobjparse::program::IsStatementTag(original[at]))
                return PendingStatementState::None;
            const u16 lib = ReadU16At(original, at + 5);
            const u16 flags = ReadU16At(original, at + 7);
            if (!eobjparse::program::IsPendingStatementFlags(flags) ||
                eobjparse::program::IsMaskedStatement(flags) ||
                eobjparse::program::IsFoldedBlockHeader(original[at], lib, flags))
                return PendingStatementState::None;
            const u32 sourceBytes = ReadU32At(original, at + 9);
            if (!sourceBytes)
                return PendingStatementState::None;
            if (sourceBytes > original.size() - at - 19)
                return PendingStatementState::HasCode;
            const size_t comment = at + 13 + sourceBytes;
            const u32 commentBytes = ReadU32At(original, comment);
            if (commentBytes > original.size() - comment - 6)
                return PendingStatementState::HasCode;
            const size_t tokens = comment + 4 + commentBytes;
            if (original[tokens] != eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget) ||
                original[tokens + 1] != eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd))
                return PendingStatementState::None;
            std::string_view source(reinterpret_cast<const char *>(original.data() + at + 13), sourceBytes);
            if (source.ends_with('\0')) source.remove_suffix(1);
            if (original[at] == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement) &&
                eobjparse::program::IsPureCommentText(text::DecodeToUtf8(source, charset)))
                return PendingStatementState::PureCommentsOnly;
            return PendingStatementState::HasCode;
        };

        auto walkRange = [&](auto &&self, size_t begin, size_t end, u32 depth) -> void {
            if (depth > 64u || state == PendingStatementState::HasCode)
                return;
            for (size_t at = begin; at < end;) {
                const size_t span = program::EncodedRecordSize(original, at);
                if (!span || span > end - at) {
                    if (classifyRow(at) == PendingStatementState::HasCode)
                        state = PendingStatementState::HasCode;
                    break;
                }
                if (span >= 19) {
                    const u8 tag = original[at];
                    const u16 lib = ReadU16At(original, at + 5);
                    const u16 flags = ReadU16At(original, at + 7);
                    if (eobjparse::program::IsFoldedBlockHeader(tag, lib, flags)) {
                        const u32 payloadLen = ReadU32At(original, at + 1);
                        const size_t payloadBegin = at + span;
                        if (payloadLen > end - payloadBegin)
                            break;
                        const size_t payloadEnd = payloadBegin + payloadLen;
                        if (!eobjparse::program::IsMaskedStatement(flags)) {
                            self(self, payloadBegin, payloadEnd, depth + 1u);
                            if (state == PendingStatementState::HasCode)
                                return;
                        }
                        at = payloadEnd;
                        continue;
                    }
                }
                const auto rowState = classifyRow(at);
                if (rowState == PendingStatementState::HasCode) {
                    state = PendingStatementState::HasCode;
                    return;
                }
                if (rowState == PendingStatementState::PureCommentsOnly)
                    state = PendingStatementState::PureCommentsOnly;
                at += span;
            }
        };

        walkRange(walkRange, 0, original.size(), 0u);
        if (state == PendingStatementState::HasCode)
            return state;
    }
    return state;
}

void RestorePendingStatementsIfNeeded(
    LibrarySession &session,
    program::ProgramModel &model,
    const eobjparse::sections::ProgramResource &resource,
    text::Charset charset,
    const std::map<u32, std::string> &importedHandlers,
    project::TargetAvailability target,
    program::SourceIndex *sources,
    const program::SourceMap *sourceMap,
    const std::set<u32> *importedPublicHandlers,
    const ImportedDeclarationVisibility *importedDecls) {
    const auto pending = InspectPendingSavedStatements(model, charset);
    if (pending == PendingStatementState::HasCode) {
        session.restoreSavedStatements(model, resource, charset, importedHandlers, target,
                                       sources, sourceMap, importedPublicHandlers, importedDecls);
    } else if (pending == PendingStatementState::PureCommentsOnly) {
        RestoreSavedStatements(model, resource, {}, charset, {}, {}, sources, sourceMap);
    }
}

std::vector<PackageSourceForm> BindForms(program::ProgramModel &model,
                                         const eobjparse::sections::ProgramResource &resource,
                                         const edk::bytes &eventNames,
                                         const LibrarySession &session,
                                         text::Charset sourceCharset) {
    const auto &libraries = session.bindings;
    const auto win32Slot = Win32Slot(model);
    bool warnedLegacyWin32Props = false;

    std::vector<PackageSourceForm> forms;
    for (const auto &f : resource.forms) {
        PackageSourceForm form{f.id, f.pointerSlot, f.record, f.name.c_str(), {}};
        std::unordered_map<u32, PackageFormUnit> units;
        for (const auto &unit : f.units) {
            edk::bytes payload = sourceCharset == text::Charset::Utf8
                ? unit.rawPayload
                : convertLegacyFormUnitToUtf8(unit.rawPayload, sourceCharset, win32Slot, warnedLegacyWin32Props);
            units.emplace(unit.id, PackageFormUnit{unit.id, unit.name.c_str(), std::move(payload)});
        }
        for (const auto &menu : f.menus) {
            edk::bytes payload = menu.rawPayload;
            if (menu.complete) {
                // ERT/Win32 运行时统一按 UTF-8 读取菜单项标题与属性；旧 GBK 工程的 menu.rawPayload 仍存原始 GBK 字节，
                // 打包前同步重定位后的类型与点击事件句柄并按 UTF-8 重编码，避免菜单栏乱码和 .标题 比对失败。
                auto utf8Menu = menu;
                if (menu.rawPayload.size() >= 4u) {
                    const u32 rawType = ReadU32At(menu.rawPayload, 0u);
                    if (rawType) utf8Menu.dataType = rawType;
                    const auto handlerPos = PackageFormSpecialHandlerAt(menu.rawPayload);
                    if (handlerPos + 4u <= menu.rawPayload.size())
                        utf8Menu.clickEventHandler = ReadU32At(menu.rawPayload, handlerPos);
                }
                payload = eobjparse::sections::WriteFormMenu(utf8Menu, text::Charset::Utf8, false);
            }
            units.emplace(menu.id, PackageFormUnit{menu.id, menu.name.c_str(), std::move(payload)});
        }
        size_t count = f.units.size() + f.menus.size();
        if (count > f.rawUnitTable.size() / 8 || count != units.size())
            throw std::runtime_error("invalid form unit table");
        for (size_t i = 0; i < count; ++i) {
            u32 id;
            std::memcpy(&id, f.rawUnitTable.data() + 4 * i, 4);
            form.units.push_back(std::move(units.at(id)));
        }
        forms.push_back(std::move(form));
    }
    if (forms.empty())
        return forms;
    std::vector<PackageFormTypeEvents> types;
    for (u32 lib = 0; lib < libraries.info.size(); ++lib) {
        const auto *info = libraries.info[lib];
        if (!info || !info->m_pDataType)
            continue;
        for (int t = 0; t < info->m_nDataTypeCount; ++t) {
            const auto &type = info->m_pDataType[t];
            PackageFormTypeEvents row{
                ((lib + 1) << 16) | u32(t + 1),
                !edk::abi::HasFlag(type.m_dwState, edk::abi::DataTypeState::FunctionProvider), {}};
            const auto *old = reinterpret_cast<const edk::abi::event_info *>(type.m_pEventBegin);
            bool modern = type.m_nEventCount &&
                          edk::abi::HasFlag(old[0].m_dwState, edk::abi::EventState::Version2);
            for (int e = 0; e < type.m_nEventCount; ++e) {
                auto *ext = modern ? type.m_pEventBegin + e : nullptr;
                auto event = SdkEvent(modern ? reinterpret_cast<const edk::abi::event_info *>(ext) : old + e,
                                      ext, lib, e, edk::abi::Raw(info->m_nLanguage));
                if (win32Slot && info->m_szGuid) {
                    auto relocate = [&](u32 typeId) {
                        return edk::runtime::relocate_window_type(info->m_szGuid, typeId, win32Slot);
                    };
                    event.resultType = relocate(event.resultType);
                    for (auto &param : event.parameters) param.type = relocate(param.type);
                }
                row.events.push_back(std::move(event));
            }
            types.push_back(std::move(row));
        }
    }
    std::vector<PackageFormHandler> handlers;
    for (const auto &h : model.handlers) {
        PackageFormHandler row{h.id, h.assembly, h.resultType, h.flags, h.name.c_str(), {}};
        for (const auto &a : h.argumentVariables)
            row.parameters.push_back({a.type, a.flags, a.dimensions != 0});
        handlers.push_back(std::move(row));
    }
    const auto builtins = BuiltinEvents();
    if (!eventNames.empty())
        RestoreSourceEventNames(eventNames, forms, types, builtins, handlers);
    if (!BindFormEvents(forms, handlers, types, builtins))
        throw std::runtime_error("cannot bind form events");
    for (size_t i = 0; i < handlers.size(); ++i)
        model.handlers[i].flags = handlers[i].flags;
    return forms;
}

std::map<u32, std::string> CollectEpkHandlerPackages(
    const program::ProgramModel &model,
    const eobjparse::sections::PackageInfo &packages,
    const eobjparse::sections::ExtendedAttributes &activeAttributes) {
    std::map<u32, std::string> epkHandlerPackages;
    for (size_t i = 0; i < model.handlers.size() && i < packages.packageNames.size(); ++i) {
        if (!packages.packageNames[i].empty())
            epkHandlerPackages.emplace(model.handlers[i].id, packages.packageNames[i]);
    }
    // 回退读取 0x12 扩展属性中的“.属性 易包”，兼容未同步 0x0D PackageInfo1 的工程
    for (const auto &h : model.handlers) {
        if (epkHandlerPackages.contains(h.id)) continue;
        if (const auto *ea = activeAttributes.FindFirst(h.id, 0u, "易包")) {
            std::string_view pv = ea->value;
            while (!pv.empty() && (pv.front() == ' ' || pv.front() == '\t')) pv.remove_prefix(1);
            while (!pv.empty() && (pv.back() == ' ' || pv.back() == '\t')) pv.remove_suffix(1);
            if (pv.size() >= 2 && pv.front() == '"' && pv.back() == '"') {
                pv = pv.substr(1, pv.size() - 2);
            } else if (pv.starts_with("\xE2\x80\x9C") && pv.ends_with("\xE2\x80\x9D") && pv.size() >= 6) {
                pv = pv.substr(3, pv.size() - 6);
            }
            if (!pv.empty()) epkHandlerPackages.emplace(h.id, std::string(pv));
        }
    }
    return epkHandlerPackages;
}

void NormalizeAndResolveEntry(program::ProgramModel &program,
                              const eobjparse::sections::SystemInfo &system,
                              const eobjparse::sections::ProgramResource &resource,
                              const config::CommandLine &line,
                              const config::TargetSpec &spec,
                              bool dllProject) {
    // 原版 IDE 参数表中留空的占位行（无名、无类型、无标志、非数组且语句流未引用）不计入形参列表。
    const auto streamContainsId = [](const edk::bytes &stmts, u32 id) -> bool {
        if (stmts.size() < 4u) return false;
        const u8 needle[4] = {
            static_cast<u8>(id & 0xFFu),
            static_cast<u8>((id >> 8u) & 0xFFu),
            static_cast<u8>((id >> 16u) & 0xFFu),
            static_cast<u8>((id >> 24u) & 0xFFu),
        };
        for (size_t i = 0; i + 4u <= stmts.size(); ++i) {
            if (std::memcmp(stmts.data() + i, needle, 4u) == 0)
                return true;
        }
        return false;
    };
    for (auto &handler : program.handlers) {
        const auto erased = std::erase_if(handler.argumentVariables, [&](const program::Variable &v) {
            return v.name.empty() && v.type == 0u && v.flags == 0u && v.dimensions == 0u &&
                   !streamContainsId(handler.code.statements, v.id);
        });
        if (erased > 0u)
            handler.argumentCount = static_cast<u32>(handler.argumentVariables.size());
    }
    // DeclarationWarnings has already reported each omitted variable type.
    const auto normalizeVariables = [](auto &variables) {
        for (auto &variable : variables) {
            if (variable.type == 0) variable.type = edk::abi::sdt_int;
            if (variable.dimensions > 200u) {
                variable.dimensions = 0;
                variable.arrayBounds.clear();
            }
        }
    };
    normalizeVariables(program.globals);
    for (auto &assembly : program.assemblies) normalizeVariables(assembly.variableList);
    for (auto &handler : program.handlers) {
        normalizeVariables(handler.argumentVariables);
        normalizeVariables(handler.localVariables);
    }
    if (!program.mainMethod && !spec.isStaticLib()) {
        if (auto entry = project::ResolveEntry(program, &system, &resource, line.options.entryPreference))
            program.mainMethod = entry->id;
        else if (!spec.isEpk())
            throw std::runtime_error(entry.error().ToString());
    }
    if (!program.mainMethod && !dllProject && !spec.isStaticLib())
        throw std::runtime_error("no entry point");
}

void RunFrontendChecksAndEmitLlvmIr(IrPipelineContext &ctx) {
    projection::Input input;
    // 运行时统一采用 UTF-8（旧版 GBK .e 源码在读取阶段解码为内部 UTF-8，发射阶段统一输出 UTF-8 字节）。
    input.runtimeCharset = text::Charset::Utf8;
    for (auto &descriptor : ctx.session.bindings.descriptors)
        descriptor = text::EncodeFromUtf8(descriptor, input.runtimeCharset);
    input.systemInfo = &ctx.system;
    input.userInfo = &ctx.user;
    input.resource = &ctx.resource;
    input.savedNames = &ctx.names;
    input.importedHandlerModules = &ctx.importedHandlerModules;
    input.importedPublicHandlers = &ctx.importedPublicHandlers;
    input.initialModules = &ctx.initial;
    input.compileConditions = &ctx.conditions;
    input.extendedAttributes = &ctx.activeAttributes;
    input.findLibraryCommand = [&](u16 slot, u32 id) { return ctx.session.findCommand(slot, id); };
    input.findLibraryConstant = [&](u16 slot, u16 ordinal) { return ctx.session.findConstant(slot, ordinal); };
    input.findEnumElement = [&](u16 slot, u16 typeOrd, u32 elemOrd) {
        return ctx.session.findEnumElement(slot, typeOrd, elemOrd);
    };
    input.sourcePath = text::WideToUtf8(ctx.source.wstring());
    input.sourceMap = ctx.sourceMap;
    input.settings.entryPreference = ctx.line.options.entryPreference;
    input.settings.noiseLevel = ctx.line.options.noiseLevel;
    input.settings.dllStackCheck = ctx.line.options.dllStackCheck;
    input.settings.rawByRefPassing = !ctx.line.options.checkByRef;
    input.debugBuild = ctx.line.DebugBuild();
    input.settings.skipArrayBounds = !ctx.spec.isAar() && !ctx.line.options.boundsCheck;
    input.program = &ctx.program;

    const auto classes = program::ClassModel::Build(
        ctx.program, ctx.system.charset, ctx.epkHandlerPackages.empty() ? nullptr : &ctx.epkHandlerPackages);
    ctx.generated.initializers = Checked(ctx.initial.ValidatedHandlerIds());
    const auto graph = program::BuildCallGraph(ctx.program, ctx.system.charset, program::BuildVariableIndex(ctx.program));
    // 原版仅对可达代码实际引用到的静态/程序集类变量生成构造与析构，未引用变量只保留定义不初始化；
    // 编译易包时公开类方法会在 EmitLlvmProgram 补充为导出根，保守不裁剪静态类对象。
    const bool pruneStaticClassObjects = !ctx.spec.isEpk();
    std::vector<u32> reachRoots = ctx.generated.initializers;
    if (ctx.spec.isStaticLib()) {
        for (const auto &handler : ctx.program.handlers) {
            if (!handler.IsPublic()) continue;
            const auto *owner = ctx.program.FindAssembly(handler.assembly);
            if (!owner) continue;
            if (owner->IsClass() &&
                (!ctx.user.exportPublicClassMethods || !owner->IsPublicClass() || owner->name.empty()))
                continue;
            if (std::ranges::find(reachRoots, handler.id) == reachRoots.end())
                reachRoots.push_back(handler.id);
        }
    }
    for (u32 tid : ctx.autoTimerRoots) {
        if (std::ranges::find(reachRoots, tid) == reachRoots.end())
            reachRoots.push_back(tid);
    }
    project::ExternalDeclarations externalDecls;
    if (!ctx.program.importedHandlerIds.empty() || !ctx.program.importedAssemblyIds.empty()) {
        externalDecls.handlers = &ctx.program.importedHandlerIds;
        externalDecls.assemblies = &ctx.program.importedAssemblyIds;
    }
    auto calls = project::AnalyzeReachableCalls(
        ctx.program, classes, &ctx.system, ctx.packageForms ? &ctx.resource : nullptr, nullptr,
        (externalDecls.handlers || externalDecls.assemblies) ? &externalDecls : nullptr,
        graph, reachRoots, ctx.spec.is64Bit(), pruneStaticClassObjects);

    const llvm_ir::SavedReferences savedReferences(input);
    for (const auto &method : ctx.program.handlers) {
        auto *owner = ctx.program.FindAssembly(method.assembly);
        if (!owner) continue;
        const bool unreachableImported =
            ctx.program.importedHandlerIds.contains(method.id) &&
            !calls.allReachable && !calls.reachable.contains(method.id);
        if (!unreachableImported) {
            savedReferences.check(method, *owner, ctx.system.charset, ctx.spec.isDynamic(),
                                  ctx.generated.diagnostics, ctx.sources);
        } else {
            std::vector<std::string> deadImportedDiags;
            savedReferences.check(method, *owner, ctx.system.charset, ctx.spec.isDynamic(),
                                  deadImportedDiags, ctx.sources);
            for (auto &d : deadImportedDiags) {
                if (d.starts_with("错误("))
                    d.replace(0, std::string_view("错误(").size(), "警告(");
                ctx.warningTracker.emit(d + "（来自未调用的引用易模块私有代码，已降级为警告）");
            }
        }
    }
    const auto issues = semantics::CheckRequiredCallArguments(
        input, ctx.system.charset, nullptr, &ctx.packages, /*includeCallbacks=*/true);
    for (const auto &issue : issues)
        ctx.generated.diagnostics.push_back(std::format("错误({}): {} {}", issue.code, issue.message,
            program::FormatStatementLocation(issue.handlerId, issue.statementOffset, ctx.sources, ctx.sourceMap)));
    const auto exportAbi = ctx.spec.isEpk() ? semantics::ExportAbi::EasyPackage :
        ctx.spec.isAar() ? semantics::ExportAbi::AndroidLibrary :
        ctx.spec.isStaticLib() ? semantics::ExportAbi::StaticLibrary : semantics::ExportAbi::WindowsDll;
    for (const auto &diag : semantics::CheckDllExportSignatures(ctx.program, &ctx.system, &ctx.user, &ctx.packages, exportAbi))
        ctx.generated.diagnostics.push_back(std::format("错误({}): {}{}", diag.code, diag.message,
            semantics::FormatDiagnosticLocationTag(diag, ctx.sources, ctx.sourceMap)));
    CheckTargetPlatform(input, ctx.system.charset, ctx.spec, ctx.session, ctx.packages, ctx.generated.diagnostics, ctx.sources);
    input.libraryAttrSchemas = ctx.libraryAttrSchemas;
    if (!ctx.generated.diagnostics.empty())
        throw CompilationError(std::move(ctx.generated.diagnostics));

    // 保留窗体类型直到可达性检查完成，随后丢弃模块内未使用的传统设计表和事件根。
    if (!ctx.packageForms) ctx.resource.forms.clear();

    const fs::path exeDir = CurrentExecutableDirectory();
    const fs::path tcRoot = ctx.line.toolchain.empty() ? fs::path{} : fs::path(text::Utf8ToWide(ctx.line.toolchain));
    const fs::path libInstallRoot = rt::InstallRootForLibraries(ctx.libDir);
    PopulatePluginSearchDirs(input, ctx.line, ctx.source, ctx.libDir, exeDir);

    // Unified LLVM + standard-linker pipeline for normal dynamic, F5 debug, and static builds.
    ctx.generated.liveStaticClassObjects = std::move(calls.liveStaticClassObjects);
    if (ctx.line.verbose && ctx.spec.is64Bit())
        std::cerr << "LLVM x64: roots=" << calls.roots.size() << ", initializers=" << ctx.generated.initializers.size()
                  << ", reachable=" << calls.reachable.size() << '\n';
    for (const auto &method : ctx.program.handlers)
        if (calls.allReachable || calls.reachable.contains(method.id))
            ctx.generated.ids.push_back(method.id);
    if (!ctx.spec.isStaticLib()) {
        if (auto entry = project::ResolveEntry(ctx.program, &ctx.system, &ctx.resource, ctx.line.options.entryPreference))
            ctx.generated.windowEntry = entry->kind == project::EntryKind::Window;
        else if (!ctx.spec.isEpk())
            throw std::runtime_error(entry.error().ToString());
    }
    ctx.generated.target = ctx.spec;
    ctx.generated.epackage = ctx.spec.isEpk();
    serializeFormsForLlvm(ctx.forms, ctx.session, ctx.generated);

    ctx.session.ensureLoadedForModelTypes(ctx.program, &ctx.generated.ids);
    ctx.session.ensureLoadedForHandlerCode(ctx.program, ctx.generated.ids, ctx.system.charset);
    ctx.session.ensureRouteLibraryLoaded(ctx.program, ctx.activeAttributes);
    input.libraryDeclaredLanguages = ctx.session.declaredLanguages;
#if defined(_WIN32)
    if (input.llvmMajorVersion == 0) {
        const auto clang = openeasy::desktop_paths::find_clang(tcRoot.empty() ? libInstallRoot : tcRoot, exeDir);
        if (clang.majorVersion > 0)
            input.llvmMajorVersion = clang.majorVersion;
    }
#endif

    auto x64Probe = ProbeX64LibraryMetadata(ctx.session, ctx.program, ctx.spec, exeDir, tcRoot, libInstallRoot);
    x64Probe.requireComplete(0, ctx.program, ctx.spec);
    try {
        EmitLlvmProgram(ctx.program, input, x64Probe.effectiveLibs, ctx.spec.isAar() || ctx.line.options.boundsCheck,
                        ctx.generated, ctx.spec, ctx.line.checkX64,
                        ctx.epkHandlerPackages.empty() ? nullptr : &ctx.epkHandlerPackages);
    } catch (...) {
        ctx.warningTracker.reportBackend(ctx.generated.warnings);
        throw;
    }
    ctx.warningTracker.reportBackend(ctx.generated.warnings);
    for (const auto slot : ctx.generated.usedLibraries)
        x64Probe.requireComplete(slot, ctx.program, ctx.spec);
}

}  // namespace compile_detail

void PreparePendingForAnalysis(program::ProgramModel &model, const eobjparse::sections::ProgramResource &resource,
                               text::Charset charset, const config::CommandLine &line,
                               const project::MergedProject *merged, const eobjparse::sections::SystemInfo *system,
                               program::SourceIndex *sources, const program::SourceMap *sourceMap) {
    using namespace compile_detail;
    const bool hasLayout = system && system->target == eobjparse::sections::CompileTarget::UniversalApp &&
        std::ranges::any_of(resource.forms, eobjparse::universal::is_form);
    const auto initialPending = InspectPendingSavedStatements(model, charset);
    if (!hasLayout && initialPending != PendingStatementState::HasCode) {
        if (initialPending == PendingStatementState::PureCommentsOnly)
            RestoreSavedStatements(model, resource, {}, charset, {}, {}, sources, sourceMap);
        return;
    }
    const auto dir = SupportLibraryDirectory(line);
    if (dir.empty()) throw std::runtime_error("待预编译代码需要支持库目录，请指定 --toolchain。");
    const fs::path tcRoot = line.toolchain.empty() ? fs::path{} : fs::absolute(text::Utf8ToWide(line.toolchain));
    LibrarySession session;
    // check / reach 对源码目录只读，不从工程旁边载入 DLL。
    session.allowProjectLibraries = false;
    session.load(model, text::Utf8ToWide(line.SourceOrigin()), dir, tcRoot);
    // check, reach and compile resolve events against the same FNE metadata.
    if (hasLayout) {
        if (auto entry = project::ResolveEntry(model, system, &resource, line.options.entryPreference)) {
            eobjparse::sections::ProgramResource layout;
            layout.forms = resource.forms;
            for (const auto &window : eobjparse::universal::windows(resource)) {
                for (auto id : {window.layoutId, window.styleId})
                    if (const auto *c = eobjparse::universal::text_constant(resource, id)) layout.constants.push_back(*c);
            }
            session.loadStatementLibraries();
            prepareUniversalEvents(model, layout, entry->id, charset, session.bindings.info, nullptr, sources);
        }
    }
    const auto pending = InspectPendingSavedStatements(model, charset);
    if (pending == PendingStatementState::None) return;
    if (pending == PendingStatementState::PureCommentsOnly) {
        RestoreSavedStatements(model, resource, {}, charset, {}, {}, sources, sourceMap);
        return;
    }
    const auto imports = ImportedHandlerNames(model, merged);
    const auto importedDecls = merged
        ? std::optional<ImportedDeclarationVisibility>(CollectImportedDeclarationVisibility(*merged))
        : std::nullopt;
    const config::TargetSpec spec = config::TargetSpec::FromCommandLine(line, system);
    session.restoreSavedStatements(model, resource, charset, imports, spec.toTargetAvailability(),
                                   sources, sourceMap, nullptr,
                                   importedDecls ? &*importedDecls : nullptr);
}

}  // namespace easyc::codegen
