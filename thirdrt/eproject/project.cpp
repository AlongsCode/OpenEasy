#include "project.h"
#include "records.h"
#include <edk/os/win32/utf8.hpp>
#include <eobjparse/project.hpp>
#include <eobjparse/archive/reader.hpp>
#include <eobjparse/archive/writer.hpp>
#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <unordered_map>

namespace {
using namespace eobjparse;
using archive::SectionKind;
namespace fs = std::filesystem;

// 工程由打开它的工作台线程持有。编号跨线程分配，避免误访问另一线程的工程。
std::atomic<unsigned> nextHandle{1};
struct Session {
    Project project;
    archive::Archive snapshot; // 打开或保存时的段目录，读取字段不必再次序列化整个工程。
    bool changed = false;
};
thread_local std::unordered_map<int, Session> projects;
thread_local std::string errorMessage;
thread_local std::optional<sections::SystemInfo> lastHeader;

void keepOriginalSections(archive::Archive& file) {
    std::erase_if(file.sections, [](const archive::Section& section) {
        return !section.kind || *section.kind > SectionKind::CompileCondition;
    });
    file.trailingBytes = 0;
    file.trailingData.clear();
}

std::expected<Session, Diagnostic> decode(const bytes& raw, bool rememberHeader) {
    if (archive::IsEncryptedShell({raw.data(), raw.size()}))
        return std::unexpected(MakeError("E00", "不支持加密的易工程文件"));
    auto file = archive::ReadArchive(raw);
    if (!file) return std::unexpected(file.error());
    keepOriginalSections(*file);
    if (file->sections.empty() || file->sections.back().id != archive::kClosingSectionId ||
        !file->sections.back().data.empty() || !file->Find(SectionKind::Program))
        return std::unexpected(MakeError("E01", "缺少程序段或收尾段不正确"));
    std::array<bool, 18> seen{};
    for (const auto& section : file->sections) {
        if (!section.recordChecksumOk || !section.dataChecksumOk)
            return std::unexpected(MakeError("E02", "第 " + std::to_string(section.sequence) + " 段校验失败"));
        const auto index = section.id >> 24;
        if (seen[index]) return std::unexpected(MakeError("E03", "存在重复的工程段"));
        seen[index] = true;
    }
    auto header = sections::ReadSystemInfo(*file);
    if (!header) return std::unexpected(header.error());
    if (rememberHeader) lastHeader = *header;
    if (header->magic != sections::kSystemInfoMagic || header->fileType != sections::FileType::Source)
        return std::unexpected(MakeError("E04", "仅支持原版 .e 源码工程"));
    if (header->charset != text::Charset::Gbk)
        return std::unexpected(MakeError("E05", "仅支持 GBK 工程，当前字符集编号为 " +
            std::to_string(static_cast<unsigned>(header->charset))));
    // 原版也会将「编辑信息段2」写成单独的 -1。视为空文档列表，保留原始
    // 四字节供段表和重新序列化使用，避免把它当作 4294967295 个文档。
    auto* edit = file->Find(SectionKind::EditInfo2);
    bytes emptyState;
    if (edit && edit->data.size() == sizeof(u32) && ReadU32At(edit->data, 0) == UINT32_MAX)
        emptyState = std::exchange(edit->data, bytes{});
    auto project = ReadProject(*file);
    if (!project) return std::unexpected(project.error());
    if (!emptyState.empty()) {
        edit->data = emptyState;
        project->editInfo2.extraTrailing = std::move(emptyState);
    }
    return Session{std::move(*project), std::move(*file)};
}

std::expected<Session, Diagnostic> readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return std::unexpected(MakeError("E06", "无法打开工程文件"));
    const std::streamoff size = in.tellg();
    if (size <= 0 || size > INT_MAX)
        return std::unexpected(MakeError("E07", "工程文件为空或超过 32 位长度上限"));
    bytes raw(static_cast<std::size_t>(size), 0);
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(raw.mutable_data()), size))
        return std::unexpected(MakeError("E08", "读取工程文件失败"));
    return decode(raw, true);
}

bool initProject(int handle, Session& session) {
    auto& project = session.project;
    project.hasSystemInfo = project.hasUserInfo = project.hasProgram = true;
    // 5.9 原版工程沿用 1.7 源码布局，首个根单元的低 24 位编号为 0x10000。
    project.systemInfo.sourceMajor = 1;
    project.systemInfo.sourceMinor = 7;
    auto& program = project.program;
    program.allocatedId = 0xffff;
    GUID guid{};
    if (FAILED(CoCreateGuid(&guid))) {
        project_error("无法生成程序标识");
        return false;
    }
    static_assert(sizeof(guid) == sizeof(program.programGuid));
    std::memcpy(program.programGuid.data(), &guid, sizeof(guid));
    program.hasProgramGuid = true;
    program.flags = 1;
    // 旧核心仅作为原版文件的库槽描述符写入，不加载或链接该运行时。
    program.libraryRequirements.push_back({688, 51, 335});
    if (addProjectLibrary(handle, "krnln", edk::abi::kCoreLibraryGuid, "系统核心支持库", 5, 7) < 0 ||
        addProjectForm(handle, "_启动窗口") < 0)
        return false;
    session.snapshot = BuildArchiveFromProject(project);
    session.changed = false;
    lastHeader = project.systemInfo;
    return true;
}

bool writeFile(const fs::path& path, const bytes& raw) {
    GUID guid{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 40)) {
        project_error("无法生成临时文件名");
        return false;
    }
    const auto temp = path.parent_path() / (std::wstring(name) + L".tmp");
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        project_error("无法在工程目录创建临时文件，错误码 " + std::to_string(GetLastError()));
        return false;
    }
    DWORD written = 0;
    bool ok = WriteFile(file, raw.data(), static_cast<DWORD>(raw.size()), &written, nullptr) &&
              written == raw.size() && FlushFileBuffers(file);
    ok = CloseHandle(file) && ok;
    if (ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    const auto code = GetLastError();
    DeleteFileW(temp.c_str());
    project_error("写入或替换工程文件失败，错误码 " + std::to_string(code));
    return false;
}
} // namespace

void project_error(std::string message) { errorMessage = std::move(message); }

std::string lastProjectError() { return errorMessage; }

const archive::Archive& project_snapshot(int handle) { return projects.at(handle).snapshot; }

void project_changed(int handle) { projects.at(handle).changed = true; }

eobjparse::Project* find_project(int handle) {
    errorMessage.clear();
    auto it = projects.find(handle);
    if (it != projects.end()) return &it->second.project;
    project_error("工程编号无效或工程已关闭");
    return nullptr;
}

int projectHeader(std::string field) {
    if (!lastHeader) return 0;
    if (field == "字符集") return int(lastHeader->charset);
    if (field == "主版本") return lastHeader->major;
    if (field == "次版本") return lastHeader->minor;
    if (field == "源码主版本") return lastHeader->sourceMajor;
    if (field == "源码次版本") return lastHeader->sourceMinor;
    return 0;
}

int openProject(std::string path) {
    lastHeader.reset();
    errorMessage.clear();
    int handle;
    do {
        handle = int(nextHandle.fetch_add(1, std::memory_order_relaxed) & INT_MAX);
    } while (!handle || projects.contains(handle));
    try {
        if (!path.empty()) {
            auto project = readFile(edk::os::win32::to_wide(path));
            if (!project) {
                project_error(project.error().ToString());
                return 0;
            }
            projects.emplace(handle, std::move(*project));
        } else if (!initProject(handle, projects[handle])) {
            projects.erase(handle);
            return 0;
        }
        return handle;
    } catch (const std::exception& ex) {
        projects.erase(handle);
        project_error(std::string("打开工程失败：") + ex.what());
        return 0;
    }
}

void closeProject(int handle) {
    errorMessage.clear();
    if (!projects.erase(handle)) project_error("工程编号无效或工程已关闭");
}

bool saveProject(int handle, std::string path) try {
    auto project = find_project(handle);
    if (!project) return false;
    if (path.empty()) {
        project_error("保存路径不能为空");
        return false;
    }
    auto& session = projects.at(handle);
    bytes raw;
    if (session.changed) {
        auto file = BuildArchiveFromProject(*project);
        keepOriginalSections(file);
        for (auto& section : file.sections) {
            if (const auto* original = session.snapshot.Find(*section.kind))
                section.rawRecord = original->rawRecord;
        }
        raw = archive::WriteArchive(file);
    } else {
        raw = archive::WriteArchive(session.snapshot);
    }
    if (raw.size() > INT_MAX) {
        project_error("工程文件超过 32 位长度上限");
        return false;
    }
    auto checked = decode(raw, false);
    if (!checked) {
        project_error("保存前校验失败：" + checked.error().ToString());
        return false;
    }
    if (!writeFile(fs::absolute(edk::os::win32::to_wide(path)), raw)) return false;
    session.snapshot = std::move(checked->snapshot);
    session.changed = false;
    return true;
} catch (const std::exception& ex) {
    project_error(std::string("保存工程失败：") + ex.what());
    return false;
}
