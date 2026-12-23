#include "easyc/project/compile_conditions.hpp"

#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <unordered_set>

#include "easyc/config/command_line.hpp"
#include "easyc/config/target_spec.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/universal_controls.hpp"
#include "edk/ids.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/util/reader.hpp"
#include "eobjparse/sections/conditional_flow.hpp"
#include "eobjparse/text.hpp"

namespace easyc::project {

// 在符号重定位、恢复待编译语句之前筛选。普通语句及其块标记按原字节区间保留。
static std::expected<void, std::string> FilterConditionalRows(
    program::HandlerCode& code, const eobjparse::sections::CompileConditions& cc,
    eobjparse::text::Charset charset, program::SourceOffsets* source,
    u32 handlerId = 0, const program::SourceMap* sourceMap = nullptr) {
    using namespace eobjparse::program;
    const edk::bytes::view bytes(code.statements);
    if (bytes.empty()) return {};
    eobjparse::sections::ConditionalFlow flow;
    program::HandlerCode selected;
    program::SourceOffsets::Runs runs;
    size_t begin = 0;
    const auto keepRange = [&](size_t end) {
        if (begin == end) return;
        if (source) runs.emplace(static_cast<u32>(selected.statements.size()), static_cast<u32>(begin));
        selected.statements.append(bytes.data() + begin, end - begin);
    };
    auto visit = [&](size_t at) -> std::expected<void, std::string> {
        if (at >= bytes.size() || bytes.size() - at < kCallFixedHeaderBytes ||
            bytes[at] != TokenByte(Token::CallStatement) ||
            ReadU16At(bytes, at + kCallLibraryOffset) != CallLibrary::kPendingText ||
            (ReadU16At(bytes, at + kCallFlagsOffset) & 0x60u) != 0x40u) return {};
        const size_t len = ReadU32At(bytes, at + kCallFirstTextLenOffset);
        const size_t pos = at + kCallFirstTextDataOffset;
        if (!len || len > bytes.size() - pos || bytes[pos] != '.') return {};
        std::string_view raw(reinterpret_cast<const char*>(bytes.data() + pos), len);
        if (raw.ends_with('\0')) raw.remove_suffix(1);
        const bool keep = flow.active();
        const auto marker = flow.consume(eobjparse::text::DecodeToUtf8(raw, charset), cc);
        if (!marker) {
            const auto* loc = program::ResolveHandlerStatementLocation(
                handlerId, static_cast<u32>(at), source, sourceMap);
            const std::string where = loc ? loc->format() : ("字节偏移 " + std::to_string(at));
            return std::unexpected(marker.error() + "（" + where + "）");
        }
        if (!*marker) return {};
        const auto size = program::EncodedRecordSize(bytes, at);
        if (!size || size > bytes.size() - at || at < begin) return std::unexpected("条件判断语句索引损坏");
        if (keep) keepRange(at);
        begin = at + size;
        return {};
    };
    if (!code.offsets.empty()) {
        for (auto at : code.offsets) if (auto r = visit(at); !r) return r;
    } else {
        // 部分模块没有行表。跳过带长度的整段注释。
        for (size_t at = 0; at < bytes.size();) {
            if (auto r = visit(at); !r) return r;
            const auto n = program::EncodedRecordSize(bytes, at);
            if (!n || n > bytes.size() - at) return std::unexpected("语句流损坏");
            size_t next = at + n;
            if (bytes[at] == TokenByte(Token::CallStatement) &&
                (ReadU16At(bytes, at + kCallFlagsOffset) & 8u) &&
                ReadU16At(bytes, at + kCallLibraryOffset) == CallLibrary::kPendingText) {
                const auto tail = ReadU32At(bytes, at + kCallCommandOffset);
                if (tail > bytes.size() - next) return std::unexpected("注释块长度无效");
                next += tail;
            }
            at = next;
        }
    }
    if (!flow.empty()) return std::unexpected("缺少 .条件判断结束");
    if (!begin) return {};
    keepRange(bytes.size());
    if (!program::ReindexHandlerCode(selected)) return std::unexpected("条件判断筛选后流程块不匹配");
    if (source) source->passes.push_back(std::move(runs));
    code = std::move(selected);
    return {};
}

eobjparse::sections::MacroTarget TargetMacros(
    const config::CommandLine& line, const eobjparse::sections::SystemInfo* system) {
    return config::TargetSpec::FromCommandLine(line, system).toMacroTarget();
}

std::expected<void, std::string> FilterConditionalMethods(
    program::ProgramModel& model, eobjparse::sections::ProgramResource& resource,
    eobjparse::sections::PackageInfo& packages, eobjparse::sections::LostProgram& saved,
    const eobjparse::sections::CompileConditions& conditions,
    eobjparse::sections::ExtendedAttributes* attributes, eobjparse::text::Charset charset, bool universal,
    program::SourceIndex* sources, const eobjparse::sections::ModuleRecords* moduleRecords,
    const program::SourceMap* sourceMap) {
    using namespace eobjparse::sections;
    const auto isModuleStub = [&](u32 id) -> bool {
        if (!moduleRecords || !id) return false;
        const u32 cat = (id >> 24) & 0x0Fu;
        const u32 low = id & edk::ids::kLow24Mask;
        for (const auto& mod : moduleRecords->modules) {
            for (const auto& range : mod.ranges) {
                if (((range.id >> 24) & 0x0Fu) != cat) continue;
                const u32 start = range.id & edk::ids::kLow24Mask;
                if (low >= start && low - start < range.count) return true;
            }
        }
        return false;
    };
    std::unordered_set<u32> disabled, conditional;
    // 传统设计在非 Windows 构建副本中隐式受 Windows 条件约束。
    // 全平台工程保留原始设计供窗口类型检查，不能静默丢弃错误的 Win32 设计。
    if (!universal && conditions.target && !conditions.target->windows()) {
        for (const auto& form : resource.forms) {
            if (eobjparse::universal::is_form(form)) continue;
            disabled.insert(form.id);
            if (form.record.assemblyId) disabled.insert(form.record.assemblyId);
            for (const auto& unit : form.units) saved.SetSavedName(unit.id, unit.name, charset);
            for (const auto& menu : form.menus) saved.SetSavedName(menu.id, menu.name, charset);
        }
        for (const auto& assembly : model.assemblies)
            if (assembly.owner && disabled.contains(assembly.owner)) disabled.insert(assembly.id);
    }
    std::map<u32, std::vector<std::string_view>> expressions;
    if (attributes) {
        for (const auto& attr : attributes->entries) {
            if (!IsEnableCondition(attr.name)) continue;
            // 宿主里的 0x0C 易模块签名声明由模块合并统一替换，合并前不能按条件删减（否则触发 M0102）。
            if (isModuleStub(attr.targetId)) continue;
            if (attr.targetKind == AttrTargetKind::Unknown || attr.targetKind == AttrTargetKind::Param ||
                attr.targetKind == AttrTargetKind::DllParam || attr.targetKind == AttrTargetKind::Member)
                return std::unexpected("启用条件不能改变参数或结构成员，请在所属声明上设置条件。");
            const auto value = conditions.Evaluate(attr.value);
            if (!value)
                return std::unexpected("启用条件 “" + attr.value + "” 无效，" + value.error());
            expressions[attr.targetId].push_back(attr.value);
            conditional.insert(attr.targetId);
            if (!*value) disabled.insert(attr.targetId);
        }
    }

    const auto diagnose = [&](u32 id, std::string_view name, std::string_view remark, bool allowLegacy = true) {
        const auto found = expressions.find(id);
        const bool legacy = allowLegacy && remark.find('$') != std::string_view::npos;
        if (found == expressions.end() && !legacy) return;
        std::vector<std::string_view> lines;
        if (found != expressions.end()) lines = found->second;
        const auto prefix = legacy ? conditions.ParseLegacyPrefix(remark) : std::nullopt;
        if (prefix) for (const auto& line : prefix->expressions) lines.push_back(line);
        for (const auto& warning : conditions.Warnings(lines)) {
            std::cerr << "警告：声明“" << name << "” [" << id << "] 的第 " << warning.expression + 1
                      << " 条启用条件“" << lines[warning.expression] << "”";
            if (warning.kind == ConditionWarning::Kind::UndefinedMacro)
                std::cerr << "中，宏“" << warning.name << "”在内置宏及所有工程方案中均未定义，按假求值。\n";
            else
                std::cerr << "使该声明的启用条件互相矛盾，所有目标下均不会启用。\n";
        }
    };
    // 在副本上剥离旧前缀。约束按交集计算，父声明关闭时子项不能单独启用。
    const auto skip = [&](auto& item) {
        if (isModuleStub(item.id)) return false;
        diagnose(item.id, item.name, item.remark);
        if (!disabled.contains(item.id)) {
            if (item.remark.find('$') == std::string::npos) return false;
            std::string remainder;
            if (conditions.IncludesRemark(item.remark, false, &remainder)) {
                item.remark = std::move(remainder);
                return false;
            }
        }
        disabled.insert(item.id);
        saved.SetSavedName(item.id, item.name, charset);
        return true;
    };
    // DLL 命令的旧备注常含 API 返回值说明（如精易模块“$(b)非零表示成功，零表示失败”）。
    // 除显式 0x12 启用条件外，仅当旧前缀引用了已知宏（内置宏或工程方案宏）时才按条件编译处理。
    const auto skipDll = [&](auto& dll) {
        if (isModuleStub(dll.id)) return false;
        const bool hasLegacyCondition = dll.remark.find('$') != std::string::npos &&
            conditions.MentionsKnownLegacyMacro(dll.remark);
        diagnose(dll.id, dll.name, dll.remark, hasLegacyCondition);
        if (!disabled.contains(dll.id)) {
            if (!hasLegacyCondition) return false;
            std::string remainder;
            if (conditions.IncludesRemark(dll.remark, false, &remainder)) {
                dll.remark = std::move(remainder);
                return false;
            }
        }
        disabled.insert(dll.id);
        saved.SetSavedName(dll.id, dll.name, charset);
        return true;
    };
    const auto filterVars = [&](auto& vars, auto& count, auto& raw) {
        if (std::erase_if(vars, skip)) {
            count = static_cast<u32>(vars.size());
            raw = EncodeVariables(vars, charset);
        }
    };
    std::erase_if(model.assemblies, skip);
    filterVars(model.globals, model.storedGlobalVariableCount, model.globalVariablesRaw);
    std::erase_if(model.dataTypes, skip);

    // 同一作用域内的条件实现各自拥有持久 ID。只在本次编译副本中重定向调用。
    struct Variants {
        u32 active = 0;
        std::vector<u32> ids;
    };
    std::map<std::pair<u32, std::string>, Variants> variants;
    const auto record = [&](u32 scope, const auto& item) {
        if (!conditional.contains(item.id)) return true;
        auto& group = variants[{scope, item.name}];
        group.ids.push_back(item.id);
        if (disabled.contains(item.id)) return true;
        if (group.active) return false;
        group.active = item.id;
        return true;
    };
    for (auto& dll : model.dllCommands) {
        skipDll(dll);
        if (!record(0, dll))
            return std::unexpected("DLL 命令“" + dll.name + "”有多个启用条件同时成立。");
    }
    std::erase_if(model.dllCommands, [&](const auto& dll) { return disabled.contains(dll.id); });

    std::vector<std::string> retainedPackages;
    for (std::size_t i = 0; i < model.handlers.size(); ++i) {
        auto& h = model.handlers[i];
        if (!isModuleStub(h.id) && disabled.contains(h.assembly)) disabled.insert(h.id);
        if (!skip(h)) {
            if (!isModuleStub(h.id)) {
                if (auto r = FilterConditionalRows(h.code, conditions, charset,
                        sources ? sources->find(h.id) : nullptr, h.id, sourceMap); !r)
                    return std::unexpected("子程序“" + h.name + "”：" + r.error());
                filterVars(h.localVariables, h.localCount, h.localsRaw);
            }
            retainedPackages.push_back(i < packages.packageNames.size()
                ? std::move(packages.packageNames[i]) : std::string{});
        }
        if (!record(h.assembly, h))
            return std::unexpected("子程序“" + h.name + "”有多个启用条件同时成立。");
    }
    std::erase_if(model.handlers, [&](const auto& h) { return disabled.contains(h.id); });
    packages.packageNames = std::move(retainedPackages);
    for (auto& assembly : model.assemblies) {
        filterVars(assembly.variableList, assembly.variableCount, assembly.variablesRaw);
        if (std::erase_if(assembly.members, [&](u32 id) { return disabled.contains(id); })) {
            assembly.memberIdsRaw.clear();
            for (u32 id : assembly.members)
                assembly.memberIdsRaw.append(&id, sizeof(id));
        }
    }
    std::erase_if(resource.forms, [&](auto& form) {
        if (disabled.contains(form.record.assemblyId)) disabled.insert(form.id);
        return skip(form);
    });
    if (attributes) {
        std::erase_if(attributes->entries, [&](const auto& item) {
            return disabled.contains(item.targetId) || disabled.contains(item.ownerId);
        });
    }
    auto aliases = std::make_shared<program::IdMap>();
    for (const auto& [_, group] : variants)
        if (group.active)
            for (const auto id : group.ids) aliases->Add(id, group.active);
    if (!aliases->Empty()) {
        model.mainMethod = aliases->Apply(model.mainMethod);
        for (auto& form : resource.forms)
            for (auto& unit : form.units)
                for (auto& event : unit.events) event.handlerId = aliases->Apply(event.handlerId);
        for (auto& h : model.handlers) {
            std::shared_ptr<const program::IdMap> refs = aliases;
            if (auto r = program::MaterializeHandlerReferences(h, refs, false); !r)
                return std::unexpected(r.error().ToString());
        }
    }
    if (disabled.contains(model.mainMethod)) model.mainMethod = 0;
    return {};
}

}  // namespace easyc::project
