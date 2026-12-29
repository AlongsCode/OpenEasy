#include "migration.hpp"
#include "edk/attributes.hpp"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace migrate {
std::expected<const core::SdkTypeMeta*, std::string> resolve_type(const core::SdkTypeMeta& source,
                                                                  const Environment& target) {
    std::vector<const core::SdkTypeMeta*> candidates;
    for (const auto& t : target.sdk.types()) {
        if (t.name != source.name || t.is_window_unit != source.is_window_unit ||
            t.is_enum != source.is_enum || edk::abi::HasFlag(t.state, edk::abi::DataTypeState::Error)) continue;
        if (t.library_slot != source.library_slot &&
            !(source.library_slot == 0 && t.library_slot < target.libraries.size() &&
              ids::matches(target.libraries[t.library_slot].guid, edk::abi::kWin32LibraryGuid))) continue;
        candidates.push_back(&t);
    }
    if (candidates.empty()) return std::unexpected("缺少目标类型：" + source.name);

    auto narrow = [&](auto&& pred) {
        std::vector<const core::SdkTypeMeta*> matched;
        for (const auto* t : candidates) {
            if (pred(*t)) matched.push_back(t);
        }
        if (!matched.empty()) candidates = std::move(matched);
    };

    // 兼容原版 krnln/win32 同名新旧双类型（如 index 34 隐藏数据报 UDP2 与 index 35 可见数据报 UDP）：
    // 先按英文标识，再按 Hidden 状态收敛；若仍存在多个候选则 fail-closed 报错。
    if (candidates.size() > 1 && !source.english.empty()) {
        narrow([&](const core::SdkTypeMeta& t) {
            return !t.english.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(t.english, source.english);
        });
    }
    if (candidates.size() > 1) {
        auto is_hidden = [](const core::SdkTypeMeta& t) noexcept {
            return t.hidden || edk::abi::HasFlag(t.state, edk::abi::DataTypeState::Hidden);
        };
        const bool source_hidden = is_hidden(source);
        narrow([&](const core::SdkTypeMeta& t) { return is_hidden(t) == source_hidden; });
    }
    if (candidates.size() > 1) return std::unexpected("同名类型来源不唯一：" + source.name);
    return candidates.front();
}

Result rebind_declarations(Project& p, const Environment& old, const Environment& target, Report& report) {
    std::unordered_map<u32, const core::SdkTypeMeta*> changes;
    auto rebind = [&](u32& encoded, std::string_view location, sec::FormUnit* unit = nullptr) -> Result {
        constexpr u32 arrayFlag = 0x20000000u;
        const u32 id = encoded & ~arrayFlag;
        if (!edk::ids::IsLibraryDataType(encoded)) {
            if (unit) return std::unexpected("无效的组件类型：" + std::string(location));
            return {};
        }
        if (retained_type(p, id)) {
            if (unit && !unit->complete)
                return std::unexpected("组件数据不完整：" + unit->name);
            return {};
        }
        const auto* source = old.sdk.find_type_by_id(id);
        if (!source || source->name.empty())
            return std::unexpected(std::string(location) + " 的原始类型无法恢复：" + std::to_string(id));
        auto*& selected = changes[id];
        if (!selected) {
            const auto matched = resolve_type(*source, target);
            if (!matched) return std::unexpected(std::string(location) + "：" + matched.error());
            selected = *matched;
            auto* record = report.append(report.bindings);
            report.put(record, "typeName", source->name);
            report.put(record, "oldType", id);
            report.put(record, "newType", selected->type_id);
        }
        if (unit) {
            if (!unit->complete || !selected->is_window_unit)
                return std::unexpected("组件数据不完整或无法映射：" + unit->name);
            for (auto& ev : unit->events) {
                if (ev.eventIndex < 0 || !ev.handlerId) continue;
                if (static_cast<size_t>(ev.eventIndex) >= source->events.size())
                    return std::unexpected("原始事件序号无效：" + unit->name);
                const auto& event = source->events[ev.eventIndex];
                const auto& list = selected->events;
                auto dest = std::ranges::find_if(list, [&](const auto& candidate) {
                    return candidate.name == event.name && candidate.args.size() == event.args.size();
                });
                if (dest == list.end()) return std::unexpected("找不到兼容事件：" + unit->name + "." + event.name);
                ev.eventIndex = static_cast<int>(dest - list.begin());
            }
        }
        encoded = (encoded & arrayFlag) | selected->type_id;
        return {};
    };
    auto variables = [&](std::vector<sec::Variable>& vars) -> Result {
        for (auto& v : vars) {
            if (!v.decoded || v.suspiciousRecord)
                return std::unexpected("变量记录不完整，不能安全重写：" + v.name);
            if (auto r = rebind(v.type, v.name); !r) return r;
        }
        return {};
    };
    auto& prog = p.program;
    if (auto r = variables(prog.globals); !r) return r;
    for (auto& a : prog.assemblies)
        if (auto r = variables(a.variableList); !r) return r;
    for (auto& dt : prog.dataTypes)
        if (auto r = variables(dt.memberList); !r) return r;
    for (auto& dll : prog.dllCommands) {
        if (auto r = rebind(dll.returnType, dll.name); !r) return r;
        if (auto r = variables(dll.parameterList); !r) return r;
    }
    for (auto& h : prog.handlers) {
        if (auto r = rebind(h.resultType, h.name); !r) return r;
        if (auto r = variables(h.argumentVariables); !r) return r;
        if (auto r = variables(h.localVariables); !r) return r;
    }
    for (auto& form : p.resource.forms) {
        for (auto& unit : form.units)
            if (auto r = rebind(unit.dataType, unit.name, &unit); !r) return r;
        for (auto& menu : form.menus) {
            if (!menu.complete) return std::unexpected("菜单数据不完整：" + menu.name);
            if (auto r = rebind(menu.dataType, menu.name); !r) return r;
        }
    }
    return {};
}

namespace {
constexpr u32 kArrayFlag = 0x20000000u;

std::string_view boundary_encoding_for_legacy_charset(eobjparse::text::Charset charset) noexcept {
    switch (charset) {
        case eobjparse::text::Charset::Gbk:
        case eobjparse::text::Charset::Unknown:
            return "GBK";
        case eobjparse::text::Charset::Big5:
        case eobjparse::text::Charset::Sjis:
            return "ANSI";
        case eobjparse::text::Charset::Utf8:
        case eobjparse::text::Charset::Ascii:
            return {};
    }
    return {};
}

bool type_involves_text(u32 encoded_type,
                        const std::unordered_map<u32, const sec::DataType*>& data_types,
                        std::unordered_set<u32>& visited) {
    const u32 base = encoded_type & ~kArrayFlag;
    if (base == edk::abi::sdt_text || base == edk::abi::sdt_all)
        return true;
    constexpr u32 kDataTypeKind = edk::ids::kKindDataType >> edk::ids::kKindShift;
    if (edk::ids::KindByte(base) != kDataTypeKind)
        return false;
    if (!visited.insert(base).second)
        return false;
    const auto it = data_types.find(base);
    if (it == data_types.end() || !it->second)
        return false;
    for (const auto& member : it->second->memberList) {
        if (type_involves_text(member.type, data_types, visited))
            return true;
    }
    return false;
}

bool dll_command_involves_text(const sec::DllCommand& dll,
                               const std::unordered_map<u32, const sec::DataType*>& data_types) {
    std::unordered_set<u32> visited;
    if (type_involves_text(dll.returnType, data_types, visited))
        return true;
    for (const auto& param : dll.parameterList) {
        visited.clear();
        if (type_involves_text(param.type, data_types, visited))
            return true;
    }
    return false;
}

bool is_pointer_address_trick_dll(const sec::DllCommand& dll) noexcept {
    if ((dll.returnType & ~kArrayFlag) != edk::abi::sdt_int)
        return false;
    // 旧易语言模块常用 lstrcpyn/lstrcpynA(文本, 文本, 0) 取文本缓冲区裸地址；
    // 自动注入边界转码会在返回前释放临时 GBK 缓冲区，导致返回悬空指针。
    const std::string& sym = dll.api.empty() ? dll.name : dll.api;
    return eobjparse::text::CaseInsensitiveEqualUtf8(sym, "lstrcpyn") ||
           eobjparse::text::CaseInsensitiveEqualUtf8(sym, "lstrcpynA");
}

bool has_boundary_encoding_attr(const sec::ExtendedAttributes& attrs, u32 dll_id) noexcept {
    return std::ranges::any_of(attrs.entries, [&](const sec::ExtendedAttribute& entry) {
        return entry.targetId == dll_id &&
               entry.ownerId == 0u &&
               edk::attrs::matches_attr_name("边界编码", "boundary_encoding", entry.name);
    });
}

bool has_calling_convention_attr(const sec::ExtendedAttributes& attrs, u32 dll_id) noexcept {
    return std::ranges::any_of(attrs.entries, [&](const sec::ExtendedAttribute& entry) {
        return entry.targetId == dll_id &&
               entry.ownerId == 0u &&
               (edk::attrs::matches_attr_name("调用约定", "calling_convention", entry.name) ||
                edk::attrs::matches_attr_name("调用约定", "cc", entry.name));
    });
}
} // namespace

size_t migrate_legacy_dll_cdecl_prefix(Project& project, Report* report) {
    if (project.program.dllCommands.empty())
        return 0u;
    size_t migrated = 0u;
    for (auto& dll : project.program.dllCommands) {
        if (dll.id == 0u)
            continue;
        if (dll.api.size() <= 1u || dll.api.front() != '@')
            continue;
        if (has_calling_convention_attr(project.extendedAttributes, dll.id))
            continue;
        dll.api.erase(0, 1);
        sec::ExtendedAttribute attr{};
        attr.targetId = dll.id;
        attr.ownerId = 0u;
        attr.targetKind = sec::AttrTargetKind::DllCommand;
        attr.name = "调用约定";
        attr.value = "C调用";
        project.extendedAttributes.Add(std::move(attr));
        ++migrated;
    }
    if (report)
        report->dll_calling_convention_migrated += static_cast<u32>(migrated);
    return migrated;
}

size_t inject_legacy_dll_boundary_encoding(Project& project, eobjparse::text::Charset original_charset,
                                           Report* report) {
    const std::string_view boundary_value = boundary_encoding_for_legacy_charset(original_charset);
    if (boundary_value.empty() || project.program.dllCommands.empty())
        return 0u;
    if (project.hasSystemInfo &&
        (project.systemInfo.target == sec::CompileTarget::LinuxConsole ||
         project.systemInfo.target == sec::CompileTarget::LinuxModule))
        return 0u;

    std::unordered_map<u32, const sec::DataType*> data_types;
    data_types.reserve(project.program.dataTypes.size());
    for (const auto& dt : project.program.dataTypes)
        data_types.emplace(dt.id & ~kArrayFlag, &dt);

    size_t added = 0u;
    for (const auto& dll : project.program.dllCommands) {
        if (dll.id == 0u)
            continue;
        if (!dll_command_involves_text(dll, data_types))
            continue;
        if (is_pointer_address_trick_dll(dll))
            continue;
        if (has_boundary_encoding_attr(project.extendedAttributes, dll.id))
            continue;
        sec::ExtendedAttribute attr{};
        attr.targetId = dll.id;
        attr.ownerId = 0u;
        attr.targetKind = sec::AttrTargetKind::DllCommand;
        attr.name = "边界编码";
        attr.value = std::string(boundary_value);
        project.extendedAttributes.Add(std::move(attr));
        ++added;
    }
    if (report)
        report->dll_boundary_encoding_added += static_cast<u32>(added);
    return added;
}
} // namespace migrate
