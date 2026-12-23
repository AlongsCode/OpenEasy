#include "scaffold.hpp"

#include <format>
#include <initializer_list>

namespace fne_scaffold {
namespace {

struct FlagName {
    abi::dword_t bit;
    std::string_view name;
};

void AppendFlag(std::string& expression, std::string_view flag) {
    if (!expression.empty()) expression += " | ";
    expression += flag;
}

// Keep undocumented legacy bits explicitly, so they survive round-tripping.
std::string FormatFlags(abi::dword_t bits, std::string_view type,
                        std::initializer_list<FlagName> names, int osShift = 0,
                        std::string_view osBuilder = {}) {
    std::string flags;
    for (const auto [bit, name] : names) {
        if ((bits & bit) != bit) continue;
        AppendFlag(flags, std::format("abi::{}::{}", type, name));
        bits &= ~bit;
    }

    std::string osNames;
    if (!osBuilder.empty()) {
        for (const auto [bit, name] : {FlagName{abi::os_win, "abi::os_win"},
                                      FlagName{abi::os_linux, "abi::os_linux"},
                                      FlagName{abi::os_unix, "abi::os_unix"}}) {
            if (bits & (bit >> osShift)) AppendFlag(osNames, name);
        }
        bits &= ~(abi::os_all >> osShift);
    }

    if (bits) AppendFlag(flags, std::format("static_cast<abi::{}>({:#x}u)", type, bits));
    if (flags.empty() && osNames.empty()) flags = std::format("abi::{}::None", type);
    if (!osNames.empty())
        AppendFlag(flags, std::format("static_cast<abi::{}>(abi::{}({}))", type, osBuilder, osNames));
    return flags;
}

} // namespace

#define FLAG(type, name) FlagName{abi::Raw(abi::type::name), #name}

std::string ArgFlags(abi::ArgState flags) {
    return FormatFlags(abi::Raw(flags), "ArgState", {
        FLAG(ArgState, HasDefaultValue), FLAG(ArgState, DefaultValueEmpty),
        FLAG(ArgState, ReceiveVar), FLAG(ArgState, ReceiveVarArray),
        FLAG(ArgState, ReceiveVarOrArray), FLAG(ArgState, ReceiveArrayData),
        FLAG(ArgState, ReceiveAllType), FLAG(ArgState, ReceiveVarOrOther)
    });
}

std::string CommandFlags(abi::CommandState flags) {
    return FormatFlags(abi::Raw(flags), "CommandState", {
        FLAG(CommandState, Hidden), FLAG(CommandState, Error),
        FLAG(CommandState, DisabledInRelease), FLAG(CommandState, AllowAppendNewArg),
        FLAG(CommandState, ReturnArray), FLAG(CommandState, ObjectCopy),
        FLAG(CommandState, ObjectFree), FLAG(CommandState, ObjectConstruct)
    }, 16, "cmd_os");
}

std::string TypeFlags(abi::DataTypeState flags) {
    return FormatFlags(abi::Raw(flags), "DataTypeState", {
        FLAG(DataTypeState, Hidden), FLAG(DataTypeState, Error),
        FLAG(DataTypeState, ExternalEvent), FLAG(DataTypeState, MsgFilterControl),
        FLAG(DataTypeState, WindowUnit), FLAG(DataTypeState, Container),
        FLAG(DataTypeState, TabUnit), FLAG(DataTypeState, ForceTabStop),
        FLAG(DataTypeState, FunctionProvider), FLAG(DataTypeState, CannotGetFocus),
        FLAG(DataTypeState, DefaultNoTabStop), FLAG(DataTypeState, ExternalComponent),
        FLAG(DataTypeState, Enum), FLAG(DataTypeState, NoElementTable),
        FLAG(DataTypeState, HasPropertyConverter)
    }, 0, "dt_os");
}

std::string ElementFlags(abi::ElementState flags) {
    return FormatFlags(abi::Raw(flags), "ElementState", {
        FLAG(ElementState, HasDefaultValue), FLAG(ElementState, Hidden)
    });
}

std::string EventFlags(abi::EventState flags) {
    return FormatFlags(abi::Raw(flags), "EventState", {
        FLAG(EventState, Hidden), FLAG(EventState, KeyEvent),
        FLAG(EventState, ReturnInt), FLAG(EventState, ReturnBool),
        FLAG(EventState, OsWindows), FLAG(EventState, Version2)
    }, 1, "event_os");
}

std::string EventArgFlags(abi::EventArgState flags) {
    return FormatFlags(abi::Raw(flags), "EventArgState", {
        FLAG(EventArgState, Bool), FLAG(EventArgState, ByRef)
    });
}

std::string PropertyFlags(abi::PropertyState flags) {
    return FormatFlags(abi::Raw(flags), "PropertyState", {
        FLAG(PropertyState, FixedSlotMask), FLAG(PropertyState, HasIndent),
        FLAG(PropertyState, GroupLine), FLAG(PropertyState, ReadOnly),
        FLAG(PropertyState, CannotInit), FLAG(PropertyState, Hidden),
        FLAG(PropertyState, OsWindows)
    });
}

std::string LibFlags(abi::LibState flags) {
    return FormatFlags(abi::Raw(flags), "LibState", {
        FLAG(LibState, FuncNoRunCode), FLAG(LibState, NoEditInfo),
        FLAG(LibState, IsDbLib), FLAG(LibState, HasSuperTemplate),
        FLAG(LibState, LibInfo2), FLAG(LibState, IdePlugin)
    }, 0, "lib_os");
}

#undef FLAG

std::string PropertyKindName(abi::PropertyKind kind) {
    switch (kind) {
    case abi::PropertyKind::PickSpecInt: return "abi::PropertyKind::PickSpecInt";
    case abi::PropertyKind::Int: return "abi::PropertyKind::Int";
    case abi::PropertyKind::Double: return "abi::PropertyKind::Double";
    case abi::PropertyKind::Bool: return "abi::PropertyKind::Bool";
    case abi::PropertyKind::DateTime: return "abi::PropertyKind::DateTime";
    case abi::PropertyKind::Text: return "abi::PropertyKind::Text";
    case abi::PropertyKind::PickInt: return "abi::PropertyKind::PickInt";
    case abi::PropertyKind::PickText: return "abi::PropertyKind::PickText";
    case abi::PropertyKind::EditPickText: return "abi::PropertyKind::EditPickText";
    case abi::PropertyKind::Pic: return "abi::PropertyKind::Pic";
    case abi::PropertyKind::Icon: return "abi::PropertyKind::Icon";
    case abi::PropertyKind::Cursor: return "abi::PropertyKind::Cursor";
    case abi::PropertyKind::Music: return "abi::PropertyKind::Music";
    case abi::PropertyKind::Font: return "abi::PropertyKind::Font";
    case abi::PropertyKind::Color: return "abi::PropertyKind::Color";
    case abi::PropertyKind::ColorTrans: return "abi::PropertyKind::ColorTrans";
    case abi::PropertyKind::FileName: return "abi::PropertyKind::FileName";
    case abi::PropertyKind::ColorBack: return "abi::PropertyKind::ColorBack";
    case abi::PropertyKind::DataSource: return "abi::PropertyKind::DataSource";
    case abi::PropertyKind::DataProvider: return "abi::PropertyKind::DataProvider";
    case abi::PropertyKind::DataColumn: return "abi::PropertyKind::DataColumn";
    case abi::PropertyKind::QueryText: return "abi::PropertyKind::QueryText";
    case abi::PropertyKind::QuerySql: return "abi::PropertyKind::QuerySql";
    case abi::PropertyKind::ImageList: return "abi::PropertyKind::ImageList";
    case abi::PropertyKind::Customize: return "abi::PropertyKind::Customize";
    }
    return std::format("static_cast<abi::PropertyKind>({})", abi::Raw(kind));
}

} // namespace fne_scaffold
