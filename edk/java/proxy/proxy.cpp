// One copy per installed JAR. GetNewInf only reads the package manifest;
// command implementations are linked into the Android application by EasyCL.
#include <edk/abi.hpp>
#include <yyjson.h>
#include <windows.h>

#include <charconv>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
namespace abi = edk::abi;
namespace fs = std::filesystem;

const char* field(yyjson_val* object, const char* key, const char* fallback = "") {
    const auto* value = yyjson_obj_get(object, key);
    const char* s = yyjson_get_str(value);
    return s && std::strlen(s) == yyjson_get_len(value) ? s : fallback;
}

int number(yyjson_val* object, const char* key) {
    const auto* value = yyjson_obj_get(object, key);
    if (!yyjson_is_uint(value) || yyjson_get_uint(value) > INT32_MAX) return -1;
    return static_cast<int>(yyjson_get_uint(value));
}

using ObjectTypes = std::map<std::string_view, abi::data_type_t>;

// Only classes published in this library can occupy EDK object slots.
// JVM byte[] remains the ERT binary type, not a user array.
abi::data_type_t consume_type(std::string_view& signature, const ObjectTypes& objects, bool& array) {
    static constexpr struct {
        std::string_view code;
        abi::data_type_t type;
    } mapping[] = {
        {"Z", abi::sdt_bool}, {"I", abi::sdt_int}, {"J", abi::sdt_int64},
        {"F", abi::sdt_float}, {"D", abi::sdt_double},
        {"Ljava/lang/String;", abi::sdt_text}, {"[B", abi::sdt_bin},
    };
    for (const auto& [code, type] : mapping) {
        if (signature.starts_with(code)) {
            signature.remove_prefix(code.size());
            return type;
        }
    }
    array = signature.starts_with("[L");
    if (array) signature.remove_prefix(1);
    const auto end = signature.find(';');
    if (!signature.starts_with('L') || end == signature.npos) return abi::sdt_null;
    const auto it = objects.find(signature.substr(1, end - 1));
    if (it == objects.end()) return abi::sdt_null;
    signature.remove_prefix(end + 1);
    return it->second;
}

bool set_default(abi::arg_info& arg, const char* value) {
    switch (arg.m_dtType) {
    case abi::sdt_text:
        arg.m_nDefault = reinterpret_cast<std::intptr_t>(value);
        break;
    case abi::sdt_bool:
        if (std::strcmp(value, "true") == 0) arg.m_nDefault = 1;
        else if (std::strcmp(value, "false") != 0) return false;
        break;
    case abi::sdt_int:
    case abi::sdt_int64: {
        // The x86 metadata host stores the default in a signed 32-bit slot.
        int32_t parsed = 0;
        const char* end = value + std::strlen(value);
        const auto result = std::from_chars(value, end, parsed);
        if (result.ec != std::errc{} || result.ptr != end) return false;
        arg.m_nDefault = parsed;
        break;
    }
    default: return false;
    }
    arg.m_dwState = abi::ArgState::HasDefaultValue;
    return true;
}

bool read_signature(yyjson_val* item, abi::cmd_info& cmd, std::vector<abi::arg_info>& args,
                    const ObjectTypes& objects) {
    std::string_view signature = field(item, "descriptor");
    auto* params = yyjson_obj_get(item, "params");
    if (!signature.starts_with('(') || !yyjson_is_arr(params) || yyjson_arr_size(params) > 255) return false;
    signature.remove_prefix(1);
    size_t index, count;
    yyjson_val* param;
    yyjson_arr_foreach(params, index, count, param) {
        const std::string_view inject = field(param, "inject");
        if (!inject.empty()) {
            std::string_view code;
            if (inject == "context") code = "Landroid/content/Context;";
            else if (inject == "activity") code = "Landroid/app/Activity;";
            else return false;
            if (!signature.starts_with(code)) return false;
            signature.remove_prefix(code.size());
            continue;
        }
        auto& arg = args.emplace_back();
        arg.m_szName = field(param, "name");
        arg.m_szExplain = field(param, "description");
        bool array = false;
        arg.m_dtType = consume_type(signature, objects, array);
        if (!*arg.m_szName || !arg.m_dtType) return false;
        if (array) arg.m_dwState = abi::ArgState::ReceiveArrayData;
        if (yyjson_obj_get(param, "default")) {
            const char* value = field(param, "default", nullptr);
            if (!value || !set_default(arg, value)) return false;
        }
    }
    cmd.m_nArgCount = static_cast<int32_t>(args.size());
    cmd.m_pBeginArgInfo = args.empty() ? nullptr : args.data();
    if (!signature.starts_with(')')) return false;
    signature.remove_prefix(1);
    if (signature == "V") return true;
    bool array = false;
    cmd.m_dtRetValType = consume_type(signature, objects, array);
    if (array) cmd.m_wState = cmd.m_wState | abi::CommandState::ReturnArray;
    if (abi::HasFlag(cmd.m_wState, abi::CommandState::Fallible) && cmd.m_dtRetValType <= objects.size())
        return false;
    return cmd.m_dtRetValType && signature.empty();
}

struct Members {
    std::string_view owner;
    std::vector<int32_t> methods;
    std::vector<abi::unit_property> properties;
    std::map<std::string_view, abi::data_type_t> setters;
    std::vector<abi::event_info2> events;
    std::vector<std::vector<abi::event_arg_info2>> eventArgs;

    bool add_accessor(const abi::cmd_info& cmd, bool setter) {
        if (setter) {
            return cmd.m_dtRetValType == abi::sdt_null && cmd.m_nArgCount == 1 &&
                   cmd.m_pBeginArgInfo->m_dwState == abi::ArgState::None &&
                   setters.emplace(cmd.m_szName, cmd.m_pBeginArgInfo->m_dtType).second;
        }
        if (cmd.m_nArgCount) return false;
        abi::PropertyKind kind;
        switch (cmd.m_dtRetValType) {
        case abi::sdt_int: kind = abi::PropertyKind::Int; break;
        case abi::sdt_double: kind = abi::PropertyKind::Double; break;
        case abi::sdt_bool: kind = abi::PropertyKind::Bool; break;
        case abi::sdt_text: kind = abi::PropertyKind::Text; break;
        case abi::sdt_bin: kind = abi::PropertyKind::Customize; break;
        default: return false;
        }
        properties.push_back({cmd.m_szName, cmd.m_szName, cmd.m_szExplain, kind,
                              abi::prop_os(abi::OsFlag::Android), nullptr});
        return true;
    }

    bool add_event(yyjson_val* item, const abi::cmd_info& cmd, const ObjectTypes& objects) {
        const std::string_view listener = field(item, "descriptor");
        auto* params = yyjson_obj_get(item, "eventParams");
        std::string_view signature = field(item, "eventDescriptor");
        if (!listener.starts_with("(L") || !listener.ends_with(";)V") || listener.find(';') != listener.size() - 3 ||
            yyjson_arr_size(yyjson_obj_get(item, "params")) != 1 || !signature.starts_with('(') ||
            !yyjson_is_arr(params) || yyjson_arr_size(params) > abi::kMaxEvent2ArgCount ||
            number(item, "eventIndex") != static_cast<int>(events.size())) return false;
        signature.remove_prefix(1);
        auto& args = eventArgs.emplace_back();
        size_t i, count;
        yyjson_val* param;
        yyjson_arr_foreach(params, i, count, param) {
            bool array = false;
            const auto dt = consume_type(signature, objects, array);
            const bool object = dt && dt <= objects.size();
            if (array || (!object && dt != abi::sdt_text && dt != abi::sdt_int && dt != abi::sdt_bool && dt != abi::sdt_double) ||
                !*field(param, "name") || *field(param, "inject") || yyjson_obj_get(param, "default")) return false;
            args.push_back({field(param, "name"), field(param, "description"), abi::EventArgState::None, dt});
        }
        if (signature != ")V") return false;
        events.push_back({cmd.m_szName, cmd.m_szExplain,
                          abi::EventState::Version2 | abi::event_os(abi::OsFlag::Android),
                          static_cast<int32_t>(args.size()), args.data(), abi::sdt_null});
        return true;
    }

    bool finish(abi::lib_data_type_info& type) {
        // A setter may have an earlier slot. Keep property order tied to getter slots.
        for (auto& prop : properties) {
            const auto it = setters.find(prop.m_szName);
            if (it == setters.end()) prop.m_wState = prop.m_wState | abi::PropertyState::ReadOnly;
            else {
                if (it->second != abi::UnitPropertyDataType(prop.m_shtType)) return false;
                setters.erase(it);
            }
        }
        if (!setters.empty()) return false;
        type.m_nCmdCount = static_cast<int32_t>(methods.size());
        type.m_pnCmdsIndex = methods.data();
        type.m_nPropertyCount = static_cast<int32_t>(properties.size());
        type.m_pPropertyBegin = properties.data();
        type.m_nEventCount = static_cast<int32_t>(events.size());
        type.m_pEventBegin = events.data();
        return true;
    }
};

abi::notify_ret_t __stdcall notify(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);

struct Metadata {
    // All borrowed UTF-8 strings and ABI arrays live until the DLL is unloaded.
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> document{nullptr, yyjson_doc_free};
    abi::lib_info info{};
    std::vector<abi::cmd_info> commands;
    std::vector<std::vector<abi::arg_info>> arguments;
    std::vector<abi::lib_data_type_info> types;
    ObjectTypes objectTypes;
    std::vector<Members> members;
    std::deque<std::string> generatedNames;
    std::vector<std::string> symbols;
    std::vector<const char*> symbolNames;
    std::string notifyName;

    bool read_type(yyjson_val* item, size_t index) {
        static constexpr abi::lib_data_type_element handle{
            abi::sdt_int, nullptr, "句柄", "handle", "Java 对象句柄", abi::ElementState::Hidden, 0};
        auto& type = types[index];
        auto& owner = members[index].owner;
        owner = field(item, "owner");
        type.m_szName = field(item, "name");
        if (!*type.m_szName || owner.empty() || number(item, "slot") != static_cast<int>(index)) return false;
        if (!objectTypes.emplace(owner, abi::local_type(static_cast<uint16_t>(index))).second) return false;
        type.m_szEgName = owner.substr(owner.find_last_of("/$") + 1).data();
        type.m_szExplain = field(item, "description");
        type.m_dwState = abi::dt_os(abi::OsFlag::Android);
        type.m_nElementCount = 1;
        type.m_pElementBegin = &handle;
        return true;
    }

    bool read_command(yyjson_val* item, size_t index) {
        auto& cmd = commands[index];
        auto& args = arguments[index];
        cmd.m_szName = field(item, "name");
        cmd.m_szEgName = field(item, "method");
        cmd.m_szExplain = field(item, "description");
        cmd.m_shtCategory = 1;
        cmd.m_shtUserLevel = abi::level::simple;
        cmd.m_wState = abi::cmd_os(abi::OsFlag::Android);
        if (!*cmd.m_szName || !*cmd.m_szEgName || number(item, "slot") != static_cast<int>(index)) return false;
        if (const auto* flag = yyjson_obj_get(item, "fallible")) {
            if (!yyjson_is_bool(flag)) return false;
            if (yyjson_get_bool(flag)) {
                if (std::string_view(field(item, "kind", "method")) != "method") return false;
                cmd.m_wState = cmd.m_wState | abi::CommandState::Async | abi::CommandState::Fallible;
            }
        }
        if (!yyjson_obj_get(item, "type"))
            return !yyjson_obj_get(item, "kind") && read_signature(item, cmd, args, objectTypes);

        const auto type = number(item, "type");
        if (type < 0 || static_cast<size_t>(type) >= members.size()) return false;
        auto& object = members[type];
        if (object.owner != field(item, "owner")) return false;
        cmd.m_shtCategory = -1;
        object.methods.push_back(static_cast<int32_t>(index));
        const std::string_view kind = field(item, "kind");
        if (kind == "event") {
            const auto event = object.events.size();
            if (!object.add_event(item, cmd, objectTypes)) return false;
            cmd.m_szName = generatedNames.emplace_back(std::string("监听") + cmd.m_szName).c_str();
            cmd.m_szEgName = generatedNames.emplace_back("easy_event_" + std::to_string(type) + "_" +
                                                        std::to_string(event)).c_str();
            args.push_back({"回调", "留空取消监听", 0, 0, abi::sdt_sub_ptr, 0, abi::ArgState::DefaultValueEmpty});
            cmd.m_nArgCount = 1;
            cmd.m_pBeginArgInfo = args.data();
            return true;
        }
        if (!read_signature(item, cmd, args, objectTypes)) return false;
        if (kind == "method") return true;
        if (kind != "get" && kind != "set") return false;
        cmd.m_wState = cmd.m_wState | abi::CommandState::Hidden;
        cmd.m_szEgName = generatedNames.emplace_back(std::string(kind == "get" ? "easy_get_" : "easy_set_")
                                                    + cmd.m_szName).c_str();
        return object.add_accessor(cmd, kind == "set");
    }

    // JNI emits these three hidden methods after all explicit slots in type order.
    void add_lifecycle(size_t type, size_t first) {
        static constexpr struct {
            const char* name;
            const char* alias;
            abi::CommandState flag;
        } operations[] = {
            {"构造", "construct", abi::CommandState::ObjectConstruct},
            {"复制", "copy", abi::CommandState::ObjectCopy},
            {"释放", "free", abi::CommandState::ObjectFree},
        };
        for (const auto& op : operations) {
            const size_t index = first++;
            members[type].methods.push_back(static_cast<int32_t>(index));
            auto& cmd = commands[index];
            cmd.m_szName = op.name;
            cmd.m_szEgName = op.alias;
            cmd.m_szExplain = "";
            cmd.m_shtCategory = -1;
            cmd.m_shtUserLevel = abi::level::simple;
            cmd.m_wState = abi::cmd_os(abi::OsFlag::Android) | abi::CommandState::Hidden | op.flag;
            if (op.flag == abi::CommandState::ObjectCopy) {
                arguments[index].push_back({"源对象", "", 0, 0, abi::local_type(static_cast<uint16_t>(type)),
                                            0, abi::ArgState::None});
                cmd.m_nArgCount = 1;
                cmd.m_pBeginArgInfo = arguments[index].data();
            }
        }
    }

    bool load() {
        std::wstring path(32768, L'\0');
        DWORD length = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path.data(),
                                          static_cast<DWORD>(path.size()));
        if (!length || length >= path.size()) return false;
        path.resize(length);
        const fs::path module(path);
        std::error_code ec;
        fs::path manifest = module.parent_path().parent_path().parent_path() / "android" / "manifest.json";
        if (!fs::is_regular_file(manifest, ec) || ec) {
            manifest = module.parent_path().parent_path() / "android" / module.stem() / "manifest.json";
        }
        std::ifstream file(manifest, std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        if (size <= 0 || size > 8 * 1024 * 1024) return false;
        std::string bytes(static_cast<size_t>(size), '\0');
        if (!file.seekg(0).read(bytes.data(), size)) return false;
        document.reset(yyjson_read(bytes.data(), bytes.size(), 0));
        auto* root = yyjson_doc_get_root(document.get());
        if (number(root, "format") != 1) return false;
        const std::string id = field(root, "id");
        if (id.empty() || (id[0] >= '0' && id[0] <= '9') ||
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos ||
            _wcsicmp(module.stem().c_str(), fs::path(id).c_str()) != 0) return false;
        const std::string_view guid = field(root, "guid");
        if (guid.size() != 32 || guid.find_first_not_of("0123456789abcdef") != std::string_view::npos)
            return false;
        info.m_dwLibFormatVer = abi::lib_format_ver;
        info.m_szGuid = guid.data();
        info.m_nMajorVersion = number(root, "major");
        info.m_nMinorVersion = number(root, "minor");
        info.m_nRqSysMajorVer = abi::kOpenEasySystemMajorVer;
        info.m_nRqSysKrnlLibMajorVer = 1;
        info.m_szName = field(root, "name");
        if (info.m_nMajorVersion < 1 || info.m_nMinorVersion < 0 || !*info.m_szName) return false;
        info.m_nLanguage = abi::lang::utf8;
        info.m_szExplain = field(root, "description");
        info.m_szAuthor = field(root, "author");
        info.m_dwState = abi::lib_os(abi::OsFlag::Android);
        info.m_nCategoryCount = 1;
        info.m_szzCategory = "安卓命令\0";
        info.m_pfnNotify = &notify;

        auto* items = yyjson_obj_get(root, "commands");
        auto* objects = yyjson_obj_get(root, "types");
        if (objects && !yyjson_is_arr(objects)) return false;
        const auto declared = yyjson_arr_size(items);
        const size_t n = declared + 3 * yyjson_arr_size(objects);
        if (!declared || n > 65535) return false;
        commands.resize(n);
        arguments.resize(n);
        symbols.resize(n);
        symbolNames.resize(n);
        const auto prefix = "easy_java_" + id + "_";
        notifyName = prefix + "notify";
        size_t index, count;
        yyjson_val* item;
        types.resize(yyjson_arr_size(objects));
        members.resize(types.size());
        yyjson_arr_foreach(objects, index, count, item) {
            if (!read_type(item, index)) return false;
        }
        yyjson_arr_foreach(items, index, count, item) {
            if (!read_command(item, index)) return false;
        }
        for (size_t type = 0; type < types.size(); ++type) {
            add_lifecycle(type, declared + 3 * type);
            if (!members[type].finish(types[type])) return false;
        }
        for (index = 0; index < n; ++index) {
            symbols[index] = prefix + std::to_string(index);
            symbolNames[index] = symbols[index].c_str();
        }
        info.m_nDataTypeCount = static_cast<int32_t>(types.size());
        info.m_pDataType = types.data();
        info.m_nCmdCount = static_cast<int32_t>(n);
        info.m_pBeginCmdInfo = commands.data();
        return true;
    }
};

Metadata* metadata() noexcept {
    // Loading is deferred until GetNewInf, outside the Windows loader lock.
    static auto instance = []() noexcept -> std::unique_ptr<Metadata> {
        try {
            auto data = std::make_unique<Metadata>();
            if (data->load()) return data;
        } catch (...) {
            // A failed installation or allocation must not unwind into the FNE host.
        }
        return nullptr;
    }();
    return instance.get();
}

abi::notify_ret_t __stdcall notify(abi::NotifyLib message, abi::notify_param_t, abi::notify_param_t) {
    auto* data = metadata();
    if (!data) return abi::nr_err;
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
    case abi::NotifyLib::GetDependentLibs:
        return abi::nr_ok;
    case abi::NotifyLib::GetCmdFuncNames:
        return abi::NotifyPtr(data->symbolNames.data());
    case abi::NotifyLib::GetNotifyLibFuncName:
        return abi::NotifyPtr(data->notifyName.c_str());
    default:
        return abi::nr_err;
    }
}
} // namespace

#ifdef _M_IX86
#pragma comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0")
#else
#pragma comment(linker, "/EXPORT:GetNewInf")
#endif
extern "C" const abi::lib_info* __stdcall GetNewInf() {
    auto* data = metadata();
    return data ? &data->info : nullptr;
}
