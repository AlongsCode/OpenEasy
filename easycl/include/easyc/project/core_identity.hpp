#pragma once

#include "easyc/program/model.hpp"
#include <edk/abi.hpp>
#include <eobjparse/library_identity.hpp>

namespace easyc::project {

inline bool IsErt(const program::LibraryDescriptor& desc) {
    return eobjparse::library_identity::matches(desc.guid, edk::abi::kErtLibraryGuid);
}

inline bool IsCoreDescriptor(const program::LibraryDescriptor& desc) {
    using namespace eobjparse::library_identity;
    const auto name = stem(desc.file);
    return IsErt(desc) || matches(desc.guid, edk::abi::kCoreLibraryGuid) ||
           equal(name, "ert") || equal(name, "krnln") || equal(name, "krnl");
}

// 在探测或载入任意支持库之前校验运行时声明。模块合并后也要重新检查。
inline std::string RuntimeError(const program::ProgramModel& model) {
    using namespace eobjparse::library_identity;
    if (model.libraries.empty()) return "工程缺少 ERT 核心运行时声明。";
    const auto& core = model.libraries.front();
    if (!IsErt(core)) {
        if (IsCoreDescriptor(core) && !equal(stem(core.file), "ert"))
            return "旧项目依赖 krnln，请先用 easy_migrate convert 或 IDE 的“升级旧工程”生成 ERT 工程副本。";
        return "工程首个依赖必须是 ERT 核心运行时，请核对 ert.fne 的 GUID。";
    }
    if (!equal(core.file, "ert") && !equal(core.file, "ert.fne"))
        return "ERT 核心运行时文件名必须为 ert.fne。";
    if (core.major != 1)
        return "不支持的 ERT 主版本 " + std::to_string(core.major) + "。";
    for (size_t i = 1; i < model.libraries.size(); ++i)
        if (IsCoreDescriptor(model.libraries[i]))
            return "工程或引用模块重复声明了核心运行时。旧项目请先用 easy_migrate 转换。";
    return {};
}

inline std::string CheckCoreIdentity(const program::LibraryDescriptor& desc, std::string_view guid,
                                     int major, int minor) {
    using namespace eobjparse::library_identity;
    if (!IsErt(desc) || !equal(stem(desc.file), "ert") || !matches(guid, edk::abi::kErtLibraryGuid))
        return "ERT 核心库文件名或 GUID 不匹配，请安装正确的 ert.fne。";
    if (major != 1 || desc.major != 1 || minor < 0 || static_cast<unsigned>(minor) < desc.minor)
        return "ERT 核心版本不兼容，工程要求 " + std::to_string(desc.major) + "." +
               std::to_string(desc.minor) + "，实际为 " + std::to_string(major) + "." +
               std::to_string(minor) + "。";
    return {};
}

} // namespace easyc::project
