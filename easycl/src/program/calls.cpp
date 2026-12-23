#include "easyc/program/calls.hpp"

#include "easyc/program/decode.hpp"
#include "easyc/program/statement.hpp"

namespace easyc::program {

u32 ReceiverType(const VariableIndex& variables, const Argument& receiver) {
    if (receiver.kind == Argument::Kind::None)
        return 0;
    if (receiver.kind != Argument::Kind::Variable)
        return 0;  // 调用结果当接收者：静态类型未知（不乱猜）
    const VariableInfo* info = variables.Find(receiver.id);
    return info ? info->type : 0;
}

static void CollectVariableReferences(const Argument& argument, u32 handler, CallGraph& graph) {
    if (argument.kind == Argument::Kind::Variable)
        graph.variableReferences.emplace_back(handler, argument.id);
    for (const auto* list : {&argument.args, &argument.accessors, &argument.receiver})
        for (const auto& child : *list)
            CollectVariableReferences(child, handler, graph);
}

CallGraph BuildCallGraph(const ProgramModel& model, text::Charset charset,
                         const VariableIndex& variables) {
    CallGraph graph;
    for (const auto& handler : model.handlers) {
        std::vector<Statement> statements;
        if (auto emission = DecodeHandlerForEmission(handler, charset, model.FindHandlerIdMap(handler.id))) {
            statements = std::move(*emission);
        } else {
            auto decoded = DecodeHandlerStatements(handler, charset, model.FindHandlerIdMap(handler.id));
            if (!decoded) {
                graph.failures.push_back(CallFailure{handler.id, decoded.error()});
                continue;
            }
            easyc::program::RemoveCommentedStatements(*decoded, handler.code.statements);
            statements = std::move(*decoded);
        }
        std::vector<bool> maskedLoops;
        for (const auto& statement : statements) {
            const auto tag = static_cast<eobjparse::program::Token>(statement.tag);
            if (tag == eobjparse::program::Token::LoopBegin) {
                maskedLoops.push_back((statement.flags & 0x20u) != 0u);
            } else if (tag == eobjparse::program::Token::LoopTail) {
                const bool parentMasked = !maskedLoops.empty() && maskedLoops.back();
                if (!maskedLoops.empty()) maskedLoops.pop_back();
                if (parentMasked) continue;
            }
            if ((statement.flags & 0x20u) != 0u)
                continue;
            if (statement.hasCall && statement.library != 0xFFFF) {
                CallSite site;
                site.caller = handler.id;
                site.offset = statement.offset;
                site.kind = CallKind::Statement;
                site.library = statement.library;
                site.command = statement.command;
                site.receiverType = ReceiverType(variables, statement.receiver);
                site.hasReceiver = statement.receiver.kind != Argument::Kind::None;
                graph.sites.push_back(site);
            }
            const auto addNested = [&](const Argument& argument) {
                CollectVariableReferences(argument, handler.id, graph);
                ForEachExpressionCall(argument, [&](const Argument& call) {
                    CallSite site;
                    site.caller = handler.id;
                    site.offset = statement.offset;
                    site.kind = CallKind::Nested;
                    site.library = call.library;
                    site.command = call.command;
                    site.receiverType = call.receiver.empty()
                                            ? 0
                                            : ReceiverType(variables, call.receiver[0]);
                    site.hasReceiver = !call.receiver.empty();
                    graph.sites.push_back(site);
                });
                ForEachSubprogramPointer(argument, [&](const Argument& pointer) {
                    AddressSite site;
                    site.owner = handler.id;
                    site.offset = statement.offset;
                    site.handlerId = pointer.id;
                    graph.addressTaken.push_back(site);
                });
            };
            for (const auto& argument : statement.arguments)
                addNested(argument);
            if (statement.receiver.kind != Argument::Kind::None)
                addNested(statement.receiver);
        }
    }
    return graph;
}

}  // namespace easyc::program
