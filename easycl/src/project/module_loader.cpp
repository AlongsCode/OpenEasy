#include "easyc/project/module_loader.hpp"

#include <cstdlib>
#include <system_error>

#include "eobjparse/archive/loader.hpp"
#include "easyc/config/settings.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "easyc/util/text.hpp"

namespace easyc::project {

namespace {

// 已安装模块库目录：统一走 easyc::config::ResolveModuleDirs（环境变量 > settings.json > 根目录 ecom）。
std::vector<std::filesystem::path> ModuleLibraryDirs() {
    std::vector<std::filesystem::path> dirs;
    for (const auto& utf8 : easyc::config::ResolveModuleDirs())
        dirs.push_back(easyc::config::Utf8ToPath(utf8));
    return dirs;
}

// 候选路径：$ 开头 = 已安装模块库；其余先绝对路径，再工程目录，最后模块库。
std::vector<std::filesystem::path> Candidates(const std::string& recorded,
                                              const std::filesystem::path& projectPath) {
    std::vector<std::filesystem::path> candidates;
    if (recorded.empty())
        return candidates;

    const bool installed = recorded.front() == '$';
    const std::string bare = installed ? recorded.substr(1) : recorded;
    const std::filesystem::path recordedPath(text::Utf8ToWide(bare));

    if (!installed && recordedPath.is_absolute())
        candidates.push_back(recordedPath);
    candidates.push_back(projectPath / recordedPath.filename());
    candidates.push_back(projectPath / recordedPath);
    if (projectPath.has_parent_path()) {
        candidates.push_back(projectPath.parent_path() / recordedPath.filename());
    }
    for (const auto& directory : ModuleLibraryDirs()) {
        candidates.push_back(directory / recordedPath.filename());
        candidates.push_back(directory / recordedPath);
    }
    return candidates;
}

std::string NormalizePasswordKey(std::string_view raw) {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) raw.remove_prefix(1);
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t')) raw.remove_suffix(1);
    if (!raw.empty() && raw.front() == '$') {
        raw.remove_prefix(1);
        while (!raw.empty() && (raw.front() == '/' || raw.front() == '\\')) raw.remove_prefix(1);
    }
    std::string out(raw);
    for (char& ch : out) {
        if (ch == '\\') ch = '/';
        else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string_view ResolveModulePassword(const eobjparse::sections::ModuleRecord& record,
                                       const std::filesystem::path& found,
                                       const std::string& fallbackPassword,
                                       const std::vector<std::pair<std::string, std::string>>& modulePasswords) {
    if (!modulePasswords.empty()) {
        const std::string kRec = NormalizePasswordKey(record.path);
        const std::string kRes = NormalizePasswordKey(text::WideToUtf8(found.wstring()));
        const std::string kFn = NormalizePasswordKey(text::WideToUtf8(found.filename().wstring()));
        const std::string kStem = NormalizePasswordKey(text::WideToUtf8(found.stem().wstring()));
        const std::string kName = NormalizePasswordKey(record.name);
        for (const auto& [k, v] : modulePasswords) {
            if (v.empty()) continue;
            const std::string nk = NormalizePasswordKey(k);
            if (nk.empty()) continue;
            if ((!kRec.empty() && nk == kRec) ||
                (!kRes.empty() && nk == kRes) ||
                (!kFn.empty() && nk == kFn) ||
                (!kStem.empty() && nk == kStem) ||
                (!kName.empty() && nk == kName)) {
                return v;
            }
        }
    }
    return fallbackPassword;
}

}  // namespace

std::size_t ModuleLoadResult::Loaded() const {
    std::size_t total = 0;
    for (const auto& module : modules)
        if (module.loaded)
            ++total;
    return total;
}

std::size_t ModuleLoadResult::Missing() const {
    std::size_t total = 0;
    for (const auto& module : modules)
        if (!module.loaded)
            ++total;
    return total;
}

ModuleLoadResult LoadModules(const eobjparse::sections::ModuleRecords& records, const std::filesystem::path& projectPath,
                             text::Charset charset, const std::string& password,
                             const std::vector<std::pair<std::string, std::string>>& modulePasswords) {
    ModuleLoadResult result;
    for (const auto& record : records.modules) {
        LoadedModule loaded;
        loaded.name = record.name;
        loaded.recordedPath = record.path;

        std::filesystem::path found;
        for (const auto& candidate : Candidates(record.path, projectPath)) {
            std::error_code ec;
            if (std::filesystem::is_regular_file(candidate, ec)) {
                found = candidate;
                break;
            }
        }
        if (found.empty()) {
            // 文案对齐原版（native_module_files.h: 易模块文件“%s”不存在！）
            loaded.error = MakeError("L0001", "易模块文件“" +
                                                   (record.path.empty() ? record.name : record.path) +
                                                   "”不存在！");
            result.modules.push_back(std::move(loaded));
            continue;
        }

        const std::string_view effectivePassword =
            ResolveModulePassword(record, found, password, modulePasswords);
        auto archive = eobjparse::archive::LoadArchiveFile(found, effectivePassword);
        if (!archive) {
            loaded.resolvedPath = text::WideToUtf8(found.wstring());
            loaded.error = FromEobjparse(archive.error());
            result.modules.push_back(std::move(loaded));
            continue;
        }
        // 模块按它**自己**的字符集解码（宿主可能已是 UTF-8 工程，而 .ec 仍是原版 GBK），
        // 否则模块名保持 GBK 字节，与宿主 UTF-8 签名声明逐字节比不上，类/子程序全部绑定失败。
        text::Charset moduleCharset = charset;
        if (auto sys = eobjparse::sections::ReadSystemInfo(archive->archive))
            moduleCharset = sys->charset;
        auto model = eobjparse::sections::ReadProgram(archive->archive, moduleCharset);
        if (!model) {
            loaded.resolvedPath = text::WideToUtf8(found.wstring());
            loaded.error = FromEobjparse(model.error());
            result.modules.push_back(std::move(loaded));
            continue;
        }

        loaded.resolvedPath = text::WideToUtf8(found.wstring());
        loaded.loaded = true;
        loaded.charset = moduleCharset;
        loaded.assemblies = model->assemblies.size();
        loaded.handlers = model->handlers.size();
        loaded.dataTypes = model->dataTypes.size();
        loaded.globals = model->globals.size();
        loaded.archive = std::move(archive->archive);
        loaded.model = std::move(*model);
        // .ec 里的类程序集名常只存在「可丢失程序段」的历史符号名表里（程序段内名称为空）。
        // 不补回来的话，宿主签名里的同名类（如 精易模块 的 普通填表/类_XMLHTTP）全部匹配不上，
        // 编译时报 10001「指定数据类型名称未找到」。outline/source 早就这样补名，这里与之对齐。
        if (auto saved = eobjparse::sections::ReadLostProgram(loaded.archive, moduleCharset)) {
            for (auto& assembly : loaded.model.assemblies) {
                if (!assembly.name.empty()) continue;
                if (const auto* entry = saved->FindSavedName(assembly.id); entry && !entry->name.empty())
                    assembly.name = entry->name;
            }
        }
        // 编译后的 .ec 也可能带程序资源段（带窗体的模块，如 anchors.ec）；
        // 合并时这些窗体/组件/菜单/常量的 id 要一起重分配。
        if (auto resource = eobjparse::sections::ReadProgramResource(loaded.archive, moduleCharset))
            loaded.resource = std::move(*resource);
        else
            loaded.resourceError = FromEobjparse(resource.error());
        if (auto extAttrs = eobjparse::sections::ReadExtendedAttributes(loaded.archive))
            loaded.extendedAttributes = std::move(*extAttrs);
        result.modules.push_back(std::move(loaded));
    }
    return result;
}

}  // namespace easyc::project
