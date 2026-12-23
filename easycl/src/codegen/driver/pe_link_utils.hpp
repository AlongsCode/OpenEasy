#pragma once

#include <edk/bytes.hpp>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace easyc::codegen {

// 构建 Windows .res 文件字节流（图标 + DEFAULT_ICON + 清单），并可选预合并支持库静态资源（<lib>_static.res）。
edk::bytes BuildAppResourceFile(const edk::bytes &icon,
                                  const edk::bytes &manifest,
                                  const std::vector<std::filesystem::path> &libraryResFiles);

// 将 DLL 导出表中的 ASCII 占位名就地回写为源码归档编码的真实导出名，并按 GetProcAddress 要求重新排序。
void FixDllExportNames(edk::bytes &peImage,
                       const std::map<std::string, std::string> &aliases);

// 解析易语言 tools\link.ini 链接器配置。
struct LinkIni {
    std::string linkerType;
    std::string linker;
    std::string outputFile;
    std::string extraArgs;
    bool showWarning = false;
    bool showCommandLine = false;
    bool retainIntermediates = false;
    bool stopIfTooManyErrors = true;
    std::map<int, std::string> postActions;
};

bool LoadLinkIni(const std::filesystem::path &path, LinkIni &out);

std::string ExpandLinkMacros(const std::string &commandTemplate,
                             const std::filesystem::path &targetPath,
                             const std::filesystem::path &installRoot);

bool RunPostLinkAction(const std::string &commandLine);

} // namespace easyc::codegen
