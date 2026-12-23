#include "driver/pe_link_utils.hpp"
#include "easyc/util/text.hpp"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace easyc::codegen {
namespace {
namespace fs = std::filesystem;

edk::bytes readFileBytes(const fs::path &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f.tellg();
    if (!f || size < 0) return {};
    edk::bytes out(static_cast<size_t>(size), 0);
    f.seekg(0);
    if (size && !f.read(reinterpret_cast<char *>(out.mutable_data()), size))
        return {};
    return out;
}

uint16_t rd16(const edk::bytes &b, size_t at) {
    uint16_t v = 0;
    std::memcpy(&v, b.data() + at, sizeof(v));
    return v;
}

uint32_t rd32(const edk::bytes &b, size_t at) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + at, sizeof(v));
    return v;
}

void appendU16(edk::bytes &b, uint16_t v) {
    unsigned char raw[2];
    std::memcpy(raw, &v, sizeof(v));
    b.insert(b.end(), raw, raw + sizeof(raw));
}

void appendU32(edk::bytes &b, uint32_t v) {
    unsigned char raw[4];
    std::memcpy(raw, &v, sizeof(v));
    b.insert(b.end(), raw, raw + sizeof(raw));
}

void pad4(edk::bytes &b) {
    while (b.size() & 3u) b.push_back(0);
}

struct ResEntry {
    uint32_t typeId = 0;
    std::string typeStr;
    uint32_t nameId = 0;
    std::string nameStr;
    uint16_t memFlags = 0;
    uint16_t languageId = 0;
    uint32_t version = 0;
    edk::bytes data;
};

std::string typeKey(const ResEntry &e) {
    return !e.typeStr.empty() ? ("s:" + e.typeStr) : ("i:" + std::to_string(e.typeId));
}

std::string nameKey(const ResEntry &e) {
    return !e.nameStr.empty() ? ("s:" + e.nameStr) : ("i:" + std::to_string(e.nameId));
}

bool parseResFile(const fs::path &path, std::vector<ResEntry> &out) {
    const edk::bytes b = readFileBytes(path);
    size_t off = 0;
    while (off + 32 <= b.size()) {
        const uint32_t dataSize = rd32(b, off);
        const uint32_t headerSize = rd32(b, off + 4);
        if (headerSize < 32 || headerSize > b.size() - off || dataSize > b.size() - off - headerSize)
            break;
        size_t pos = off + 8;
        const size_t headerEnd = off + headerSize;
        auto readField = [&](uint32_t &idOut, std::string &strOut) -> bool {
            if (pos + 2 > headerEnd) return false;
            const uint16_t w = rd16(b, pos);
            if (w == 0xFFFF) {
                if (pos + 4 > headerEnd) return false;
                idOut = rd16(b, pos + 2);
                pos += 4;
                return true;
            }
            const size_t start = pos;
            while (pos + 2 <= headerEnd && rd16(b, pos) != 0) pos += 2;
            if (pos + 2 > headerEnd) return false;
            std::string s;
            for (size_t i = start; i < pos; i += 2)
                s.push_back(static_cast<char>(rd16(b, i) & 0xFF));
            pos += 2;
            strOut = std::move(s);
            return true;
        };
        ResEntry e;
        if (!readField(e.typeId, e.typeStr) || !readField(e.nameId, e.nameStr))
            break;
        if (pos + 16 > headerEnd) break;
        e.memFlags = rd16(b, pos + 4);
        e.languageId = rd16(b, pos + 6);
        e.version = rd32(b, pos + 8);
        e.data.assign(b.data() + off + headerSize, dataSize);
        if (!(e.typeId == 0 && e.nameId == 0 && e.typeStr.empty() && e.nameStr.empty()))
            out.push_back(std::move(e));
        off += headerSize + dataSize;
        off = (off + 3u) & ~size_t{3};
    }
    return true;
}

void patchIconOrCursorGroup(edk::bytes &data, const std::map<uint32_t, uint32_t> &mapping) {
    if (data.size() < 6) return;
    const uint32_t count = rd16(data, 4);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = 6 + static_cast<size_t>(i) * 14 + 12;
        if (at + 2 > data.size()) break;
        const uint16_t oldId = rd16(data, at);
        if (auto it = mapping.find(oldId); it != mapping.end()) {
            const uint16_t mapped = static_cast<uint16_t>(it->second);
            std::memcpy(data.mutable_data() + at, &mapped, sizeof(mapped));
        }
    }
}

std::vector<ResEntry> mergeResourceEntries(const std::vector<ResEntry> &existing,
                                           const std::vector<ResEntry> &incoming) {
    std::vector<ResEntry> libIcons, appIcons, libCursors, appCursors;
    for (const auto &e : incoming) {
        if (e.typeStr.empty() && e.typeId == 3) libIcons.push_back(e);
        if (e.typeStr.empty() && e.typeId == 1) libCursors.push_back(e);
    }
    for (const auto &e : existing) {
        if (e.typeStr.empty() && e.typeId == 3) appIcons.push_back(e);
        if (e.typeStr.empty() && e.typeId == 1) appCursors.push_back(e);
    }

    std::map<uint32_t, uint32_t> libIconMap, appIconMap, libCursorMap, appCursorMap;
    for (size_t i = 0; i < libIcons.size(); ++i)
        libIconMap[libIcons[i].nameId] = static_cast<uint32_t>(i + 1);
    for (size_t i = 0; i < appIcons.size(); ++i)
        appIconMap[appIcons[i].nameId] = static_cast<uint32_t>(libIcons.size() + i + 1);
    for (size_t i = 0; i < libCursors.size(); ++i)
        libCursorMap[libCursors[i].nameId] = static_cast<uint32_t>(i + 1);
    for (size_t i = 0; i < appCursors.size(); ++i)
        appCursorMap[appCursors[i].nameId] = static_cast<uint32_t>(libCursors.size() + i + 1);

    std::map<std::string, bool> seen;
    std::vector<ResEntry> merged;
    merged.reserve(existing.size() + incoming.size());

    auto addSide = [&](const std::vector<ResEntry> &side,
                       const std::map<uint32_t, uint32_t> &iconMap,
                       const std::map<uint32_t, uint32_t> &cursorMap) {
        for (auto e : side) {
            if (!e.typeStr.empty() || (e.typeId != 1 && e.typeId != 3)) {
                if (e.typeStr.empty() && e.typeId == 14) patchIconOrCursorGroup(e.data, iconMap);
                if (e.typeStr.empty() && e.typeId == 12) patchIconOrCursorGroup(e.data, cursorMap);
                const std::string key = typeKey(e) + "|" + nameKey(e);
                if (seen.contains(key)) continue;
                seen[key] = true;
                merged.push_back(std::move(e));
            } else {
                const auto &idMap = (e.typeId == 3) ? iconMap : cursorMap;
                if (auto it = idMap.find(e.nameId); it != idMap.end()) {
                    e.nameId = it->second;
                    e.nameStr.clear();
                    merged.push_back(std::move(e));
                }
            }
        }
    };

    // 支持库资源优先写入（图标/光标按源位置重编号），随后写入应用自身资源。
    addSide(incoming, libIconMap, libCursorMap);
    addSide(existing, appIconMap, appCursorMap);
    return merged;
}

edk::bytes serializeResFile(const std::vector<ResEntry> &entries) {
    edk::bytes out;
    // 32 字节标准前置空资源头。
    appendU32(out, 0);
    appendU32(out, 32);
    appendU32(out, 0x0000FFFFu);
    appendU32(out, 0x0000FFFFu);
    for (int i = 0; i < 4; ++i) appendU32(out, 0);

    for (const auto &e : entries) {
        edk::bytes head;
        appendU32(head, static_cast<uint32_t>(e.data.size()));
        appendU32(head, 0); // headerSize 占位
        if (!e.typeStr.empty()) {
            for (char c : e.typeStr) appendU16(head, static_cast<uint16_t>(static_cast<unsigned char>(c)));
            appendU16(head, 0);
        } else {
            appendU32(head, (e.typeId << 16) | 0xFFFFu);
        }
        if (!e.nameStr.empty()) {
            for (char c : e.nameStr) appendU16(head, static_cast<uint16_t>(static_cast<unsigned char>(c)));
            appendU16(head, 0);
        } else {
            appendU32(head, (e.nameId << 16) | 0xFFFFu);
        }
        appendU32(head, 0);          // DataVersion
        appendU16(head, e.memFlags); // MemoryFlags
        appendU16(head, e.languageId);
        appendU32(head, e.version);
        appendU32(head, 0);          // Characteristics
        pad4(head);
        const uint32_t headerSize = static_cast<uint32_t>(head.size());
        std::memcpy(head.mutable_data() + 4, &headerSize, sizeof(headerSize));
        out.append(head);
        out.append(e.data);
        pad4(out);
    }
    return out;
}

std::string trimAscii(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

std::string unquote(std::string s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        return s.substr(1, s.size() - 2);
    return s;
}

bool isYes(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s == "yes" || s == "1" || s == "true";
}

std::wstring decodeIniTextToWide(const std::string &text) {
    if (text.empty()) return {};
    int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                      static_cast<int>(text.size()), nullptr, 0);
    UINT cp = CP_UTF8;
    if (wideLen <= 0) {
        cp = CP_ACP;
        wideLen = MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    }
    if (wideLen <= 0) return {};
    std::wstring out(static_cast<size_t>(wideLen), L'\0');
    MultiByteToWideChar(cp, 0, text.data(), static_cast<int>(text.size()), out.data(), wideLen);
    return out;
}

} // namespace

edk::bytes BuildAppResourceFile(const edk::bytes &icon,
                                  const edk::bytes &manifest,
                                  const std::vector<fs::path> &libraryResFiles) {
    if (icon.size() < 6)
        throw std::runtime_error("invalid application icon data");
    const uint16_t count = rd16(icon, 4);
    if (6 + static_cast<size_t>(count) * 16 > icon.size())
        throw std::runtime_error("truncated application icon directory");

    std::vector<ResEntry> appEntries;
    appEntries.reserve(static_cast<size_t>(count) + 2);

    edk::bytes group;
    appendU16(group, 0);
    appendU16(group, 1);
    appendU16(group, count);

    for (uint16_t i = 0; i < count; ++i) {
        const size_t dirOff = 6 + static_cast<size_t>(i) * 16;
        const uint8_t w = icon[dirOff + 0];
        const uint8_t h = icon[dirOff + 1];
        const uint8_t colors = icon[dirOff + 2];
        const uint8_t reserved = icon[dirOff + 3];
        const uint16_t planes = rd16(icon, dirOff + 4);
        const uint16_t bpp = rd16(icon, dirOff + 6);
        const uint32_t size = rd32(icon, dirOff + 8);
        const uint32_t offs = rd32(icon, dirOff + 12);
        if (offs > icon.size() || size > icon.size() - offs)
            throw std::runtime_error("corrupt application icon image entry");

        ResEntry iconEntry;
        iconEntry.typeId = 3; // RT_ICON
        iconEntry.nameId = static_cast<uint32_t>(i + 1);
        iconEntry.data.assign(icon.data() + offs, size);
        appEntries.push_back(std::move(iconEntry));

        group.push_back(w);
        group.push_back(h);
        group.push_back(colors);
        group.push_back(reserved);
        appendU16(group, planes);
        appendU16(group, bpp);
        appendU32(group, size);
        appendU16(group, static_cast<uint16_t>(i + 1));
    }

    ResEntry groupEntry;
    groupEntry.typeId = 14; // RT_GROUP_ICON
    groupEntry.nameStr = "DEFAULT_ICON";
    groupEntry.data = std::move(group);
    appEntries.push_back(std::move(groupEntry));

    if (!manifest.empty()) {
        ResEntry manifestEntry;
        manifestEntry.typeId = 24; // RT_MANIFEST
        manifestEntry.nameId = 1;
        manifestEntry.data = manifest;
        appEntries.push_back(std::move(manifestEntry));
    }

    if (libraryResFiles.empty())
        return serializeResFile(appEntries);

    std::vector<ResEntry> incoming;
    for (const auto &resPath : libraryResFiles)
        parseResFile(resPath, incoming);

    const auto merged = mergeResourceEntries(appEntries, incoming);
    return serializeResFile(merged);
}

void FixDllExportNames(edk::bytes &peImage,
                       const std::map<std::string, std::string> &aliases) {
    if (aliases.empty()) return;
    if (peImage.size() < 0x100 || peImage[0] != 'M' || peImage[1] != 'Z')
        throw std::runtime_error("DLL export fix: invalid PE header");

    const uint32_t nt = rd32(peImage, 0x3C);
    if (nt + 24 > peImage.size() || std::memcmp(peImage.data() + nt, "PE\0\0", 4) != 0)
        throw std::runtime_error("DLL export fix: invalid NT header");

    const uint16_t nsec = rd16(peImage, nt + 6);
    const uint16_t optsz = rd16(peImage, nt + 20);
    const size_t opt = static_cast<size_t>(nt) + 24;
    if (opt + optsz + static_cast<size_t>(nsec) * 40 > peImage.size())
        throw std::runtime_error("DLL export fix: truncated PE section headers");

    const uint16_t magic = rd16(peImage, opt);
    const size_t dd = opt + (magic == 0x20B ? 112 : 96);
    const size_t sh = opt + optsz;
    if (dd + 8 > peImage.size())
        throw std::runtime_error("DLL export fix: missing data directory");

    struct Section {
        uint32_t va, vsize, rawsize, rawptr;
    };
    std::vector<Section> secs;
    secs.reserve(nsec);
    for (uint16_t i = 0; i < nsec; ++i) {
        const size_t o = sh + static_cast<size_t>(i) * 40;
        secs.push_back({rd32(peImage, o + 12), rd32(peImage, o + 8),
                        rd32(peImage, o + 16), rd32(peImage, o + 20)});
    }

    auto rvaToOffset = [&](uint32_t rva) -> size_t {
        for (const auto &s : secs) {
            const uint32_t span = std::max(s.vsize, s.rawsize);
            if (rva >= s.va && rva < s.va + span)
                return static_cast<size_t>(s.rawptr) + (rva - s.va);
        }
        return 0;
    };

    const uint32_t expRva = rd32(peImage, dd);
    if (!expRva)
        throw std::runtime_error("DLL export fix: linked image has no export directory");

    const size_t expOff = rvaToOffset(expRva);
    if (!expOff || expOff + 40 > peImage.size())
        throw std::runtime_error("DLL export fix: invalid export directory RVA");

    const uint32_t numNames = rd32(peImage, expOff + 24);
    const size_t namesOff = rvaToOffset(rd32(peImage, expOff + 32));
    const size_t ordinalsOff = rvaToOffset(rd32(peImage, expOff + 36));
    if (!namesOff || !ordinalsOff ||
        namesOff + static_cast<size_t>(numNames) * 4 > peImage.size() ||
        ordinalsOff + static_cast<size_t>(numNames) * 2 > peImage.size())
        throw std::runtime_error("DLL export fix: invalid export name/ordinal table");

    std::vector<std::pair<uint32_t, uint16_t>> table;
    table.reserve(numNames);
    size_t changed = 0;
    for (uint32_t i = 0; i < numNames; ++i) {
        const uint32_t nameRva = rd32(peImage, namesOff + static_cast<size_t>(i) * 4);
        const size_t off = rvaToOffset(nameRva);
        if (!off || off >= peImage.size()) continue;
        char *name = reinterpret_cast<char *>(peImage.mutable_data() + off);
        const size_t maxLen = peImage.size() - off;
        const size_t len = strnlen(name, maxLen);
        if (len == maxLen)
            throw std::runtime_error("DLL export fix: unterminated export name");
        table.emplace_back(nameRva, rd16(peImage, ordinalsOff + static_cast<size_t>(i) * 2));
        if (auto it = aliases.find(std::string(name, len)); it != aliases.end()) {
            const std::string &plain = it->second;
            if (plain.empty() || plain.size() > len)
                throw std::runtime_error("DLL export fix: alias exceeds reserved placeholder length");
            std::memset(name, 0, len + 1);
            std::memcpy(name, plain.data(), plain.size());
            ++changed;
        }
    }
    if (changed < aliases.size() || table.size() != numNames)
        throw std::runtime_error("DLL export fix: incomplete export name rewrite");

    // GetProcAddress 二分查找导出名表，需要按字节序重排并保持与序号表一一对应。
    std::sort(table.begin(), table.end(), [&](const auto &a, const auto &b) {
        return std::strcmp(reinterpret_cast<const char *>(peImage.data() + rvaToOffset(a.first)),
                           reinterpret_cast<const char *>(peImage.data() + rvaToOffset(b.first))) < 0;
    });
    for (uint32_t i = 0; i < numNames; ++i) {
        const char *current = reinterpret_cast<const char *>(peImage.data() + rvaToOffset(table[i].first));
        if (i && std::strcmp(current,
                             reinterpret_cast<const char *>(peImage.data() + rvaToOffset(table[i - 1].first))) == 0)
            throw std::runtime_error(std::string("duplicate DLL export: ") + current);
        std::memcpy(peImage.mutable_data() + namesOff + static_cast<size_t>(i) * 4, &table[i].first, 4);
        std::memcpy(peImage.mutable_data() + ordinalsOff + static_cast<size_t>(i) * 2, &table[i].second, 2);
    }
}

bool LoadLinkIni(const fs::path &path, LinkIni &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out = LinkIni{};
    for (std::string line; std::getline(f, line);) {
        line = trimAscii(std::move(line));
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[')
            continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trimAscii(line.substr(0, eq));
        std::string val = trimAscii(line.substr(eq + 1));
        std::string lower = key;
        for (char &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (lower == "linker_type") out.linkerType = val;
        else if (lower == "linker") out.linker = unquote(std::move(val));
        else if (lower == "output_file") out.outputFile = unquote(std::move(val));
        else if (lower == "extra_args") out.extraArgs = val;
        else if (lower == "show_warning") out.showWarning = isYes(val);
        else if (lower == "show_command_line") out.showCommandLine = isYes(val);
        else if (lower == "retain_intermediate_files") out.retainIntermediates = isYes(val);
        else if (lower == "stop_if_too_many_errors") out.stopIfTooManyErrors = isYes(val);
        else if (lower.starts_with("post_link_action")) {
            const int idx = std::atoi(key.c_str() + 16);
            if (idx > 0 && idx <= 100) out.postActions[idx] = val;
        }
    }
    return true;
}

std::string ExpandLinkMacros(const std::string &in,
                             const fs::path &targetPath,
                             const fs::path &installRoot) {
    const std::string fullPath = text::WideToUtf8(targetPath.wstring());
    const std::string dir = text::WideToUtf8(targetPath.parent_path().wstring());
    const std::string fileName = text::WideToUtf8(targetPath.filename().wstring());
    const std::string base = text::WideToUtf8(targetPath.stem().wstring());
    std::string ext = text::WideToUtf8(targetPath.extension().wstring());
    if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);

    wchar_t sysDirW[MAX_PATH] = {};
    GetSystemDirectoryW(sysDirW, MAX_PATH);
    std::string sysDir = text::WideToUtf8(sysDirW);

    wchar_t tmpDirW[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmpDirW);
    std::string tmpDir = text::WideToUtf8(tmpDirW);
    if (!tmpDir.empty() && tmpDir.back() == '\\') tmpDir.pop_back();

    const std::string home = text::WideToUtf8(installRoot.wstring());
    const std::string tool = text::WideToUtf8((installRoot / L"tools").wstring());

    struct Macro {
        const char *name;
        std::string value;
    };
    const std::vector<Macro> macros = {
        {"$(TARGET)", "\"" + fullPath + "\""},
        {"$(TARGET_FILE)", "\"" + fullPath + "\""},
        {"$(TARGET_NON_QUOTED)", fullPath},
        {"$(TARGET_DIR)", dir},
        {"$(TARGET_FILE_NAME)", fileName},
        {"$(TARGET_FILE_BASE_NAME)", base},
        {"$(TARGET_FILE_EXT)", ext},
        {"$(OS_SYSTEM)", sysDir},
        {"$(OS_TEMP)", tmpDir},
        {"$(E_HOME)", home},
        {"$(E_TOOLS)", tool},
        {"$(ECHO)", "\"" + tool + "\\echo.exe\""},
        {"$(START)", "\"" + tool + "\\start.exe\""},
        {"$(CMD_ECHO)", "cmd.exe /c echo"},
        {"$(CMD_START)", "cmd.exe /c start \"\""},
    };

    std::string out;
    out.reserve(in.size() + 64);
    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == '$' && i + 1 < in.size() && in[i + 1] == '$') {
            out.push_back('$');
            i += 2;
            continue;
        }
        bool matched = false;
        if (in[i] == '$' && i + 1 < in.size() && in[i + 1] == '(') {
            for (const auto &m : macros) {
                const size_t len = std::strlen(m.name);
                if (in.compare(i, len, m.name) == 0) {
                    out += m.value;
                    i += len;
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) out.push_back(in[i++]);
    }
    return out;
}

bool RunPostLinkAction(const std::string &commandLine) {
    std::wstring cmd = decodeIniTextToWide(commandLine);
    if (cmd.empty()) return true;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        std::cerr << "post_link_action failed to start: " << commandLine
                  << " (err " << GetLastError() << ")\n";
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

} // namespace easyc::codegen
