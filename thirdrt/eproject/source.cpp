#include "project.h"
#include "ec_core/ec_formatter.h"
#include <edk/os/win32/utf8.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace {
namespace core = easycore_ide::core;
namespace fs = std::filesystem;
namespace win = edk::os::win32;
namespace abi = edk::abi;
using namespace eobjparse;

bool fail(std::string message) {
    project_error(std::move(message));
    return false;
}

fs::path libraryDirectory(const std::string& dir) {
    fs::path path;
    if (dir.empty()) {
        std::wstring exe(32768, L'\0');
        DWORD size = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (!size || size >= exe.size()) return {};
        exe.resize(size);
        path = fs::path(exe).parent_path() / "lib" / (sizeof(void*) == 4 ? "win32" : "win64");
    } else {
        path = win::to_wide(dir);
    }
    std::error_code ec;
    return fs::canonical(path, ec);
}

// Never follow a path from the archive. The caller supplies a trusted FNE directory.
// Only the copied metadata outlives the DLL.
struct Library {
    std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> module{nullptr, FreeLibrary};
    const abi::lib_info* info = nullptr;

    bool load(const fs::path& home, std::string name, std::string_view guid, bool allowLegacyCore = false) {
        if (name.size() >= 4 &&
            (text::CaseInsensitiveEqualUtf8(name.substr(name.size() - 4), ".fne") ||
             text::CaseInsensitiveEqualUtf8(name.substr(name.size() - 4), ".fnl")))
            name.resize(name.size() - 4);
        auto lower = ec::core::to_lower_ascii(name);
        if (allowLegacyCore && lower == "krnl") {
            name.push_back('n');
            lower.push_back('n');
        }
        if (name.empty() || name.find_first_of("\\/:.*?\"<>|\r\n") != std::string::npos ||
            name.contains('\0') || guid.empty() ||
            (!allowLegacyCore &&
             (edk::runtime::from_stem(lower) == edk::runtime::CoreKind::Legacy ||
              edk::runtime::from_guid(guid) == edk::runtime::CoreKind::Legacy)))
            return fail("工程支持库文件名或标识无效：" + name);
        fs::path file;
        std::string resolved;
        for (const char* ext : {".fne", ".fnl"}) {
            std::string candidateName = name + ext;
            std::error_code ec;
            const auto candidate = fs::canonical(home / win::to_wide(candidateName), ec);
            if (!ec && candidate.parent_path() == home &&
                text::CaseInsensitiveEqualUtf8(win::from_wide(candidate.filename().native()), candidateName)) {
                file = candidate;
                resolved = std::move(candidateName);
                break;
            }
        }
        if (file.empty()) return fail("支持库目录中找不到 " + name + ".fne");
        module.reset(LoadLibraryExW(file.c_str(), nullptr,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
        if (!module) return fail("无法加载 " + resolved + "，错误码 " + std::to_string(GetLastError()));
        auto get = reinterpret_cast<abi::pfn_get_lib_info_t>(
            GetProcAddress(module.get(), abi::kFuncNameGetLibInfo));
        info = get ? get() : nullptr;
        if (!info || !info->m_szGuid ||
            (info->m_nCmdCount > 0 && !info->m_pBeginCmdInfo) ||
            (info->m_nDataTypeCount > 0 && !info->m_pDataType) ||
            !edk::runtime::same_id(guid, ec::core::to_lower_ascii(info->m_szGuid)))
            return fail("支持库缺少元数据或标识不符：" + resolved);
        return true;
    }
};

// Both providers retain the historical numbering. A reserved entry in ERT
// has an empty name. Win32 supplies that entry at the same index, including
// window commands, properties, event signatures and method numbers.
template<class T>
std::vector<T> combine(const T* ert, int count, const T* windows, int winCount, u32 limit) {
    std::vector<T> table;
    for (int i = 0; i < std::max(count, winCount) && table.size() < limit; ++i) {
        const auto* item = i < count ? &ert[i] : nullptr;
        if ((!item || !item->m_szName || !*item->m_szName) && i < winCount)
            item = &windows[i];
        table.push_back(*item);
    }
    return table;
}

bool loadMetadata(const Project& project, const std::string& dir, core::SdkMetadataIndex& sdk) {
    const auto& pg = project.program;
    if (pg.libraries.empty() || pg.libraries.size() > 0x1fff ||
        edk::runtime::from_guid(pg.libraries[0].guid) != edk::runtime::CoreKind::Legacy)
        return fail("程序集源码编辑需要原版系统核心支持库槽位");
    const auto home = libraryDirectory(dir);
    if (home.empty()) return fail("支持库目录无效");
    sdk.set_ui_kind(core::project_ui_kind(project.systemInfo.target));
    bool loadedCore = false;
    if constexpr (sizeof(void*) == 4) {
        const auto& coreRef = pg.libraries.front();
        std::string stem = coreRef.file;
        if (stem.size() >= 4 &&
            (text::CaseInsensitiveEqualUtf8(stem.substr(stem.size() - 4), ".fne") ||
             text::CaseInsensitiveEqualUtf8(stem.substr(stem.size() - 4), ".fnl")))
            stem.resize(stem.size() - 4);
        if (ec::core::to_lower_ascii(stem) == "krnl") stem.push_back('n');
        std::error_code ec;
        const bool hasClassicCore = !stem.empty() &&
            stem.find_first_of("\\/:.*?\"<>|\r\n") == std::string::npos && !stem.contains('\0') &&
            (fs::is_regular_file(home / win::to_wide(stem + ".fne"), ec) ||
             fs::is_regular_file(home / win::to_wide(stem + ".fnl"), ec));
        if (hasClassicCore) {
            Library legacyCore;
            if (!legacyCore.load(home, stem, coreRef.guid, true)) return false;
            auto info = *legacyCore.info;
            info.m_pfnNotify = nullptr;
            sdk.add_library_metadata(0, &info, project.Charset(), coreRef.file);
            loadedCore = true;
        }
    }
    if (!loadedCore) {
        Library runtime, windows;
        if (!runtime.load(home, "ert", abi::kErtLibraryGuid) ||
            !windows.load(home, "win32", abi::kWin32LibraryGuid)) return false;
        auto info = *runtime.info;
        const auto& win32 = *windows.info;
        if (info.m_nLanguage != win32.m_nLanguage)
            return fail("ERT 与 Win32 元数据的字符集不一致");
        // 5.7 is the original core shipped with the 5.9 IDE. New commands appended
        // by OpenEasy cannot be represented by this project's dependencies.
        sections::LibraryRequirement limit{688, 51, 335};
        if (!pg.libraryRequirements.empty()) {
            const auto& req = pg.libraryRequirements.front();
            if (req.commands) limit.commands = std::min(limit.commands, req.commands);
            if (req.types) limit.types = std::min(limit.types, req.types);
            if (req.constants) limit.constants = std::min(limit.constants, req.constants);
        }
        auto commands = combine(info.m_pBeginCmdInfo, info.m_nCmdCount, win32.m_pBeginCmdInfo,
                                win32.m_nCmdCount, limit.commands);
        auto types = combine(info.m_pDataType, info.m_nDataTypeCount, win32.m_pDataType,
                             win32.m_nDataTypeCount, limit.types);
        info.m_szGuid = pg.libraries.front().guid.c_str();
        if (info.m_nLanguage == abi::lang::utf8) info.m_szName = pg.libraries.front().name.c_str();
        info.m_pBeginCmdInfo = commands.data();
        info.m_nCmdCount = static_cast<int>(commands.size());
        info.m_pDataType = types.data();
        info.m_nDataTypeCount = static_cast<int>(types.size());
        info.m_nLibConstCount = std::min(info.m_nLibConstCount, static_cast<int>(limit.constants));
        info.m_pfnNotify = nullptr;
        sdk.add_library_metadata(0, &info, project.Charset(), pg.libraries.front().file);
    }
    for (size_t i = 1; i < pg.libraries.size(); ++i) {
        const auto& ref = pg.libraries[i];
        Library extra;
        if (!extra.load(home, ref.file, ref.guid)) return false;
        auto metadata = *extra.info;
        metadata.m_pfnNotify = nullptr;
        sdk.add_library_metadata(static_cast<u16>(i), &metadata, project.Charset(), ref.file);
    }
    return true;
}

Project* prepare(int handle, int index, const std::string& dir, core::SdkMetadataIndex& sdk) {
    auto* p = find_project(handle);
    if (!p) return nullptr;
    if (static_cast<size_t>(index) >= p->program.assemblies.size()) {
        project_error("程序集索引越界");
        return nullptr;
    }
    if (!loadMetadata(*p, dir, sdk)) return nullptr;
    for (const auto& h : p->program.handlers) {
        if (h.assembly != p->program.assemblies[index].id) continue;
        auto rows = program::DecodeHandlerCode(h.code, p->Charset());
        if (!rows.failures.empty()) {
            project_error("子程序“" + h.name + "”解码失败：" + rows.failures.front().ToString());
            return nullptr;
        }
    }
    return p;
}

// The IDE compiler also accepts fragments, skipping text before the first
// method. At this boundary the caller must submit exactly one complete page.
bool validateSource(std::string_view source, text::Charset cs) {
    if (source.contains('\0') || text::DecodeToUtf8(text::EncodeFromUtf8(source, cs), cs) != source)
        return fail("源码含无法用工程字符集保存的字符");
    bool header = false, method = false;
    int number = 0;
    while (!source.empty()) {
        ++number;
        auto line = source.substr(0, source.find('\n'));
        source.remove_prefix(std::min(source.size(), line.size() + 1));
        const auto start = line.find_first_not_of(" \t\r");
        if (start == line.npos) continue;
        line = line.substr(start, line.find_last_not_of(" \t\r") + 1 - start);
        auto keyword = line.substr(0, line.find_first_of(" \t"));
        if (line.contains('\r')) return fail("源码行中含回车符");
        if (line == ".版本 2" && !header) continue;
        if (keyword == ".程序集" || keyword == ".类") {
            if (header || line == keyword || line[line.find_first_not_of(" \t", keyword.size())] == ',')
                return fail("请提供一个名称完整的程序集");
            header = true;
            continue;
        }
        if (keyword == ".子程序") method = true;
        if (!header || (!method && keyword != ".程序集变量") || keyword == ".支持库" ||
            keyword == ".版本" || keyword == ".属性")
            return fail("第 " + std::to_string(number) + " 行不是有效的原版程序集源码");
    }
    return header || fail("源码缺少程序集声明");
}

bool compile(Project& p, int index, const std::string& source, const core::SdkMetadataIndex& sdk) {
    core::CodeCommitResult result;
    if (core::commit_assembly_source(p, index, source, sdk, result) && result.ok) return true;
    if (result.diagnostics.empty()) return fail("程序集编译失败");
    const auto& d = result.diagnostics.front();
    return fail("第 " + std::to_string(d.line) + " 行 " + d.sub_name + " " + d.code + " " + d.message);
}

bool classicType(u32 type) {
    return type != abi::sdt_uint16 && type != abi::sdt_uint32 && type != abi::sdt_uint64 &&
           type != abi::sdt_int_ptr && type != abi::sdt_ptr;
}

bool classicVariables(const std::vector<sections::Variable>& variables) {
    return std::ranges::all_of(variables, classicType, &sections::Variable::type);
}

// The IDE can also emit pending text, modern literals and calls to newer
// core commands directly. A GBK project must be executable by its own ABI.
bool classicCode(const sections::Handler& h, const core::SdkMetadataIndex& sdk, text::Charset cs) {
    if (!classicType(h.resultType) || !classicVariables(h.argumentVariables) ||
        !classicVariables(h.localVariables)) return false;
    using Arg = program::Argument;
    const auto call = [&](u16 slot, u32 command, const std::vector<Arg>& args) {
        if (slot >= program::CallLibrary::kSpecialTarget) return true;
        auto* meta = sdk.find_command_by_id(slot, command);
        if (!meta || meta->name.empty()) return false;
        if (args.size() > meta->args.size() && !(meta->state & abi::ct_allow_append_arg)) return false;
        for (size_t i = 0; i < meta->args.size(); ++i) {
            if (i < args.size() && args[i].kind != Arg::Kind::Empty) continue;
            if (!abi::HasFlag(meta->args[i].state,
                              abi::ArgState::HasDefaultValue | abi::ArgState::DefaultValueEmpty)) return false;
        }
        return true;
    };
    auto valid = [&](auto&& self, const Arg& arg) -> bool {
        if (arg.kind == Arg::Kind::UInt64 ||
            (arg.kind == Arg::Kind::Call && !call(arg.library, arg.command, arg.args))) return false;
        for (const auto* list : {&arg.args, &arg.accessors, &arg.receiver})
            for (const auto& item : *list)
                if (!self(self, item)) return false;
        return true;
    };
    const auto decoded = program::DecodeHandlerCode(h.code, cs);
    if (!decoded.failures.empty()) return false;
    for (const auto& st : decoded.statements) {
        if (st.hasCall && ((st.flags & 0x40) || !call(st.library, st.command, st.arguments))) return false;
        if (!valid(valid, st.receiver)) return false;
        for (const auto& arg : st.arguments)
            if (!valid(valid, arg)) return false;
    }
    return true;
}

// A source page cannot edit another assembly's references, the startup
// method, menu callbacks or the form event table.
bool checkReferences(const Project& orig, const Project& next, size_t index) {
    const auto& a = orig.program.assemblies[index];
    std::unordered_set<u32> removed;
    for (const auto& h : orig.program.handlers) {
        if (h.assembly != a.id || next.program.FindHandler(h.id)) continue;
        if (h.flags & 4u) return fail("不能删除或重命名窗口事件子程序：" + h.name);
        removed.insert(h.id);
    }
    for (const auto& v : a.variableList)
        if (std::ranges::none_of(next.program.assemblies[index].variableList,
                                 [&](const auto& item) { return item.id == v.id; }))
            removed.insert(v.id);
    if (removed.empty()) return true;
    if (removed.contains(orig.program.mainMethod)) return fail("不能删除或重命名工程的启动子程序");
    for (auto id : orig.initialModules.handlerIds)
        if (removed.contains(id)) return fail("初始模块仍引用该子程序");
    for (const auto& binding : orig.auxInfo1.bindings)
        if (removed.contains(binding.handlerId)) return fail("工程事件表仍引用该子程序");
    for (const auto& form : orig.resource.forms) {
        for (const auto& menu : form.menus)
            if (removed.contains(menu.clickEventHandler)) return fail("菜单仍引用该子程序：" + menu.name);
        for (const auto& unit : form.units)
            for (const auto& event : unit.events)
                if (removed.contains(event.handlerId))
                    return fail("窗口事件仍引用该子程序：" + form.name + "." + unit.name);
    }
    for (const auto& h : next.program.handlers) {
        const auto& code = h.code;
        for (const auto& ref : program::DecodeCallReferences(code.callReferences, code.statements))
            if (removed.contains(ref.targetId)) return fail("子程序仍被调用：" + h.name);
        for (const auto& ref : program::DecodeVariableReferences(code.variableReferences, code.statements, next.Charset()))
            if (removed.contains(ref.variableId)) return fail("程序集变量仍被引用：" + h.name);
    }
    return true;
}

// commit_assembly_source places the edited handlers at the end. Keep the
// original record order for the workbench, including the parallel package table.
bool reconcile(const Project& orig, const Project& baseline, Project& next, size_t index,
               const core::SdkMetadataIndex& sdk) {
    if (!checkReferences(orig, next, index)) return false;
    auto& handlers = next.program.handlers;
    auto& packages = next.packageInfo.packageNames;
    const auto& a = orig.program.assemblies[index];
    auto& edited = next.program.assemblies[index];
    const auto& formatted = baseline.program.assemblies[index];
    if (!classicVariables(edited.variableList)) return fail("程序集变量中含原版不支持的类型");
    if (edited.classFlags != a.classFlags) {
        if (!next.auxInfo2.present) return fail("原工程没有保存类公开属性的辅助信息段");
        auto& records = next.auxInfo2.records;
        auto it = std::ranges::find(records, a.id, &sections::ClassPublicityRecord::classId);
        if (it == records.end()) records.push_back({a.id, edited.classFlags});
        else it->flags = edited.classFlags;
    }
    if (next.packageInfo.present && !orig.packageInfo.present && !orig.sectionSlots.empty())
        return fail("原工程没有保存易包声明的易包信息段");
    if (edited.remark == formatted.remark) edited.remark = a.remark;
    if (edited.baseClass == formatted.baseClass) edited.baseClass = a.baseClass;
    // The formatter normalizes punctuation and omits fields such as legacy
    // variable flags. Preserve the exact original blocks for untouched lists.
    if (std::ranges::equal(edited.variablesRaw, formatted.variablesRaw)) {
        edited.variableList = a.variableList;
        edited.variablesRaw = a.variablesRaw;
        edited.variableCount = a.variableCount;
    }
    std::unordered_map<u32, size_t> positions;
    for (size_t i = 0; i < handlers.size(); ++i) {
        const auto& h = handlers[i];
        if (!positions.emplace(h.id, i).second) return fail("子程序编号重复：" + h.name);
        if (h.assembly == a.id && !classicCode(h, sdk, next.Charset()))
            return fail("子程序“" + h.name + "”有参数错误、待编译语句或原版不支持的命令、类型、字面量");
    }
    if (orig.packageInfo.present && !next.packageInfo.present) {
        next.packageInfo.present = true;
        packages.resize(handlers.size());
    }
    size_t dest = 0;
    for (const auto& old : orig.program.handlers) {
        const auto found = positions.find(old.id);
        if (found == positions.end()) continue;
        const auto from = found->second;
        if (old.assembly == a.id) {
            auto& current = handlers[from];
            const auto* before = baseline.program.FindHandler(old.id);
            if (!before) return fail("无法还原子程序：" + old.name);
            if (before->remark == current.remark) current.remark = old.remark;
            if (std::ranges::equal(current.argumentsRaw, before->argumentsRaw)) {
                current.argumentVariables = old.argumentVariables;
                current.argumentsRaw = old.argumentsRaw;
                current.argumentCount = old.argumentCount;
            }
            if (std::ranges::equal(current.localsRaw, before->localsRaw)) {
                current.localVariables = old.localVariables;
                current.localsRaw = old.localsRaw;
                current.localCount = old.localCount;
            }
            // Formatting may hide folded rows, comments or unsupported literals.
            // Never replace those bytes silently when editing another method.
            if (std::ranges::equal(before->code.statements, current.code.statements))
                current.code = old.code;
            else if (!std::ranges::equal(before->code.statements, old.code.statements))
                return fail("无法无损重编译子程序“" + old.name + "”，已保留原工程");
            current.pointerSlot = old.pointerSlot;
        }
        if (from != dest) {
            std::swap(handlers[dest], handlers[from]);
            if (next.packageInfo.present) std::swap(packages[dest], packages[from]);
            positions[handlers[from].id] = from;
            positions[handlers[dest].id] = dest;
        }
        ++dest;
    }
    return true;
}

} // namespace

std::string assemblySource(int handle, int index, std::string dir) try {
    core::SdkMetadataIndex sdk;
    auto* p = prepare(handle, index, dir, sdk);
    return p ? ec::core::format_assembly_source(*p, index, &sdk) : std::string{};
} catch (const std::exception& ex) {
    project_error(std::string("读取程序集源码失败：") + ex.what());
    return {};
}

bool updateSource(int handle, int index, std::string source, std::string dir) try {
    core::SdkMetadataIndex sdk;
    auto* p = prepare(handle, index, dir, sdk);
    if (!p || !validateSource(source, p->Charset())) return false;
    std::erase(source, '\r'); // The multiline Windows editor returns CRLF.
    const auto original = ec::core::format_assembly_source(*p, index, &sdk);
    if (original == source) return true;
    auto candidate = *p;
    if (!compile(candidate, index, source, sdk)) return false;
    auto baseline = *p;
    if (!compile(baseline, index, original, sdk) || !reconcile(*p, baseline, candidate, index, sdk))
        return false;
    *p = std::move(candidate);
    project_changed(handle);
    return true;
} catch (const std::exception& ex) {
    return fail(std::string("更新程序集源码失败：") + ex.what());
}
