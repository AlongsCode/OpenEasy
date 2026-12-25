#pragma once

// 易模块加载：把 0x0C 段记录到的 .ec 读成 ProgramModel。
//
// 编译后的 .ec 是扁平的（内部 0x0C 记录为 0），所以不递归。
// 这里只负责"找到并读出来"，不做合并/重编号——合并留给语义层。

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "eobjparse/archive/format.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/util/text.hpp"

namespace easyc::project {

struct LoadedModule {
    std::string name;              // 记录里的模块名
    std::string recordedPath;      // 记录里的原始路径（可能是作者机器上的）
    std::string resolvedPath;      // 实际打开的路径；空 = 没找到
    bool loaded = false;
    text::Charset charset = text::Charset::Unknown; // 模块自身 SystemInfo 声明的字符集
    std::size_t assemblies = 0;
    std::size_t handlers = 0;
    std::size_t dataTypes = 0;
    std::size_t globals = 0;
    eobjparse::archive::Archive archive;      // 模块归档（解析期用；model 里的字节已按值持有）
    program::ProgramModel model;
    // 模块自己的程序资源段（窗体/组件/菜单/常量）。编译后的 .ec 也带资源段（如 anchors.ec），
    // 合并时要把这些 id 一起重分配；读取失败时 resourceError 有原因、resource 为空。
    std::optional<eobjparse::sections::ProgramResource> resource;
    eobjparse::sections::ExtendedAttributes extendedAttributes;
    Diagnostic resourceError;
    Diagnostic error;              // 失败原因（没找到/读不了/解密失败）
};

struct ModuleLoadResult {
    std::vector<LoadedModule> modules;

    [[nodiscard]] std::size_t Loaded() const;
    [[nodiscard]] std::size_t Missing() const;
};

// projectPath 用来解析相对路径（记录里的路径可能是绝对路径、相对路径或 $宏）。
// modulePasswords 支持按模块名/文件名/路径为多个加密 .ec 分别提供密码，优先级高于全局 password。
ModuleLoadResult LoadModules(const eobjparse::sections::ModuleRecords& records, const std::filesystem::path& projectPath,
                             text::Charset charset, const std::string& password,
                             const std::vector<std::pair<std::string, std::string>>& modulePasswords = {});

}  // namespace easyc::project
