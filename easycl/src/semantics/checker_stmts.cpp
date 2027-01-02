#include "checker_internal.hpp"
#include "checker_stmts_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "eobjparse/universal_controls.hpp"

namespace easyc::semantics::detail {

namespace {

std::optional<bool> HasDefiniteReturn(std::span<const Statement> statements,
                                      std::span<const u8> stream) {
    // 易语言为交由模块实现的声明保存一条固定的占位注释。
    if (statements.size() == 1) {
        const auto& row = statements.front();
        if (row.tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement) && row.library == 0xFFFFu &&
            row.command == 0 && std::string_view(row.secondText.c_str()) ==
                "** 本子程序功能由系统自动转交对应模块实现，可以删除但不能修改。")
            return std::nullopt;
    }
    struct Region {
        eobjparse::program::Token kind{};
        bool returns = false;
        bool precedingBranchesReturn = true;
        bool hasBranch = false;
    };
    std::vector<Region> regions(1);
    std::size_t tryDepth = 0;
    for (const auto& statement : statements) {
        const auto tag = static_cast<eobjparse::program::Token>(statement.tag);
        if (statement.hasCall && (statement.flags & 0x40u))
            return std::nullopt; // 归档保存文本尚未投影成已解析调用。
        const auto kind = eobjparse::program::ClassOfToken(statement.tag);
        if (kind != eobjparse::program::TokenClass::Statement && kind != eobjparse::program::TokenClass::Separator)
            return std::nullopt; // 按行回退时可能只保留了未能还原的表达式片段。
        if ((tag == eobjparse::program::Token::CaseStatement || tag == eobjparse::program::Token::DefaultSeparator) &&
            statement.offset > 0 && statement.offset <= stream.size() &&
            stream[statement.offset - 1] == static_cast<u8>(eobjparse::program::Token::SwitchBegin))
            regions.push_back({eobjparse::program::Token::SwitchBegin});
        switch (tag) {
            case eobjparse::program::Token::CallStatement: {
                const auto* command = command::CompilerKeyword(statement);
                if (!command) break;
                const auto code = static_cast<command::ReservedCode>(command->reserved);
                if (code == command::ReservedCode::TryBegin) ++tryDepth;
                if (code == command::ReservedCode::TryEnd && tryDepth) --tryDepth;
                // A locally caught error may resume execution after the try.
                if (code == command::ReservedCode::Return || (code == command::ReservedCode::ReturnError && !tryDepth))
                    regions.back().returns = true;
                break;
            }
            case eobjparse::program::Token::IfStatement: case eobjparse::program::Token::IfTrueStatement:
            case eobjparse::program::Token::SwitchBegin: case eobjparse::program::Token::LoopBegin:
                regions.push_back({tag});
                break;
            case eobjparse::program::Token::ElseSeparator:
                if (regions.back().kind != eobjparse::program::Token::IfStatement || regions.back().hasBranch)
                    return std::nullopt;
                regions.back().precedingBranchesReturn = regions.back().returns;
                regions.back().returns = false;
                regions.back().hasBranch = true;
                break;
            case eobjparse::program::Token::CaseBranchEnd: case eobjparse::program::Token::DefaultBranchEnd:
                if (regions.back().kind != eobjparse::program::Token::SwitchBegin)
                    return std::nullopt;
                regions.back().precedingBranchesReturn &= regions.back().returns;
                regions.back().returns = false;
                regions.back().hasBranch = true;
                break;
            case eobjparse::program::Token::IfEnd: case eobjparse::program::Token::IfTrueEnd: case eobjparse::program::Token::SwitchEnd: case eobjparse::program::Token::LoopTail: {
                if (regions.size() < 2)
                    return std::nullopt;
                const auto region = regions.back();
                const auto opener = tag == eobjparse::program::Token::IfEnd ? eobjparse::program::Token::IfStatement :
                    tag == eobjparse::program::Token::IfTrueEnd ? eobjparse::program::Token::IfTrueStatement :
                    tag == eobjparse::program::Token::SwitchEnd ? eobjparse::program::Token::SwitchBegin : eobjparse::program::Token::LoopBegin;
                if (region.kind != opener)
                    return std::nullopt;
                regions.pop_back();
                if (tag == eobjparse::program::Token::IfEnd && region.hasBranch)
                    regions.back().returns |= region.precedingBranchesReturn && region.returns;
                else if (tag == eobjparse::program::Token::SwitchEnd && region.hasBranch)
                    regions.back().returns |= region.precedingBranchesReturn;
                break;
            }
            default:
                break;
        }
    }
    if (regions.size() != 1)
        return std::nullopt;
    return regions.front().returns;
}

std::optional<command::ReservedCode> LoopControl(const auto& call) {
    using command::ReservedCode;
    if (const auto* info = command::CompilerKeyword(call)) {
        const auto reserved = static_cast<ReservedCode>(info->reserved);
        if (reserved == ReservedCode::Continue || reserved == ReservedCode::Break)
            return reserved;
    }
    return std::nullopt;
}

std::optional<command::ReservedCode> FindLoopControl(const Argument& argument) {
    if (argument.kind == Argument::Kind::Call) {
        if (auto control = LoopControl(argument))
            return control;
    }
    for (const auto* children : {&argument.receiver, &argument.args, &argument.accessors}) {
        for (const auto& child : *children) {
            if (auto control = FindLoopControl(child))
                return control;
        }
    }
    return std::nullopt;
}

}  // namespace

void CheckStatements(const ProgramModel& model, const Handler& handler, const Scope& scope,
                     const eobjparse::sections::ProgramResource* resource,
                     const eobjparse::sections::ModuleRecords* modules,
                     const project::ModuleLoadResult* loadedModules,
                     const std::string& assemblyName, text::Charset charset,
                     CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                     const DllRecordParameters& dllRecords, bool emitsCode, bool eventHandler, bool checkReturns,
                     std::vector<PendingCallbackDiagnostic>& callbackDiagnostics,
                     const LibraryNameLookup& findLibraryName, const CompileEvalContext& foldContext,
                     const program::SourceIndex* sourceIndex,
                     bool checkDeadLoop) {
    const std::string handlerWhere =
        "程序集 " + Quote(assemblyName) + " › 子程序 " +
        (handler.name.empty() ? HexId(handler.id) : Quote(handler.name));

    // 先整体顺序解码（跨行语句也完整）；失败说明有坏语句，再按行回退，
    // 让一行坏不影响其它行（现代编译器的"继续扫描"）。
    const auto firstDiagnostic = result.diagnostics.size();
    const auto* handlerIdMap = model.FindHandlerIdMap(handler.id);
    std::vector<Statement> decodedStatements;
    if (auto sequential = easyc::program::DecodeHandlerStatements(handler, charset, handlerIdMap)) {
        decodedStatements = std::move(*sequential);
    } else {
        const auto byLine = easyc::program::DecodeHandlerStatementsByLine(handler, charset, handlerIdMap);
        decodedStatements = byLine.statements;
        for (const auto& failure : byLine.failures)
            result.diagnostics.push_back(Error("D0001", handlerWhere, failure.message));
    }

    program::RemoveCommentedStatements(decodedStatements, handler.code.statements);
    command::BindCompilerKeywords(decodedStatements, findLibraryCommand);
    const bool missingReturn = checkReturns && emitsCode && !eventHandler &&
        handler.resultType && !handlerIdMap &&
        !(modules && eobjparse::sections::ModuleCoversId(*modules, handler.id)) &&
        HasDefiniteReturn(decodedStatements, handler.code.statements) == false;
    ImplicitWindowContext implicitWindow;
    const bool isUniversalApp = foldContext.input && foldContext.input->systemInfo &&
        foldContext.input->systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp;
    if (resource && !isUniversalApp) {
        const auto* asmOwner = model.FindAssembly(handler.assembly);
        for (const auto& form : resource->forms) {
            if (form.record.assemblyId == handler.assembly ||
                (asmOwner && asmOwner->IsWindow() && asmOwner->owner == form.id)) {
                if (eobjparse::universal::is_form(form))
                    break;
                implicitWindow.formId = form.id;
                implicitWindow.formName = form.name;
                if (!form.units.empty()) {
                    implicitWindow.rootUnitId = form.units.front().id;
                    implicitWindow.windowType = form.units.front().dataType
                        ? form.units.front().dataType
                        : 0x00010001u;
                } else {
                    implicitWindow.windowType = 0x00010001u;
                }
                break;
            }
        }
    }
    struct LoopRegion {
        bool alwaysRepeats = false;
        bool hasExit = false;
        std::size_t firstDiagnostic = 0;
        std::string where;
    };
    const auto isTrueCondition = [](const Statement& row, command::ReservedCode expected) {
        const auto* info = row.hasCall ? command::CompilerKeyword(row) : nullptr;
        return info && info->reserved == static_cast<u16>(expected) &&
            row.arguments.size() == 1 && row.arguments.front().kind == Argument::Kind::Boolean &&
            row.arguments.front().number != 0;
    };
    const bool hasBranches = std::ranges::any_of(decodedStatements, [](const Statement& row) {
        const auto tag = static_cast<eobjparse::program::Token>(row.tag);
        return tag == eobjparse::program::Token::IfStatement || tag == eobjparse::program::Token::IfTrueStatement || tag == eobjparse::program::Token::CaseStatement;
    });
    const auto inactiveCalls = hasBranches ? InactiveConditionalCalls(handler, charset, foldContext)
                                           : std::vector<u32>{};
    std::vector<LoopRegion> loops;
    std::vector<bool> loopMasked;
    const auto* sourceMap = foldContext.input ? foldContext.input->sourceMap : nullptr;
    for (std::size_t index = 0; index < decodedStatements.size(); ++index) {
        Statement& statement = decodedStatements[index];
        const bool withinLoop = !loops.empty();
        ++result.statements;
        const auto diagStart = result.diagnostics.size();
        const auto* stmtLoc = program::ResolveStatementLocation(
            handler.id, statement.offset, sourceIndex, sourceMap);
        const std::string where = stmtLoc
            ? (handlerWhere + " " + stmtLoc->format())
            : (handlerWhere + " 第 " + std::to_string(index + 1) + " 条语句");
        struct StatementDiagnosticTagger {
            CheckResult& res;
            std::size_t start;
            u32 handlerId;
            u32 offset;
            ~StatementDiagnosticTagger() {
                for (std::size_t i = start; i < res.diagnostics.size(); ++i) {
                    auto& d = res.diagnostics[i];
                    if (d.targetKind == DiagnosticTargetKind::None) {
                        d.targetKind = DiagnosticTargetKind::Statement;
                        d.handlerId = handlerId;
                        d.statementOffset = offset;
                    }
                }
            }
        } tagger{result, diagStart, handler.id, statement.offset};
        if (statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopBegin)) {
            const bool maskedLoop = (statement.flags & 0x20u) != 0u;
            loopMasked.push_back(maskedLoop);
            if (!maskedLoop)
                loops.push_back({isTrueCondition(statement, command::ReservedCode::While),
                                 false, result.diagnostics.size(), where});
        } else if (statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopTail)) {
            const bool parentMasked = !loopMasked.empty() && loopMasked.back();
            if (!loopMasked.empty()) loopMasked.pop_back();
            if (parentMasked)
                continue;
            if (withinLoop) {
                const auto& loop = loops.back();
                const bool tailMasked = (statement.flags & 0x20u) != 0u;
                if (checkDeadLoop && emitsCode && !loop.hasExit &&
                    (loop.alwaysRepeats || (!tailMasked && isTrueCondition(statement, command::ReservedCode::DoWhileTail))) &&
                    std::ranges::none_of(std::span(result.diagnostics).subspan(loop.firstDiagnostic),
                        [](const Diagnostic& diagnostic) { return diagnostic.severity == Severity::Error; }))
                    result.diagnostics.push_back(Error("10064", loop.alwaysRepeats ? loop.where : where,
                        "发现死循环代码。"));
                loops.pop_back();
            }
        }
        // 原版 flag 0x20 既是屏蔽又影响块体执行，一位两用只能照抄；这里跳过被屏蔽控制头/尾的条件实参检查。
        if ((statement.flags & 0x20u) != 0u)
            continue;
        // 仅 flags & 0x40 行重解析保存文本（e.exe sub_430960）。
        if (statement.hasCall && (statement.flags & 0x40u) &&
            CheckSavedStatementText(statement, scope, model, resource, charset,
                                    findLibraryName, findLibraryCommand, where, result)) {
            continue;
        }
        if (std::ranges::binary_search(inactiveCalls, statement.offset)) {
            // Even a skipped assignment must resolve names in the original operands.
            CheckArguments(statement.arguments, scope, resource, model, modules, loadedModules, where, result,
                           findLibraryCommand, implicitWindow, foldContext.input, 0, dllRecords, nullptr, false,
                           handler.id, statement.offset);
            if (statement.receiver.kind != Argument::Kind::None)
                CheckArgument(statement.receiver, scope, resource, model, modules, loadedModules, where, true,
                              result, findLibraryCommand, implicitWindow, foldContext.input, dllRecords, nullptr, false,
                              false, handler.id, statement.offset);
            continue;
        }
        if (statement.hasCall && statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement)) {
            const auto* command = command::CompilerKeyword(statement);
            if (command && !loops.empty()) {
                const auto code = static_cast<command::ReservedCode>(command->reserved);
                if (code == command::ReservedCode::Break)
                    loops.back().hasExit = true;
                else if (code == command::ReservedCode::Return ||
                         code == command::ReservedCode::End ||
                         code == command::ReservedCode::ReturnError)
                    for (auto& loop : loops)
                        loop.hasExit = true;
            }
            if (command && command->reserved >= 0x10 && command->reserved <= 0x1D) {
                result.diagnostics.push_back(Error("10126", where, "指定命令“" +
                    std::string(command->name) + "”不能直接在语句首部使用。"));
                continue;
            }
        }
        if (emitsCode && statement.hasCall && !withinLoop) {
            auto control = LoopControl(statement);
            if (!control)
                control = FindLoopControl(statement.receiver);
            for (const auto& argument : statement.arguments) {
                if (control)
                    break;
                control = FindLoopControl(argument);
            }
            if (control) {
                result.diagnostics.push_back(*control == command::ReservedCode::Continue
                    ? Error("10067", where, "“到循环尾”语句只能在循环中使用。")
                    : Error("10068", where, "“跳出循环”语句只能在循环中使用。"));
                continue;
            }
        }
        ExpandCompileTimeExpressions(statement, foldContext, [&](const Argument& call) {
            CheckCallOperands(model, call.library, call.command, call.sdkReserved, call.args, where, result,
                              findLibraryCommand, scope, nullptr, implicitWindow, dllRecords, modules,
                              handler.id, statement.offset);
        });
        if (emitsCode && statement.hasCall && statement.library == 0xFFFEu &&
            statement.receiver.kind == Argument::Kind::None) {
            if (auto diagnostic = CheckProcedureArguments(model, statement.command, statement.arguments, scope, where,
                                                          findLibraryCommand, result, handler.id, statement.offset)) {
                result.diagnostics.push_back(std::move(*diagnostic));
                continue;
            }
        }
        if (statement.hasCall)
            CheckCallOperands(model, statement.library, statement.command, statement.sdkReserved, statement.arguments, where, result,
                              findLibraryCommand, scope,
                              statement.receiver.kind == Argument::Kind::None ? nullptr : &statement.receiver,
                              implicitWindow, dllRecords, modules, handler.id, statement.offset);
        if (statement.receiver.kind == Argument::Kind::Variable) {
            const Symbol* recvSym = scope.FindById(statement.receiver.id);
            if (!recvSym || recvSym->id != statement.receiver.id)
                CheckImplicitWindowProperty(statement.receiver, implicitWindow, foldContext.input, where, result,
                                            handler.id, statement.offset);
        }
        const bool assignment =
            statement.hasCall && (command::IsCompilerKeyword(statement, command::ReservedCode::Assign) ||
                command::IsCompilerKeyword(statement, command::ReservedCode::AssignChain));
        // 赋值左侧只写不读：不校验它的声明类型（原版允许未解析类型的写入）。
        const bool bindsEvent = statement.receiver.kind != Argument::Kind::None &&
            IsMemberEventBinding(findLibraryCommand, statement.library, statement.command, statement.arguments);
        CheckArguments(statement.arguments, scope, resource, model, modules, loadedModules, where,
                       result, findLibraryCommand, implicitWindow, foldContext.input, assignment ? 1 : 0, dllRecords,
                       emitsCode && !bindsEvent ? &callbackDiagnostics : nullptr, true,
                       handler.id, statement.offset);

        if (!statement.hasCall)
            continue;
        const auto* info = command::CompilerKeyword(statement);
        if (!info)
            continue;

        if (!info->allowAppendArgs && statement.arguments.size() > info->argCount)
            result.diagnostics.push_back(
                Error("D1004", where,
                      "命令 " + std::string(info->name) + " 参数过多（" +
                          std::to_string(statement.arguments.size()) + " > " +
                          std::to_string(info->argCount) + "）"));

        using command::ReservedCode;
        const auto reserved = static_cast<ReservedCode>(info->reserved);
        if (emitsCode && !eventHandler && !missingReturn && reserved == ReservedCode::Return && statement.arguments.size() <= 1) {
            const auto* value = statement.arguments.empty() ? nullptr : &statement.arguments.front();
            if (auto diagnostic = CheckProcedureScalar(value, handler.resultType, scope, model, where, findLibraryCommand))
                result.diagnostics.push_back(std::move(*diagnostic));
            else if (value && handler.resultType)
                CheckIntegerLiteralOverflow(*value, handler.resultType, where, result, handler.id, statement.offset);
        }
        const bool conditionCommand = reserved == ReservedCode::If ||
                                      reserved == ReservedCode::IfTrue ||
                                      reserved == ReservedCode::While ||
                                      reserved == ReservedCode::DoWhileTail;
        if (conditionCommand && !statement.arguments.empty()) {
            const u32 condition = TypeOf(statement.arguments[0], scope, model);
            // 原版对条件做 CastBool/Coerce（编译器会把任意表达式转成逻辑；非零 = 真），
            // 所以条件类型不匹配不是编译错误。这里保留一条警告提示，便于发现可疑写法。
            if (condition != 0 && easyc::program::IsBuiltinType(condition) &&
                condition != kBoolType && condition != kAllType)
                result.diagnostics.push_back(
                    Warning("D1005", where,
                          std::string(info->name) + " 的条件不是逻辑型（原版会按逻辑转换处理，非零为真），实际是 " +
                              std::string(easyc::program::BuiltinTypeName(condition))));
        }

        if (reserved == ReservedCode::Assign && statement.arguments.size() >= 1) {
            const Argument& left = statement.arguments[0];
            if (emitsCode && statement.arguments.size() == 2)
                CheckDirectAssignment(left, statement.arguments[1], scope, model, where, result,
                                      handler.id, statement.offset);
            if (left.kind != Argument::Kind::Variable &&
                left.kind != Argument::Kind::Member && left.kind != Argument::Kind::Index &&
                left.kind != Argument::Kind::Call)
                result.diagnostics.push_back(
                    Error("D1006", where, "赋值左侧必须是变量或可写引用"));
        } else if (emitsCode && reserved == ReservedCode::AssignChain && statement.arguments.size() >= 2) {
            const Argument& value = statement.arguments[0];
            for (std::size_t i = 1; i < statement.arguments.size(); ++i)
                CheckDirectAssignment(statement.arguments[i], value, scope, model, where, result,
                                      handler.id, statement.offset);
        }
    }
    if (missingReturn && std::ranges::none_of(std::span(result.diagnostics).subspan(firstDiagnostic),
            [](const Diagnostic& diagnostic) { return diagnostic.severity == Severity::Error; })) {
        const auto name = std::string(handler.name.c_str());
        result.diagnostics.push_back(Error("10022", handlerWhere, "子程序“" + name +
            "”具有返回值定义，但实际上却没有返回数据或者并不是所有程序分支都返回了数据。"));
    }
}

}  // namespace easyc::semantics::detail
