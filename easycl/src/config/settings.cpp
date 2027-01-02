#include "easyc/config/settings.hpp"
#include "settings_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "yyjson/yyjson.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::config {

namespace {

namespace fs = std::filesystem;

int ClampGridStep(int value) {
    if (value < kMinGridStep || value > kMaxGridStep)
        return kDefaultGridStep;
    return value;
}

int ClampEditorFontSize(int value) {
    if (value < kMinEditorFontSize || value > kMaxEditorFontSize)
        return kDefaultEditorFontSize;
    return value;
}

int ClampEditorFontWeight(int value) {
    if (value < 100 || value > 900)
        return 400;
    return value;
}

int ClampStatementLead(int value) {
    if (value < kMinStatementLead || value > kMaxStatementLead)
        return kDefaultStatementLead;
    return value;
}

void SanitizeSettings(AppSettings& settings) {
    settings.designer.gridWidth = ClampGridStep(settings.designer.gridWidth);
    settings.designer.gridHeight = ClampGridStep(settings.designer.gridHeight);
    settings.editor.fontFamily = detail::TrimCopy(settings.editor.fontFamily);
    if (settings.editor.fontFamily.empty())
        settings.editor.fontFamily = "SimSun";
    settings.editor.fontSize = ClampEditorFontSize(settings.editor.fontSize);
    settings.editor.fontWeight = ClampEditorFontWeight(settings.editor.fontWeight);
    settings.editor.statementLead = ClampStatementLead(settings.editor.statementLead);

    std::vector<std::string> cleanedLibs;
    cleanedLibs.reserve(settings.supportLibraries.defaultEnabled.size());
    for (const auto& raw : settings.supportLibraries.defaultEnabled) {
        std::size_t begin = 0;
        std::size_t end = raw.size();
        while (begin < end && std::isspace(static_cast<unsigned char>(raw[begin])))
            ++begin;
        while (end > begin && std::isspace(static_cast<unsigned char>(raw[end - 1])))
            --end;
        if (begin >= end)
            continue;
        std::string item = raw.substr(begin, end - begin);
        const bool duplicate = std::any_of(cleanedLibs.begin(), cleanedLibs.end(),
                                           [&item](const std::string& existing) {
                                               if (existing.size() != item.size())
                                                   return false;
                                               for (std::size_t i = 0; i < existing.size(); ++i) {
                                                   if (std::tolower(static_cast<unsigned char>(existing[i])) !=
                                                       std::tolower(static_cast<unsigned char>(item[i])))
                                                       return false;
                                               }
                                               return true;
                                           });
        if (!duplicate)
            cleanedLibs.push_back(std::move(item));
    }
    settings.supportLibraries.defaultEnabled = std::move(cleanedLibs);
}

// ---- 基于 yyjson 的 UTF-8 JSON 读写辅助 ----

void ReadJsonString(yyjson_val* obj, const char* key, std::string& target) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_str(v))
        target.assign(yyjson_get_str(v), yyjson_get_len(v));
}

void ReadJsonBool(yyjson_val* obj, const char* key, bool& target) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_bool(v))
        target = yyjson_get_bool(v);
}

void ReadJsonUnsigned(yyjson_val* obj, const char* key, unsigned& target) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_int(v)) {
        const std::int64_t num = yyjson_get_sint(v);
        target = num >= 0 ? static_cast<unsigned>(num) : 0u;
    }
}

void ReadJsonInt(yyjson_val* obj, const char* key, int& target) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_int(v))
        target = static_cast<int>(yyjson_get_sint(v));
}

}  // namespace

std::string SerializeSettingsJson(const AppSettings& settings) {
    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr doc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!doc)
        return {};

    yyjson_mut_val* root = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), root);

    yyjson_mut_val* paths = yyjson_mut_obj_add_obj(doc.get(), root, "paths");
    yyjson_mut_obj_add_strn(doc.get(), paths, "home", settings.paths.home.data(), settings.paths.home.size());
    yyjson_mut_obj_add_strn(doc.get(), paths, "compiler", settings.paths.compiler.data(), settings.paths.compiler.size());
    yyjson_mut_obj_add_strn(doc.get(), paths, "libDir", settings.paths.libDir.data(), settings.paths.libDir.size());
    yyjson_mut_val* moduleDirs = yyjson_mut_obj_add_arr(doc.get(), paths, "moduleDirs");
    for (const auto& dir : settings.paths.moduleDirs)
        yyjson_mut_arr_add_strn(doc.get(), moduleDirs, dir.data(), dir.size());

    yyjson_mut_val* compiler = yyjson_mut_obj_add_obj(doc.get(), root, "compiler");
    yyjson_mut_obj_add_uint(doc.get(), compiler, "entryPreference", settings.compiler.entryPreference);
    yyjson_mut_obj_add_uint(doc.get(), compiler, "noiseLevel", settings.compiler.noiseLevel);
    yyjson_mut_obj_add_bool(doc.get(), compiler, "dllStackCheck", settings.compiler.dllStackCheck);
    yyjson_mut_obj_add_bool(doc.get(), compiler, "checkByRef", settings.compiler.checkByRef);
    yyjson_mut_obj_add_bool(doc.get(), compiler, "boundsCheck", settings.compiler.boundsCheck);
    yyjson_mut_obj_add_bool(doc.get(), compiler, "checkDeadLoop", settings.compiler.checkDeadLoop);
    yyjson_mut_obj_add_bool(doc.get(), compiler, "saveBackup", settings.compiler.saveBackup);

    yyjson_mut_val* designer = yyjson_mut_obj_add_obj(doc.get(), root, "designer");
    yyjson_mut_obj_add_bool(doc.get(), designer, "showGrid", settings.designer.showGrid);
    yyjson_mut_obj_add_int(doc.get(), designer, "gridWidth", ClampGridStep(settings.designer.gridWidth));
    yyjson_mut_obj_add_int(doc.get(), designer, "gridHeight", ClampGridStep(settings.designer.gridHeight));
    yyjson_mut_obj_add_bool(doc.get(), designer, "snapToGrid", settings.designer.snapToGrid);

    yyjson_mut_val* editor = yyjson_mut_obj_add_obj(doc.get(), root, "editor");
    const std::string cleanFont = settings.editor.fontFamily.empty() ? std::string("SimSun") : settings.editor.fontFamily;
    yyjson_mut_obj_add_strn(doc.get(), editor, "fontFamily", cleanFont.data(), cleanFont.size());
    yyjson_mut_obj_add_int(doc.get(), editor, "fontSize", ClampEditorFontSize(settings.editor.fontSize));
    yyjson_mut_obj_add_int(doc.get(), editor, "fontWeight", ClampEditorFontWeight(settings.editor.fontWeight));
    yyjson_mut_obj_add_bool(doc.get(), editor, "fontItalic", settings.editor.fontItalic);
    yyjson_mut_obj_add_int(doc.get(), editor, "statementLead", ClampStatementLead(settings.editor.statementLead));
    yyjson_mut_obj_add_bool(doc.get(), editor, "dottedBranchLines", settings.editor.dottedBranchLines);
    yyjson_mut_obj_add_bool(doc.get(), editor, "showBlockLines", settings.editor.showBlockLines);
    yyjson_mut_obj_add_bool(doc.get(), editor, "showArgumentLines", settings.editor.showArgumentLines);
    yyjson_mut_obj_add_bool(doc.get(), editor, "showArgumentNames", settings.editor.showArgumentNames);

    yyjson_mut_val* supportLibraries = yyjson_mut_obj_add_obj(doc.get(), root, "supportLibraries");
    yyjson_mut_val* defaultEnabled = yyjson_mut_obj_add_arr(doc.get(), supportLibraries, "defaultEnabled");
    for (const auto& entry : settings.supportLibraries.defaultEnabled)
        yyjson_mut_arr_add_strn(doc.get(), defaultEnabled, entry.data(), entry.size());

    yyjson_mut_val* ui = yyjson_mut_obj_add_obj(doc.get(), root, "ui");
    yyjson_mut_obj_add_bool(doc.get(), ui, "systemTheme", settings.ui.systemTheme);
    yyjson_mut_obj_add_bool(doc.get(), ui, "showNewProjectDialog", settings.ui.showNewProjectDialog);
    yyjson_mut_obj_add_bool(doc.get(), ui, "componentBoxListMode", settings.ui.componentBoxListMode);
    if (settings.ui.windowPlacement.valid) {
        yyjson_mut_val* wp = yyjson_mut_obj_add_obj(doc.get(), ui, "windowPlacement");
        yyjson_mut_obj_add_bool(doc.get(), wp, "maximized", settings.ui.windowPlacement.maximized);
        yyjson_mut_obj_add_int(doc.get(), wp, "left", settings.ui.windowPlacement.left);
        yyjson_mut_obj_add_int(doc.get(), wp, "top", settings.ui.windowPlacement.top);
        yyjson_mut_obj_add_int(doc.get(), wp, "right", settings.ui.windowPlacement.right);
        yyjson_mut_obj_add_int(doc.get(), wp, "bottom", settings.ui.windowPlacement.bottom);
    }

    std::size_t length = 0;
    char* written = yyjson_mut_write_opts(doc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &length, nullptr);
    if (written == nullptr)
        return {};
    std::string out(written, length);
    std::free(written);
    if (out.empty() || out.back() != '\n')
        out.push_back('\n');
    return out;
}

bool ParseSettingsJson(std::string_view json, AppSettings& out, std::string* error) {
    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    std::string copy(json);
    yyjson_read_err err{};
    constexpr yyjson_read_flag kReadFlags =
        YYJSON_READ_ALLOW_BOM | YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(copy.data(), copy.size(), kReadFlags, nullptr, &err), &yyjson_doc_free);
    if (!doc) {
        if (error != nullptr) {
            *error = std::string(err.msg ? err.msg : "JSON 解析失败") +
                     " (offset " + std::to_string(err.pos) + ")";
        }
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) {
        if (error != nullptr)
            *error = "配置根节点不是 JSON 对象";
        return false;
    }

    AppSettings parsed;
    if (yyjson_val* paths = yyjson_obj_get(root, "paths"); yyjson_is_obj(paths)) {
        ReadJsonString(paths, "home", parsed.paths.home);
        ReadJsonString(paths, "compiler", parsed.paths.compiler);
        ReadJsonString(paths, "libDir", parsed.paths.libDir);
        if (yyjson_val* dirs = yyjson_obj_get(paths, "moduleDirs"); yyjson_is_arr(dirs)) {
            std::size_t idx = 0;
            std::size_t max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(dirs, idx, max, item) {
                if (yyjson_is_str(item)) {
                    std::string value(yyjson_get_str(item), yyjson_get_len(item));
                    if (!value.empty())
                        parsed.paths.moduleDirs.push_back(std::move(value));
                }
            }
        }
    }

    if (yyjson_val* compiler = yyjson_obj_get(root, "compiler"); yyjson_is_obj(compiler)) {
        ReadJsonUnsigned(compiler, "entryPreference", parsed.compiler.entryPreference);
        ReadJsonUnsigned(compiler, "noiseLevel", parsed.compiler.noiseLevel);
        ReadJsonBool(compiler, "dllStackCheck", parsed.compiler.dllStackCheck);
        ReadJsonBool(compiler, "checkByRef", parsed.compiler.checkByRef);
        ReadJsonBool(compiler, "boundsCheck", parsed.compiler.boundsCheck);
        ReadJsonBool(compiler, "checkDeadLoop", parsed.compiler.checkDeadLoop);
        ReadJsonBool(compiler, "saveBackup", parsed.compiler.saveBackup);
    }

    if (yyjson_val* designer = yyjson_obj_get(root, "designer"); yyjson_is_obj(designer)) {
        ReadJsonBool(designer, "showGrid", parsed.designer.showGrid);
        ReadJsonInt(designer, "gridWidth", parsed.designer.gridWidth);
        ReadJsonInt(designer, "gridHeight", parsed.designer.gridHeight);
        ReadJsonBool(designer, "snapToGrid", parsed.designer.snapToGrid);
    }

    if (yyjson_val* editor = yyjson_obj_get(root, "editor"); yyjson_is_obj(editor)) {
        ReadJsonString(editor, "fontFamily", parsed.editor.fontFamily);
        ReadJsonInt(editor, "fontSize", parsed.editor.fontSize);
        ReadJsonInt(editor, "fontWeight", parsed.editor.fontWeight);
        ReadJsonBool(editor, "fontItalic", parsed.editor.fontItalic);
        ReadJsonInt(editor, "statementLead", parsed.editor.statementLead);
        ReadJsonBool(editor, "dottedBranchLines", parsed.editor.dottedBranchLines);
        ReadJsonBool(editor, "showBlockLines", parsed.editor.showBlockLines);
        ReadJsonBool(editor, "showArgumentLines", parsed.editor.showArgumentLines);
        ReadJsonBool(editor, "showArgumentNames", parsed.editor.showArgumentNames);
    }

    if (yyjson_val* supportLibs = yyjson_obj_get(root, "supportLibraries"); yyjson_is_obj(supportLibs)) {
        if (yyjson_val* enabled = yyjson_obj_get(supportLibs, "defaultEnabled"); yyjson_is_arr(enabled)) {
            std::size_t idx = 0;
            std::size_t max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(enabled, idx, max, item) {
                if (yyjson_is_str(item)) {
                    std::string value(yyjson_get_str(item), yyjson_get_len(item));
                    if (!value.empty())
                        parsed.supportLibraries.defaultEnabled.push_back(std::move(value));
                }
            }
        }
    }

    if (yyjson_val* ui = yyjson_obj_get(root, "ui"); yyjson_is_obj(ui)) {
        ReadJsonBool(ui, "systemTheme", parsed.ui.systemTheme);
        ReadJsonBool(ui, "showNewProjectDialog", parsed.ui.showNewProjectDialog);
        ReadJsonBool(ui, "componentBoxListMode", parsed.ui.componentBoxListMode);
        if (yyjson_val* wp = yyjson_obj_get(ui, "windowPlacement"); yyjson_is_obj(wp)) {
            int left = 0, top = 0, right = 0, bottom = 0;
            const bool hasFields =
                yyjson_is_int(yyjson_obj_get(wp, "left")) &&
                yyjson_is_int(yyjson_obj_get(wp, "top")) &&
                yyjson_is_int(yyjson_obj_get(wp, "right")) &&
                yyjson_is_int(yyjson_obj_get(wp, "bottom"));
            if (hasFields) {
                ReadJsonInt(wp, "left", left);
                ReadJsonInt(wp, "top", top);
                ReadJsonInt(wp, "right", right);
                ReadJsonInt(wp, "bottom", bottom);
                if (right > left && bottom > top) {
                    parsed.ui.windowPlacement.valid = true;
                    ReadJsonBool(wp, "maximized", parsed.ui.windowPlacement.maximized);
                    parsed.ui.windowPlacement.left = left;
                    parsed.ui.windowPlacement.top = top;
                    parsed.ui.windowPlacement.right = right;
                    parsed.ui.windowPlacement.bottom = bottom;
                }
            }
        }
    }

    SanitizeSettings(parsed);
    out = std::move(parsed);
    return true;
}

bool LoadSettingsFile(const fs::path& path, AppSettings& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error != nullptr)
            *error = "无法打开配置文件";
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return ParseSettingsJson(buffer.str(), out, error);
}

AppSettings LoadSettings(const fs::path& executableOverride) {
    AppSettings settings;
    const fs::path path = ResolveSettingsPath(executableOverride);
    if (detail::IsRegularFile(path))
        (void)LoadSettingsFile(path, settings);
    return settings;
}

bool SaveSettingsFile(const fs::path& path, const AppSettings& settings, std::string* error) {
    if (path.empty()) {
        if (error != nullptr)
            *error = "配置文件路径为空";
        return false;
    }
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            if (error != nullptr)
                *error = "无法创建配置目录: " + ec.message();
            return false;
        }
    }
    AppSettings clean = settings;
    SanitizeSettings(clean);
    const std::string payload = SerializeSettingsJson(clean);
    if (payload.empty()) {
        if (error != nullptr)
            *error = "序列化配置 JSON 失败";
        return false;
    }

    fs::path tempPath = path;
    tempPath += ".tmp";
    {
        std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error != nullptr)
                *error = "无法写入临时配置文件";
            return false;
        }
        file.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        file.flush();
        if (!file) {
            if (error != nullptr)
                *error = "写入配置文件失败";
            return false;
        }
    }
#if defined(_WIN32)
    if (!::MoveFileExW(tempPath.c_str(), path.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fs::remove(tempPath, ec);
        if (error != nullptr)
            *error = "无法原子替换配置文件";
        return false;
    }
#else
    fs::rename(tempPath, path, ec);
    if (ec) {
        fs::remove(tempPath, ec);
        if (error != nullptr)
            *error = "无法替换配置文件: " + ec.message();
        return false;
    }
#endif
    return true;
}

bool SaveSettings(const AppSettings& settings, std::string* error,
                  const fs::path& executableOverride) {
    return SaveSettingsFile(ResolveSettingsPath(executableOverride), settings, error);
}

}  // namespace easyc::config
