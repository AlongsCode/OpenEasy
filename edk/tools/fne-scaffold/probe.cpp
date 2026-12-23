#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "scaffold.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace fne_scaffold {
namespace {

std::size_t ReadableBytes(const void* pointer) {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    if (address < 0x10000 || address == abi::nr_err) return 0;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(pointer, &memory, sizeof(memory)) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return 0;
    const auto protection = memory.Protect & 0xff;
    if (protection == PAGE_EXECUTE) return 0;
    return memory.RegionSize - (address - reinterpret_cast<std::uintptr_t>(memory.BaseAddress));
}

template<class T>
std::span<const T> ReadArray(const T* pointer, std::size_t count) {
    if (!count || ReadableBytes(pointer) / sizeof(T) < count) return {};
    return {pointer, count};
}

std::string ReadCString(const char* pointer, std::size_t limit = 4096) {
    const auto count = std::min(ReadableBytes(pointer), limit);
    if (!count) return {};
    const auto* end = static_cast<const char*>(std::memchr(pointer, 0, count));
    return end ? std::string(pointer, end) : std::string{};
}

abi::notify_ret_t Query(const abi::lib_info& information, abi::NotifyLib request) {
    return information.m_pfnNotify ? information.m_pfnNotify(request, 0, 0) : abi::nr_err;
}

} // namespace

bool IsIdentifier(std::string_view name) {
    const auto letter = [](char value) {
        return ('a' <= value && value <= 'z') || ('A' <= value && value <= 'Z') || value == '_';
    };
    if (name.empty() || !letter(name.front()) ||
        !std::all_of(name.begin() + 1, name.end(), [&](char value) {
            return letter(value) || ('0' <= value && value <= '9');
        })) return false;

    constexpr std::string_view reserved[] = {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
        "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept",
        "const", "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await",
        "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast",
        "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto",
        "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
        "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
        "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static",
        "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local",
        "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
        "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq", "GetNewInf", "DllMain",
        "abi", "edk", "std"
    };
    return !name.starts_with("__") && std::find(std::begin(reserved), std::end(reserved), name) == std::end(reserved);
}

namespace {

// The loaded module already has RVAs mapped. Match addresses without following
// forwarded exports or asking the loader to resolve additional libraries.
using ExportNames = std::unordered_map<std::uintptr_t, std::string>;

ExportNames ReadExportNames(std::wstring_view source) {
    const auto native = std::filesystem::path(source).make_preferred();
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(native.c_str()));
    const auto dos = ReadArray(reinterpret_cast<const IMAGE_DOS_HEADER*>(base), 1);
    if (dos.empty() || dos[0].e_magic != IMAGE_DOS_SIGNATURE || dos[0].e_lfanew < 0 ||
        static_cast<std::size_t>(dos[0].e_lfanew) >= ReadableBytes(dos.data())) return {};
    const auto nt = ReadArray(reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos[0].e_lfanew), 1);
    if (nt.empty() || nt[0].Signature != IMAGE_NT_SIGNATURE ||
        nt[0].FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER) ||
        nt[0].OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) return {};

    const auto size = nt[0].OptionalHeader.SizeOfImage;
    const auto section = nt[0].OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (section.VirtualAddress == 0 || section.VirtualAddress >= size ||
        section.Size < sizeof(IMAGE_EXPORT_DIRECTORY) || section.Size > size - section.VirtualAddress) return {};
    const auto table = ReadArray(reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + section.VirtualAddress), 1);
    if (table.empty()) return {};
    const auto arrayAt = [base, size]<class T>(DWORD rva, DWORD count) -> std::span<const T> {
        if (rva == 0 || rva >= size || count > (size - rva) / sizeof(T)) return {};
        return ReadArray(reinterpret_cast<const T*>(base + rva), count);
    };
    const auto functions = arrayAt.operator()<DWORD>(table[0].AddressOfFunctions, table[0].NumberOfFunctions);
    const auto names = arrayAt.operator()<DWORD>(table[0].AddressOfNames, table[0].NumberOfNames);
    const auto ordinals = arrayAt.operator()<WORD>(table[0].AddressOfNameOrdinals, table[0].NumberOfNames);
    if (names.size() != ordinals.size()) return {};

    ExportNames result;
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (ordinals[index] >= functions.size() || names[index] >= size) continue;
        const auto rva = functions[ordinals[index]];
        if (rva == 0 || rva >= size ||
            (rva >= section.VirtualAddress && rva - section.VirtualAddress < section.Size)) continue;
        auto name = ReadCString(reinterpret_cast<const char*>(base + names[index]), size - names[index]);
        if (!name.empty()) result.try_emplace(base + rva, std::move(name));
    }
    return result;
}

template<class Function>
std::string ExportName(const ExportNames& exports, Function address) {
    const auto found = exports.find(reinterpret_cast<std::uintptr_t>(address));
    return found == exports.end() ? std::string{} : found->second;
}

std::string UniqueName(std::string base, std::unordered_set<std::string>& used,
                       const std::unordered_set<std::string>& reserved) {
    auto candidate = base;
    for (std::size_t suffix = 2; reserved.contains(candidate) || !used.insert(candidate).second; ++suffix) {
        candidate = base + "_" + std::to_string(suffix);
    }
    return candidate;
}

}  // namespace

Symbols ReadSymbols(const abi::lib_info& information, std::wstring_view source, std::string_view stem) {
    Symbols result;
    result.commands.resize(static_cast<std::size_t>(information.m_nCmdCount));
    result.original_notify = ReadCString(reinterpret_cast<const char*>(
        Query(information, abi::NotifyLib::GetNotifyLibFuncName)));
    const auto sdk_names = ReadArray(reinterpret_cast<const char* const*>(
        Query(information, abi::NotifyLib::GetCmdFuncNames)), result.commands.size());
    bool need_exports = result.original_notify.empty();
    for (std::size_t index = 0; index < result.commands.size(); ++index) {
        auto& command = result.commands[index];
        if (index < sdk_names.size()) command.original = ReadCString(sdk_names[index]);
        need_exports |= command.original.empty();
    }
    if (need_exports) {
        const auto exports = ReadExportNames(source);
        if (result.original_notify.empty()) result.original_notify = ExportName(exports, information.m_pfnNotify);
        const auto functions = ReadArray(information.m_pCmdsFunc, result.commands.size());
        for (std::size_t index = 0; index < functions.size(); ++index) {
            auto& command = result.commands[index];
            if (command.original.empty()) command.original = ExportName(exports, functions[index]);
        }
    }

    // Reserve all reported names before allocating fallbacks so a generated
    // name for an early slot cannot displace a later slot's SDK symbol.
    std::unordered_set<std::string> reserved;
    for (const auto& command : result.commands) {
        if (IsIdentifier(command.original)) reserved.insert(command.original);
    }
    std::unordered_set<std::string> used;
    const auto library_prefix = std::string(stem) + '_';
    const auto fallback_prefix = "edk_" + library_prefix;
    std::string_view notify_name = result.original_notify;
#ifndef _WIN64
    // PE exports may report the MSVC x86 stdcall decoration instead of the
    // SDK's source-level notification name.
    if (notify_name.starts_with('_') && notify_name.ends_with("@12")) {
        notify_name.remove_prefix(1);
        notify_name.remove_suffix(3);
    }
#endif
    if (IsIdentifier(notify_name)) {
        result.notify = notify_name;
        used.insert(result.notify);
    } else {
        result.notify = UniqueName(fallback_prefix + "ProcessNotifyLib", used, reserved);
    }
    for (std::size_t index = 0; index < result.commands.size(); ++index) {
        auto& command = result.commands[index];
        if (IsIdentifier(command.original) && used.insert(command.original).second) {
            command.function = command.original;
            continue;
        }

        auto english = ReadCString(information.m_pBeginCmdInfo[index].m_szEgName);
        if (IsIdentifier(english)) {
            if (english.starts_with(library_prefix) && english.size() > library_prefix.size())
                english.erase(0, library_prefix.size());
            command.function = UniqueName(library_prefix + english, used, reserved);
            command.english_fallback = std::move(english);
        } else {
            command.function = UniqueName(fallback_prefix + "cmd_" + std::to_string(index), used, reserved);
        }
    }
    return result;
}

std::string ReadDependentLibs(const abi::lib_info& information) {
    const auto* list = reinterpret_cast<const char*>(Query(information, abi::NotifyLib::GetDependentLibs));
    const auto count = std::min(ReadableBytes(list), std::size_t{1024 * 1024});
    if (!count || !list[0]) return {};
    for (std::size_t index = 1; index < count; ++index) {
        if (!list[index - 1] && !list[index]) return {list, index + 1};
    }
    return {};
}

}  // namespace fne_scaffold
