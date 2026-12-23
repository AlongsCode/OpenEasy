#include "library.hpp"
#include "provider.hpp"
#include <memory>
#include <stdexcept>

namespace wnet {
const Api& system_api() noexcept {
    static const Api api{};
    return api;
}

namespace {
using Value = abi::mdata_inf;

// The FNE ABI is UTF-8, even when the embedding process uses a legacy ACP.
std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    // Convert directly into the destination so a password has no intermediate copy.
    std::wstring out(text.size(), L'\0');
    const auto n = static_cast<int>(text.size());
    int used = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, out.data(), n);
    if (!used) throw std::invalid_argument("invalid UTF-8");
    out.resize(used);
    return out;
}

std::string utf8(std::wstring_view text) {
    return edk::text::u16_to_u8(edk::os::os_string_to_u16(text));
}

struct Arguments {
    Value* data;
    int count;
    // The original member ABI reserves slot 0 for the stateless receiver.
    bool has(int i) const { return data && i < count && data[i].m_dtDataType != abi::sdt_null; }
    bool flag(int i, bool fallback) const { return has(i) ? data[i].m_bool != 0 : fallback; }
    std::wstring text(int i) const {
        return has(i) && data[i].m_pText ? wide(data[i].m_pText) : std::wstring{};
    }
    HWND owner(int i) const {
        if (!has(i)) return GetDesktopWindow();
        auto& v = data[i];
        if (v.m_dtDataType == abi::sdt_int) return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(v.m_uint));
        return reinterpret_cast<HWND>(v.m_uintptr);
    }
};

// Capture the provider's status before any EDK allocation can overwrite it.
// Errors belong to the calling thread, as with the original GetLastError.
struct Error {
    DWORD code = NO_ERROR;
    wchar_t detail[512]{};
};
thread_local Error last;

void remember(const Api& api, DWORD code) {
    last.code = code;
    last.detail[0] = 0;
    if (code == ERROR_EXTENDED_ERROR) {
        DWORD provider_code{};
        wchar_t name[256]{};
        if (api.extended_error(&provider_code, last.detail, std::size(last.detail), name, std::size(name)) != NO_ERROR)
            last.detail[0] = 0;
    }
    SetLastError(code);
}

std::string error_text() {
    if (!last.code) return {};
    if (last.detail[0]) return utf8(last.detail);
    wchar_t text[1024]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, last.code, 0, text, std::size(text), nullptr);
    return utf8(text);
}

void return_text(Value& out, const std::wstring_view value) {
    if (value.empty()) return;
    out.m_pText = edk::host::clone_text(utf8(value));
    if (!out.m_pText) throw std::bad_alloc{};
}

// Use the size units of the API in question (wide characters or bytes).
template<class T, class Query>
DWORD sized_query(std::vector<T>& buf, Query query) {
    for (;;) {
        DWORD size = static_cast<DWORD>(buf.size());
        DWORD rc = query(buf.data(), &size);
        if (rc != ERROR_MORE_DATA || size <= buf.size()) return rc;
        buf.resize(size);
    }
}

struct Resources {
    std::vector<std::string> names;
    std::vector<std::int32_t> types;
    bool servers;
    bool need_types;
    DWORD type;

    // Only the Windows network provider supplies entries. No IP probes.
    DWORD browse(const Api& api, NETRESOURCEW* parent = nullptr, unsigned depth = 0) {
        if (depth >= 64) return ERROR_INVALID_DATA;
        HANDLE handle{};
        DWORD rc = api.open(RESOURCE_GLOBALNET, type, 0, parent, &handle);
        if (rc != NO_ERROR) return rc;
        struct Close {
            const Api& api;
            HANDLE handle;
            ~Close() { api.close(handle); }
        } guard{api, handle};

        std::vector<std::byte> data(16 * 1024);
        DWORD partial = NO_ERROR;
        for (;;) {
            DWORD count{};
            rc = sized_query(data, [&](void* dst, DWORD* bytes) {
                count = MAXDWORD;
                return api.next(handle, &count, dst, bytes);
            });
            if (rc == ERROR_NO_MORE_ITEMS || (rc == NO_ERROR && !count)) return partial;
            if (rc != NO_ERROR) return rc;
            if (count > data.size() / sizeof(NETRESOURCEW)) return ERROR_INVALID_DATA;
            auto* entries = reinterpret_cast<NETRESOURCEW*>(data.data());
            for (DWORD i = 0; i < count; ++i) {
                auto& item = entries[i];
                const bool connectable = (item.dwUsage & RESOURCEUSAGE_CONNECTABLE) != 0;
                const bool match = servers ? item.dwDisplayType == RESOURCEDISPLAYTYPE_SERVER
                                            : connectable && (!type || type == item.dwType);
                if (match && item.lpRemoteName) {
                    names.push_back(utf8(item.lpRemoteName));
                    if (need_types) types.push_back(static_cast<std::int32_t>(item.dwType));
                }
                if (!connectable && (item.dwUsage & RESOURCEUSAGE_CONTAINER)) {
                    auto status = browse(api, &item, depth + 1);
                    if (status != NO_ERROR) partial = status;
                }
            }
        }
    }
};

void free_array(void* p, abi::data_type_t type) {
    if (p) edk::host::notify(abi::NotifySys::NrsFreeAry, type,
                             reinterpret_cast<abi::notify_param_t>(p));
}

DWORD list(const Api& api, Arguments args, bool servers, Value& result) {
    int idx = servers ? 1 : 2;
    void** names = args.has(idx) ? args.data[idx].m_ppAryData : nullptr;
    void** kinds = !servers && args.has(3) ? args.data[3].m_ppAryData : nullptr;
    if (!names || names == kinds) return ERROR_INVALID_PARAMETER;
    DWORD type = !servers && args.has(1) ? args.data[1].m_uint : RESOURCETYPE_ANY;
    Resources resources{{}, {}, servers, kinds != nullptr, type};
    DWORD status = resources.browse(api);
    auto* paths = edk::make_text_ary(resources.names);
    if (!paths) return ERROR_NOT_ENOUGH_MEMORY;
    auto* types = kinds ? edk::make_int_ary(resources.types) : nullptr;
    if (kinds && !types) {
        free_array(paths, abi::sdt_text);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    // Publish both arrays only after all host allocations succeed.
    free_array(std::exchange(*names, paths), abi::sdt_text);
    if (kinds) free_array(std::exchange(*kinds, types), abi::sdt_int);
    result.m_int = static_cast<int>(resources.names.size());
    return status;
}

DWORD speed(const Api& api, Arguments args, Value& result) {
    auto path = args.text(1);
    NETRESOURCEW resource{};
    if (path.starts_with(L"\\\\")) resource.lpRemoteName = path.data();
    else resource.lpLocalName = path.data();
    NETCONNECTINFOSTRUCT perf{};
    perf.cbStructure = sizeof(perf);
    DWORD status = api.performance(&resource, &perf);
    // The Win32 library zero-extends a DWORD into an Easy int64, even on error.
    result.m_int64 = status == NO_ERROR ? perf.dwSpeed : MAXDWORD;
    return status;
}

DWORD map(const Api& api, Arguments args, Value& result) {
    auto remote = args.text(1);
    auto local = args.text(2);
    NETRESOURCEW target{};
    target.lpRemoteName = remote.data();
    std::vector<std::byte> info(1024);
    wchar_t* tail{};
    auto status = sized_query(info, [&](void* buf, DWORD* size) {
        return api.info(&target, buf, size, &tail);
    });
    if (status != NO_ERROR) return status;
    auto* resource = reinterpret_cast<NETRESOURCEW*>(info.data());
    target.dwType = resource->dwType;
    target.lpProvider = resource->lpProvider;
    if (!local.empty()) target.lpLocalName = local.data();

    const DWORD flags = CONNECT_REDIRECT | (args.flag(5, true) ? CONNECT_INTERACTIVE : 0)
                        | (args.flag(6, true) ? CONNECT_UPDATE_PROFILE : 0);
    wchar_t access[256]{};
    DWORD size = std::size(access), assigned = 0;
    auto user = args.text(3);
    auto password = args.text(4);
    status = api.connect(nullptr, &target, args.has(4) ? password.c_str() : nullptr,
                         args.has(3) ? user.c_str() : nullptr, flags, access, &size, &assigned);
    SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
    if (status == NO_ERROR) {
        if (!local.empty()) return_text(result, local);
        else if (assigned & CONNECT_LOCALDRIVE) return_text(result, access);
    }
    return status;
}

DWORD map_dialog(const Api& api, Arguments args, Value& result) {
    auto path = args.text(1);
    NETRESOURCEW resource{};
    resource.dwType = RESOURCETYPE_DISK;
    if (!path.empty()) resource.lpRemoteName = path.data();
    CONNECTDLGSTRUCTW dlg{};
    dlg.cbStructure = sizeof(dlg);
    dlg.hwndOwner = args.owner(5);
    dlg.lpConnRes = &resource;
    if (args.flag(2, true)) dlg.dwFlags |= CONNDLG_USE_MRU;
    else if (!path.empty()) dlg.dwFlags |= CONNDLG_RO_PATH;
    if (!args.flag(3, true)) dlg.dwFlags |= CONNDLG_HIDE_BOX;
    dlg.dwFlags |= args.flag(4, true) ? CONNDLG_PERSIST : CONNDLG_NOT_PERSIST;
    DWORD status = api.map_dialog(&dlg);
    if (status == NO_ERROR && dlg.dwDevNum >= 1 && dlg.dwDevNum <= 26) {
        wchar_t drive[]{static_cast<wchar_t>(L'A' + dlg.dwDevNum - 1), L':', 0};
        return_text(result, drive);
    }
    return status == MAXDWORD ? ERROR_CANCELLED : status;
}

DWORD universal(const Api& api, Arguments args, Value& result) {
    auto path = args.text(1);
    if (!args.has(2) || !args.data[2].m_ppText) return ERROR_INVALID_PARAMETER;
    std::vector<std::byte> data(1024);
    DWORD rc = sized_query(data, [&](void* buf, DWORD* size) {
        return api.universal(path.c_str(), REMOTE_NAME_INFO_LEVEL, buf, size);
    });
    if (rc != NO_ERROR) return rc;
    auto* info = reinterpret_cast<REMOTE_NAME_INFOW*>(data.data());
    const wchar_t* parts[]{info->lpUniversalName, info->lpConnectionName, info->lpRemainingPath};
    using Text = std::unique_ptr<char, decltype(&edk::host::free)>;
    Text copies[]{{nullptr, edk::host::free}, {nullptr, edk::host::free}, {nullptr, edk::host::free}};
    for (int i = 0; i < 3; ++i) {
        if (!args.has(i + 2) || !args.data[i + 2].m_ppText || !parts[i] || !parts[i][0]) continue;
        copies[i].reset(edk::host::clone_text(utf8(parts[i])));
        if (!copies[i]) return ERROR_NOT_ENOUGH_MEMORY;
    }
    for (int i = 0; i < 3; ++i) {
        if (args.has(i + 2) && args.data[i + 2].m_ppText)
            edk::host::free(std::exchange(*args.data[i + 2].m_ppText, copies[i].release()));
    }
    result.m_bool = 1;
    return NO_ERROR;
}

DWORD run(const Api& api, Command command, Arguments args, Value& result) {
    switch (command) {
    case Command::Shared: return list(api, args, false, result);
    case Command::Servers: return list(api, args, true, result);
    case Command::Speed: return speed(api, args, result);
    case Command::Map: return map(api, args, result);
    case Command::Cancel: {
        auto local = args.text(1);
        auto rc = api.cancel(local.c_str(), args.flag(2, true) ? CONNECT_UPDATE_PROFILE : 0, args.flag(3, false));
        result.m_bool = rc == NO_ERROR;
        return rc;
    }
    case Command::Universal: return universal(api, args, result);
    case Command::MapDialog: return map_dialog(api, args, result);
    case Command::DisconnectDialog: {
        auto rc = api.disconnect_dialog(args.owner(1), RESOURCETYPE_DISK);
        return rc == MAXDWORD ? ERROR_CANCELLED : rc;
    }
    case Command::GetPath: {
        auto local = args.text(1);
        std::vector<wchar_t> name(256);
        auto rc = sized_query(name, [&](wchar_t* buf, DWORD* size) {
            return api.mapped(local.c_str(), buf, size);
        });
        if (rc == NO_ERROR) return_text(result, name.data());
        return rc;
    }
    default: return ERROR_INVALID_FUNCTION;
    }
}
} // namespace

void execute(const Api& api, Command command, Value* result, int argc, Value* args) noexcept {
    if (command == Command::Construct || command == Command::Destruct) return;
    Value discarded{};
    Value& out = result ? *result : discarded;
    out = {};
    try {
        if (command == Command::Error) {
            if (result && last.code) out.m_pText = edk::host::clone_text(error_text());
            return;
        }
        DWORD status = run(api, command, {args, argc}, out);
        remember(api, status);
        if (!result && (command == Command::Map || command == Command::MapDialog || command == Command::GetPath))
            edk::host::free(out.m_pText);
    } catch (const std::bad_alloc&) {
        remember(api, ERROR_NOT_ENOUGH_MEMORY);
    } catch (...) {
        remember(api, ERROR_INVALID_DATA);
    }
}
} // namespace wnet
