#pragma once

// 统一 17 段 .e / .ec 工程语义模型、双向序列化器与 .ec 模块发布器。

#include <array>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/sections/aux_info1.hpp"
#include "eobjparse/sections/aux_info2.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/edit_filter.hpp"
#include "eobjparse/sections/edit_info.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/package_info.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse {

struct SectionSlot {
    u32 id = 0;
    std::string name;               // 解密后的 UTF-8 段名（收尾段为空）
    u16 align = 0;                  // 段头 +34 对齐字节
    u32 important = 0;              // 段头 +40 重要段标志
    std::array<u8, 40> reserved{};  // 段头 +52..+91 保留字节
    bytes unknownPayload;           // 仅用于保存未识别的扩展自定义段体
};

struct Project {
    bool hasSystemInfo = false;
    sections::SystemInfo systemInfo;

    bool hasUserInfo = false;
    sections::UserInfo userInfo;

    bool hasProgram = false;
    sections::Program program;

    sections::ProgramResource resource;
    sections::LostProgram lostProgram;
    sections::EditInfo legacyEditInfo; // 0x06 旧版编辑信息段
    sections::EditInfo editInfo2;      // 0x09 编辑信息段2
    sections::InitialModules initialModules;
    sections::AuxInfo1 auxInfo1;
    sections::AuxInfo2 auxInfo2;
    sections::ModuleRecords moduleRecords;
    sections::PackageInfo packageInfo;
    sections::EditFilter editFilter;
    sections::ModuleRecords2 moduleRecords2;
    sections::AuxInfo3 auxInfo3;
    sections::CompileConditions compileConditions;
    sections::ExtendedAttributes extendedAttributes;

    bool protectedModule = false;
    bool wasEncrypted = false;
    std::string modulePasswordHint;

    // 保留原始段顺序、段头元数据（align/important/reserved[40]）及未识别段，以支持逐字节无损往返。
    std::vector<SectionSlot> sectionSlots;
    bytes trailingArchiveData;

    [[nodiscard]] text::Charset Charset() const noexcept {
        return hasSystemInfo ? systemInfo.charset : text::Charset::Gbk;
    }

    // 优先返回编辑信息段2（0x09），若不存在则回退到旧版编辑信息段（0x06）。
    [[nodiscard]] const sections::EditInfo* ActiveEditInfo() const noexcept {
        if (editInfo2.present)
            return &editInfo2;
        if (legacyEditInfo.present)
            return &legacyEditInfo;
        return nullptr;
    }
};

struct WriteProjectOptions {
    std::optional<text::Charset> targetCharset; // 指定目标字符集（转码时自动覆盖 SystemInfo::charset）
    bool zeroPointerSlots = false;              // 清零集合帧中的历史 C++ 堆指针槽
    bool zeroRuntimeHandles = false;            // 清零组件/菜单中的历史窗口/光标/HMENU 句柄槽
    bool rebuildVariableTables = false;         // 从解码后的变量列表重建变量表（字符集变更时自动开启）
    bool rebuildConstantValues = false;         // 从解码后的常量值重建常量体（字符集变更时自动开启）
    bool syncModuleRecords2 = false;            // 强制将 0x0F 条数与 0x0C 模块数同步
};

struct PublishModuleOptions {
    std::optional<text::Charset> targetCharset;
    bool stripUserInfoAuthor = true; // 与原版 e.exe:0x455781 一致，发布 .ec 时清空用户信息段第 2..9 项
    bool protectWithPassword = false;
    std::string passwordUtf8;        // 留空时自动沿用 project.auxInfo3.password
    std::string hintUtf8;            // 留空时自动沿用 project.auxInfo3.hint
};

[[nodiscard]] std::expected<Project, Diagnostic> ReadProject(const archive::Archive& archive);
[[nodiscard]] std::expected<Project, Diagnostic> LoadProjectBytes(
    std::span<const u8> raw, std::string_view passwordUtf8 = {});
[[nodiscard]] std::expected<Project, Diagnostic> LoadProjectFile(
    const std::filesystem::path& path, std::string_view passwordUtf8 = {});

[[nodiscard]] archive::Archive BuildArchiveFromProject(
    const Project& project, const WriteProjectOptions& options = {});
[[nodiscard]] bytes WriteProjectBytes(
    const Project& project, const WriteProjectOptions& options = {});

// 将非 UTF-8（如旧版 GBK）工程在内存中完整升级为 UTF-8 工程：
//   - 转码全部子程序字节码中的文本字面量、行注释、折叠注释长度与 5 张索引表
//   - 按 UTF-8 重建变量表、常量值载荷并清理过期的原始缓存字节
//   - 将 SystemInfo::charset 置为 Charset::Utf8
// 已为 UTF-8 时返回 false。转码失败时保留原工程并报告出错的子程序。
bool UpgradeProjectToUtf8(Project& project, std::string* error = nullptr);

// 生成符合原版规范的已发布 .ec 易模块归档：
//   - 剔除全部源码专用段（0x05、0x06、0x09、0x0A、0x0C、0x0E、0x0F、0x10、0x11）
//   - 将 SystemInfo::fileType 置为 Module
//   - 可选清空 UserInfo 作者信息串[2..9]
//   - 依据 Program 中公开类重新生成 AuxInfo2（0x0B）
//   - 可选封装为 WTLE 加密易模块格式（0x00020001）
[[nodiscard]] std::expected<bytes, Diagnostic> PublishModuleArchive(
    const Project& project, const PublishModuleOptions& options = {});

} // namespace eobjparse
