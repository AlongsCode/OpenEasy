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

} // namespace easyc::codegen
