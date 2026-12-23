#include "easyc/project/events.hpp"
#include "eobjparse/program/form_serializer.hpp"

#include <algorithm>
#include <map>

#include "easyc/program/types.hpp"
#include "easyc/util/reader.hpp"

namespace easyc::project {

namespace {

using program::BuiltinType;

constexpr u32 kTypeBool = program::TypeId(BuiltinType::Bool);
constexpr u32 kTypeInt = program::TypeId(BuiltinType::Int);

// 原版 e.exe 静态表（VA 0x66BB98，count 0x66BC88 = 12）的参数区：
// 参数项 12 字节 = {名字, 说明, state}，state bit0 = 逻辑型；12 项的参数全是整数型、按值、非数组。
constexpr BuiltinEventArgument kPositionArguments[] = {
    {"横向位置", kTypeInt, 0, false},
    {"纵向位置", kTypeInt, 0, false},
    {"功能键状态", kTypeInt, 0, false},
};
constexpr BuiltinEventArgument kKeyArguments[] = {
    {"键代码", kTypeInt, 0, false},
    {"功能键状态", kTypeInt, 0, false},
};
constexpr BuiltinEventArgument kCharacterArguments[] = {
    {"字符代码", kTypeInt, 0, false},
};
constexpr BuiltinEventArgument kWheelArguments[] = {
    {"滚动距离", kTypeInt, 0, false},
    {"功能键状态", kTypeInt, 0, false},
};

// 顺序/索引/返回类型必须与原版静态表一致（索引 = -1 - 序号）：
// state 0x70000010 → 返回逻辑；0x70000004 → 无返回；0x70000014 → 逻辑（按键事件）；
// 0x7000000c → 返回整数。reference native_project_compiler.inl:590-852 与 e.exe 表逐项一致。
constexpr BuiltinWindowEvent kBuiltinWindowEvents[] = {
    {-1, "鼠标左键被按下", kTypeBool, kPositionArguments},
    {-2, "鼠标左键被放开", kTypeBool, kPositionArguments},
    {-3, "被双击", kTypeBool, kPositionArguments},
    {-4, "鼠标右键被按下", kTypeBool, kPositionArguments},
    {-5, "鼠标右键被放开", kTypeBool, kPositionArguments},
    {-6, "鼠标位置被移动", kTypeBool, kPositionArguments},
    {-7, "获得焦点", 0, {}},
    {-8, "失去焦点", 0, {}},
    {-9, "按下某键", kTypeBool, kKeyArguments},
    {-10, "放开某键", kTypeBool, kKeyArguments},
    {-11, "字符输入", kTypeInt, kCharacterArguments},
    {-12, "滚轮被滚动", kTypeBool, kWheelArguments},
};

}  // namespace

std::span<const BuiltinWindowEvent> BuiltinWindowEvents() { return kBuiltinWindowEvents; }

void RestoreSourceEventNames(eobjparse::sections::Program& model, const eobjparse::sections::ProgramResource& resource,
                             edk::bytes::view records, const UnitEventLookup& lookup,
                             const std::function<std::optional<u32>(u16, u16)>& typeState) {
    struct Owner {
        u32 type;
        std::string_view name;
    };
    std::map<std::pair<u32, u32>, Owner> owners;
    for (const auto& form : resource.forms) {
        for (const auto& unit : form.units)
            owners.emplace(std::pair{form.id, unit.id}, Owner{unit.dataType,
                unit.id == form.units.front().id ? form.name : unit.name});
        for (const auto& menu : form.menus)
            if (menu.rawPayload.size() >= 4)
                owners.emplace(std::pair{form.id, menu.id}, Owner{ReadU32At(menu.rawPayload, 0), menu.name});
    }
    std::map<u32, program::Handler*> handlers;
    for (auto& handler : model.handlers)
        handlers.emplace(handler.id, &handler);

    // e.exe 0x455AC0 / 0x455B50. Each complete record restores the name by IDs,
    // even if the handler's old name no longer resembles an event declaration.
    ByteReader reader(records);
    while (reader.Remaining() >= 16) {
        u32 form, unit, index, handler;
        reader.U32(form);
        reader.U32(unit);
        reader.U32(index);
        reader.U32(handler);
        const auto owner = owners.find({form, unit});
        const auto target = handlers.find(handler);
        if (owner == owners.end() || owner->second.name.empty() || target == handlers.end())
            continue;
        const u16 library = static_cast<u16>(owner->second.type >> 16);
        const u16 type = static_cast<u16>(owner->second.type);
        if (!library || !type)
            continue;
        std::string_view name;
        if (static_cast<i32>(index) < 0) {
            const auto ordinal = -1 - static_cast<i32>(index);
            if (static_cast<std::size_t>(ordinal) >= std::size(kBuiltinWindowEvents) || !typeState)
                continue;
            const auto state = typeState(library - 1, type);
            if (!state || (*state & 0x8000u)) // LDT_IS_FUNCTION_PROVIDER
                continue;
            name = kBuiltinWindowEvents[ordinal].name;
        } else {
            if (!lookup)
                continue;
            const auto events = lookup(library - 1, type);
            if (index >= events.size())
                continue;
            name = events[index].name;
        }
        if (!name.empty())
            target->second->name = "_" + std::string(owner->second.name) + "_" + std::string(name);
    }
}

const BuiltinWindowEvent* FindBuiltinWindowEvent(std::string_view name) {
    for (const auto& event : kBuiltinWindowEvents)
        if (event.name == name)
            return &event;
    return nullptr;
}

std::optional<std::pair<std::string, std::string>> SplitEventHandlerName(std::string_view name) {
    return eobjparse::program::SplitEventHandlerName(name);
}

EventHandlers ResolveEventHandlers(const program::ProgramModel& model,
                                   const eobjparse::sections::ProgramResource& resource) {
    return ResolveEventHandlers(model, resource, {});
}

EventHandlers ResolveEventHandlers(const program::ProgramModel& model,
                                   const eobjparse::sections::ProgramResource& resource, const UnitEventLookup& lookup) {
    EventHandlers result;
    if (resource.forms.empty())
        return result;

    // 程序集 id → 它对应的窗体（正常一个窗口程序集一个窗体；多个也按顺序找）。
    std::map<u32, std::vector<const eobjparse::sections::Form*>> formsByAssembly;
    for (const auto& form : resource.forms)
        formsByAssembly[form.record.assemblyId].push_back(&form);

    for (const auto& handler : model.handlers) {
        const auto split = SplitEventHandlerName(handler.name);
        if (!split)
            continue;
        const auto found = formsByAssembly.find(handler.assembly);
        if (found == formsByAssembly.end())
            continue;  // 普通/类程序集里的 '_' 名字不是事件处理子程序

        const auto& [unitName, eventName] = *split;
        bool bound = false;
        for (const eobjparse::sections::Form* form : found->second) {
            u32 unitId = 0;
            const eobjparse::sections::FormUnit* selectedUnit = nullptr;
            EventOwner owner = EventOwner::Unit;
            if (unitName == form->name) {
                // 窗口自己的事件：`_启动窗口` + `_创建完毕` → `__启动窗口_创建完毕`
                if (!form->units.empty()) {
                    selectedUnit = &form->units.front();
                    unitId = form->units.front().id;
                    owner = EventOwner::Form;
                }
            } else {
                for (const auto& unit : form->units) {
                    if (!unit.name.empty() && unit.name == unitName) {
                        selectedUnit = &unit;
                        unitId = unit.id;
                        break;
                    }
                }
                // 菜单事件的处理子程序名里是菜单记录的名字（`_文本长度菜单_被选择`）。
                if (unitId == 0) {
                    for (const auto& menu : form->menus) {
                        if (!menu.name.empty() && menu.name == unitName) {
                            unitId = menu.id;
                            owner = EventOwner::Menu;
                            break;
                        }
                    }
                }
                // 旧版属性页对 '_' 开头的窗口名省掉一个下划线（序列化器 186-188 行的兜底）。
                if (unitId == 0 && !form->name.empty() && form->name.front() == '_' &&
                    "_" + unitName == form->name && !form->units.empty()) {
                    selectedUnit = &form->units.front();
                    unitId = form->units.front().id;
                    owner = EventOwner::Form;
                }
            }
            if (unitId == 0)
                continue;
            EventBinding binding;
            binding.handlerId = handler.id;
            binding.assemblyId = handler.assembly;
            binding.formId = form->id;
            binding.unitId = unitId;
            binding.owner = owner;
            binding.unitName = unitName;
            binding.eventName = eventName;
            // 原版 binder 先查内置窗口事件表（负索引），命中就用；没命中才去支持库事件表。
            // 这里先把命中项标出来；SDK 事件（正索引）要等编译期加载 LIB_INFO 后再判定。
            if (const auto* builtin = FindBuiltinWindowEvent(eventName)) {
                binding.builtinEventIndex = builtin->index;
            } else if (lookup && selectedUnit) {
                const u16 library = static_cast<u16>(selectedUnit->dataType >> 16);
                const u16 type = static_cast<u16>(selectedUnit->dataType);
                if (library && type) {
                    const auto definitions = lookup(library - 1, type);
                    // A method with a control prefix and an unknown suffix is an ordinary method.
                    if (!definitions.empty() &&
                        std::ranges::find(definitions, eventName, &LibraryUnitEvent::name) == definitions.end()) {
                        bound = true;
                        break;
                    }
                }
            }
            result.bindings.push_back(std::move(binding));
            bound = true;
            break;
        }
        if (!bound)
            result.unresolved.push_back(handler.id);
    }
    return result;
}

std::string_view EventOwnerName(EventOwner owner) {
    switch (owner) {
        case EventOwner::Form: return "窗口";
        case EventOwner::Unit: return "组件";
        case EventOwner::Menu: return "菜单";
    }
    return "事件";
}

}  // namespace easyc::project
