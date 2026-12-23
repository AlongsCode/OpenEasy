#include "driver/event_binding.hpp"
#include "easyc/project/events.hpp"
#include "easyc/util/library_text.hpp"
#include <algorithm>

namespace easyc::codegen {
namespace {

unsigned PublicType(unsigned type, unsigned lib) {
    return type && !(type >> 16) ? ((lib + 1) << 16) | type : type;
}

} // namespace

PackageFormEvent SdkEvent(const edk::abi::event_info *old, const edk::abi::event_info2 *modern,
                          unsigned lib, int index, int language) {
    namespace abi = edk::abi;
    PackageFormEvent event;
    event.index = index;
    event.name = text::DecodeLibraryText(old->m_szName, language);
    event.resultType = modern                                                    ? PublicType(modern->m_dtRetDataType, lib)
                       : abi::HasFlag(old->m_dwState, abi::EventState::ReturnInt)  ? abi::sdt_int
                       : abi::HasFlag(old->m_dwState, abi::EventState::ReturnBool) ? abi::sdt_bool
                                                                                   : abi::sdt_null;
    for (int a = 0; a < old->m_nArgCount; ++a) {
        PackageFormParameter parameter;
        parameter.type = modern ? PublicType(modern->m_pEventArgInfo[a].m_dtDataType, lib)
                         : abi::HasFlag(old->m_pEventArgInfo[a].m_dwState, abi::EventArgState::Bool)
                             ? abi::sdt_bool
                             : abi::sdt_int;
        parameter.flags = modern && abi::HasFlag(modern->m_pEventArgInfo[a].m_dwState, abi::EventArgState::ByRef) ? 2 : 0;
        parameter.array = false;
        event.parameters.push_back(parameter);
    }
    return event;
}

void RestoreSourceEventNames(const edk::bytes &auxiliary,
                             const std::vector<PackageSourceForm> &forms,
                             const std::vector<PackageFormTypeEvents> &types,
                             const std::vector<PackageFormEvent> &builtins,
                             std::vector<PackageFormHandler> &handlers) {
    for (size_t at = 0; at + 16 <= auxiliary.size(); at += 16) {
        const auto formId = PackageFormGet(auxiliary, at);
        const auto unitId = PackageFormGet(auxiliary, at + 4);
        const int index = static_cast<int>(PackageFormGet(auxiliary, at + 8));
        const auto handlerId = PackageFormGet(auxiliary, at + 12);
        const auto form =
            std::find_if(forms.begin(), forms.end(), [formId](const auto &f) { return f.id == formId; });
        if (form == forms.end())
            continue;
        const auto unit = std::find_if(form->units.begin(), form->units.end(),
                                       [unitId](const auto &u) { return u.id == unitId; });
        if (unit == form->units.end())
            continue;
        const auto datatype = PackageFormGet(unit->payload, 0);
        const auto type = std::find_if(types.begin(), types.end(),
                                       [datatype](const auto &t) { return t.datatype == datatype; });
        if (type == types.end() || (index < 0 && !type->acceptsBuiltinEvents))
            continue;
        const auto &events = index < 0 ? builtins : type->events;
        const auto event =
            std::find_if(events.begin(), events.end(), [index](const auto &e) { return e.index == index; });
        if (event == events.end())
            continue;
        const auto& unitName = unit == form->units.begin() ? form->name : unit->name;
        if (unitName.empty())
            continue;
        const auto handler = std::find_if(handlers.begin(), handlers.end(),
                                          [handlerId](const auto &h) { return h.id == handlerId; });
        if (handler != handlers.end())
            handler->name = "_" + unitName + "_" + event->name;
    }
}

std::vector<PackageFormEvent> BuiltinEvents() {
    std::vector<PackageFormEvent> events;
    for (const auto &entry : project::BuiltinWindowEvents()) {
        PackageFormEvent event{entry.index, std::string(entry.name), entry.resultType, {}};
        for (const auto &param : entry.parameters)
            event.parameters.push_back({param.type, param.flags, param.array});
        events.push_back(std::move(event));
    }
    return events;
}

} // namespace easyc::codegen
