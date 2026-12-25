#pragma once

#include "easyc/projection/input.hpp"
#include "easyc/command/preprocess.hpp"
#include <format>
#include "easyc/program/decode.hpp"
#include "easyc/program/variables.hpp"
#include <algorithm>
#include <cstring>
#include <map>

namespace easyc::codegen::llvm_ir {

// The native front end resolves saved references before typing the statements.
class SavedReferences {
    const projection::Input &input;
    std::map<u32, const std::string *> saved;
    const program::VariableIndex variables;

    template<class Rows> static const typename Rows::value_type *byId(const Rows &rows, u32 id) {
        const auto it = std::ranges::find(rows, id, &Rows::value_type::id);
        return it == rows.end() ? nullptr : &*it;
    }
    template<class Rows> static u32 byName(const Rows &rows, const std::string &name) {
        if (!name.empty())
            for (const auto &row : rows)
                if (!_stricmp(row.name.c_str(), name.c_str())) return row.id;
        return 0;
    }
    const std::string &savedName(u32 id) const {
        static const std::string empty;
        const auto it = saved.find(id);
        return it == saved.end() ? empty : *it->second;
    }
    const eobjparse::sections::Form *form(u32 id) const {
        return input.resource ? byId(input.resource->forms,id) : nullptr;
    }
    static u32 unitByName(const eobjparse::sections::Form &f, const std::string &name) {
        const auto unit = byName(f.units,name);
        return unit ? unit : byName(f.menus,name);
    }
    void reference(program::Argument &a, const program::Handler &caller, const program::Assembly &owner) const {
        const auto &model = *input.program;
        const auto kind = a.id & 0x0f000000u;
        const auto &name = savedName(a.id);
        u32 id = 0;
        if (kind == 0x02000000u) {
            if (!form(a.id) && input.resource) id = byName(input.resource->forms,name);
        } else if (kind == 0x06000000u) {
            if (const auto *f = form(owner.owner)) {
                if (!(a.id & 0xf0000000u) && !f->units.empty()) id = f->units.front().id;
                else if (!byId(f->units,a.id) && !byId(f->menus,a.id))
                    id = unitByName(*f,name);
            }
        } else if (kind == 0x05000000u && !name.empty() &&
                   !byId(caller.localVariables,a.id) && !byId(caller.argumentVariables,a.id) &&
                   !byId(owner.variableList,a.id) && !byId(model.globals,a.id)) {
            id = byName(caller.localVariables,name);
            if (!id) id = byName(caller.argumentVariables,name);
            if (!id) id = byName(owner.variableList,name);
            if (!id) id = byName(model.globals,name);
        }
        if (id) a.id = id;
        // A qualified window assembly variable uses the same global storage as an unqualified reference.
        if (a.accessors.empty() || a.accessors.front().kind != program::Argument::Kind::Member) return;
        const auto *f = form(a.id);
        if (!f) return;
        auto &member = a.accessors.front();
        if ((member.id & 0xff000000u) == 0x15000000u) {
            const auto *assembly = model.FindAssembly(f->record.assemblyId);
            if (!assembly) return;
            const auto *field = byId(assembly->variableList,member.id);
            const auto fieldId = field ? field->id : byName(assembly->variableList,savedName(member.id));
            if (fieldId) {
                a.id = fieldId;
                a.accessors.erase(a.accessors.begin());
            }
        } else if ((member.id & 0x0f000000u) == 0x06000000u && !byId(f->units,member.id) && !byId(f->menus,member.id)) {
            if (const auto child = unitByName(*f,savedName(member.id))) member.id = child;
        }
    }
    static bool ownerIsClass(const program::Handler &method) {
        return edk::ids::AssemblyKindOf(method.assembly) == edk::ids::AssemblyKind::Class;
    }
    void call(u16 library, u32 &command, program::Argument *receiver,
              const program::Handler &caller, u16 flags) const {
        if (library != 0xfffe) return;
        const auto &model = *input.program;
        const auto *target = model.FindHandler(command);
        const auto *f = receiver && receiver->kind == program::Argument::Kind::Variable &&
                        receiver->accessors.empty() ? form(receiver->id) : nullptr;
        const auto *variable = receiver && receiver->kind == program::Argument::Kind::Variable &&
                               receiver->accessors.empty() ? variables.Find(receiver->id) : nullptr;
        const auto *object = variable && variable->id == receiver->id ? model.FindAssembly(variable->type) : nullptr;
        if (!receiver || f || (object && object->IsClass())) {
            const auto &name = target ? target->name : savedName(command);
            const auto *scope = object ? object : model.FindAssembly(f ? f->record.assemblyId : caller.assembly);
            const bool allowTargetRebind =
                !target ||
                (object && object->IsClass()) ||
                f != nullptr ||
                (!receiver && ownerIsClass(caller) && ownerIsClass(*target) && !(flags & 0x10));
            if (allowTargetRebind && !name.empty() && (!target || target->assembly != (scope ? scope->id : 0)) &&
                !(target && (flags & 0x10) && ownerIsClass(caller) && model.FindAssembly(target->assembly))) {
                const program::Handler *matched = nullptr;
                for (size_t depth = 0; scope && depth <= model.assemblies.size(); ++depth) {
                    for (const auto &h : model.handlers)
                        if (h.assembly == scope->id && !_stricmp(h.name.c_str(),name.c_str())) { matched = &h; break; }
                    if (matched || !scope->IsClass()) break;
                    scope = model.FindAssembly(scope->baseClass);
                }
                // Only fall back to a global non-class name lookup when `command` is dangling (`!target`).
                // Never overwrite an already-valid qualified handler ID (e.g. ModB::Foo) with an unrelated same-name handler.
                if (!matched && !target)
                    for (const auto &h : model.handlers)
                        if (edk::ids::AssemblyKindOf(h.assembly) != edk::ids::AssemblyKind::Class && !_stricmp(h.name.c_str(),name.c_str())) { matched = &h; break; }
                if (matched) { target = matched; command = target->id; }
            }
        }
        // Window methods have no instance argument. The form only selects the assembly.
        if (f && target && target->assembly == f->record.assemblyId)
            receiver->kind = program::Argument::Kind::None;
    }
    void argument(program::Argument &a, const program::Handler &caller, const program::Assembly &owner) const {
        for (auto &item : a.receiver) argument(item,caller,owner);
        for (auto &item : a.args) argument(item,caller,owner);
        for (auto &item : a.accessors) argument(item,caller,owner);
        if (a.kind == program::Argument::Kind::Variable) reference(a,caller,owner);
        if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) && input.resource &&
            !byId(input.resource->constants,a.id))
            if (auto replacement = byName(input.resource->constants,savedName(a.id))) a.id = replacement;
        if (a.kind == program::Argument::Kind::Call) {
            call(a.library,a.command,a.receiver.empty() ? nullptr : &a.receiver.front(),caller,a.callFlags);
            if (!a.receiver.empty() && a.receiver.front().kind == program::Argument::Kind::None) a.receiver.clear();
        }
    }

public:
    explicit SavedReferences(const projection::Input &in) : input(in), variables(program::BuildVariableIndex(*in.program)) {
        if (input.savedNames)
            for (const auto &row : input.savedNames->savedNames)
                saved.try_emplace(row.id,&row.name);
    }
    void check(const program::Handler &method, const program::Assembly &owner,
               text::Charset charset, bool dynamic, std::vector<std::string> &diagnostics,
               const program::SourceIndex *sourceIndex = nullptr) const {
        using namespace program;
        using command::ReservedCode;
        using eobjparse::program::Token;
        using eobjparse::program::TokenByte;
        auto rows = DecodeHandlerForEmission(method,charset,input.program ? input.program->FindHandlerIdMap(method.id) : nullptr);
        if (!rows) return;
        resolve(*rows,method,owner);
        const auto &model = *input.program;
        for (const auto &row : *rows) {
            auto error = [&](u32 code, std::string message) {
                diagnostics.push_back(std::format("错误({}): {} {}", code, message,
                    program::FormatStatementLocation(method.id, row.offset, sourceIndex, input.sourceMap)));
            };
            auto checkCall = [&](u16 library, u32 id, std::optional<u16> reserved, const auto &args) {
                if (library == 0xfffe && id && !model.FindHandler(id)) {
                    error(10002,"指定子程序或类方法名称“" + savedName(id) + "”未找到。");
                } else if (dynamic && library == 0xfffd) {
                    if (const auto *dll = byId(model.dllCommands,id); dll && dll->library.size() >= 4) {
                        const auto *suffix = dll->library.c_str() + dll->library.size() - 4;
                        if (!_stricmp(suffix,".lib") || !_stricmp(suffix,".obj"))
                            error(10144,"静态DLL命令“" + dll->name + "”的所处库文件名“" + dll->library +
                                        "”为lib或obj,不能动态编译。");
                    }
                }
                const auto *keyword = command::CompilerKeyword(library,id,reserved);
                if (!keyword) return;
                const auto code = static_cast<ReservedCode>(keyword->reserved);
                if (code != ReservedCode::Subtract && code != ReservedCode::Multiply && code != ReservedCode::Divide)
                    return;
                for (const auto &arg : args)
                    if (arg.kind == Argument::Kind::Text ||
                        (arg.kind == Argument::Kind::Variable && arg.accessors.empty() &&
                         variables.Find(arg.id) && variables.Find(arg.id)->type == 0x80000004u))
                        error(10044,"不能将“文本型”数据转换到“双精度小数型”数据。");
            };
            const auto visit = [&](auto &&self, const Argument &arg) -> void {
                if (arg.token == TokenByte(Token::ProjectConstant) &&
                    input.resource && !byId(input.resource->constants,arg.id))
                    error(10010,"指定的常量或资源名称“" + savedName(arg.id) + "”未找到。");
                if (arg.token == TokenByte(Token::SubprogramAddress) && !model.FindHandler(arg.id))
                    error(10002,"指定子程序或类方法名称“" + savedName(arg.id) + "”未找到。");
                if (arg.kind == Argument::Kind::Call)
                    checkCall(arg.library,arg.command,arg.sdkReserved,arg.args);
                for (const auto &child : arg.args) self(self,child);
                for (const auto &child : arg.receiver) self(self,child);
                for (const auto &child : arg.accessors) self(self,child);
            };
            if (row.hasCall) checkCall(row.library,row.command,row.sdkReserved,row.arguments);
            visit(visit,row.receiver);
            for (const auto &arg : row.arguments) visit(visit,arg);
        }
    }
    void resolve(std::vector<program::Statement> &rows, const program::Handler &caller, const program::Assembly &owner) const {
        for (auto &row : rows) {
            argument(row.receiver,caller,owner);
            for (auto &arg : row.arguments) argument(arg,caller,owner);
            if (row.hasCall)
                call(row.library,row.command,row.receiver.kind == program::Argument::Kind::None ? nullptr : &row.receiver,caller,row.flags);
        }
    }
};

} // namespace easyc::codegen::llvm_ir
