#pragma once

// 跨平台配置与路径发现（UTF-8）：优先级 CLI 参数 > 环境变量（EASYCORE_*）> 本地 settings.json > 发行包默认目录。

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace easyc::config {

inline constexpr int kMinGridStep = 2;
inline constexpr int kMaxGridStep = 64;
inline constexpr int kDefaultGridStep = 8;
inline constexpr int kMinEditorFontSize = 9;
inline constexpr int kMaxEditorFontSize = 36;
inline constexpr int kDefaultEditorFontSize = 12;
inline constexpr int kMinStatementLead = 0;
inline constexpr int kMaxStatementLead = 32;
inline constexpr int kDefaultStatementLead = 4;

struct PathSettings {
    std::string home;
    std::string compiler;
    std::string libDir;
    std::vector<std::string> moduleDirs;

    bool operator==(const PathSettings& other) const {
        return home == other.home && compiler == other.compiler &&
               libDir == other.libDir && moduleDirs == other.moduleDirs;
    }
    bool operator!=(const PathSettings& other) const { return !(*this == other); }
};

struct CompilerSettings {
    unsigned entryPreference = 0;  // 0=default, 1=startup form, 2=startup procedure
    unsigned noiseLevel = 0;       // 0..10
    bool dllStackCheck = true;
    bool checkByRef = true;
    bool boundsCheck = true;
    bool checkDeadLoop = true;
    bool saveBackup = true;

    bool operator==(const CompilerSettings& other) const {
        return entryPreference == other.entryPreference && noiseLevel == other.noiseLevel &&
               dllStackCheck == other.dllStackCheck && checkByRef == other.checkByRef &&
               boundsCheck == other.boundsCheck && checkDeadLoop == other.checkDeadLoop &&
               saveBackup == other.saveBackup;
    }
    bool operator!=(const CompilerSettings& other) const { return !(*this == other); }
};

struct DesignerSettings {
    bool showGrid = true;
    int gridWidth = kDefaultGridStep;
    int gridHeight = kDefaultGridStep;
    bool snapToGrid = true;

    bool operator==(const DesignerSettings& other) const {
        return showGrid == other.showGrid && gridWidth == other.gridWidth &&
               gridHeight == other.gridHeight && snapToGrid == other.snapToGrid;
    }
    bool operator!=(const DesignerSettings& other) const { return !(*this == other); }
};

struct EditorSettings {
    std::string fontFamily = "SimSun";
    int fontSize = kDefaultEditorFontSize;
    int fontWeight = 400;
    bool fontItalic = false;
    int statementLead = kDefaultStatementLead;
    bool dottedBranchLines = true;
    bool showBlockLines = true;
    bool showArgumentLines = true;
    bool showArgumentNames = false;

    bool operator==(const EditorSettings& other) const {
        return fontFamily == other.fontFamily && fontSize == other.fontSize &&
               fontWeight == other.fontWeight && fontItalic == other.fontItalic &&
               statementLead == other.statementLead &&
               dottedBranchLines == other.dottedBranchLines &&
               showBlockLines == other.showBlockLines &&
               showArgumentLines == other.showArgumentLines &&
               showArgumentNames == other.showArgumentNames;
    }
    bool operator!=(const EditorSettings& other) const { return !(*this == other); }
};

struct SupportLibrarySettings {
    // Support libraries enabled by default for new projects (in addition to ERT).
    // Prefer portable filename stems under libDir (e.g. "iext", "spec") or GUIDs;
    // reader also accepts filenames, localized library names, or full paths.
    std::vector<std::string> defaultEnabled;

    bool operator==(const SupportLibrarySettings& other) const {
        return defaultEnabled == other.defaultEnabled;
    }
    bool operator!=(const SupportLibrarySettings& other) const { return !(*this == other); }
};

struct WindowPlacementSettings {
    bool valid = false;
    bool maximized = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    bool operator==(const WindowPlacementSettings& other) const {
        return valid == other.valid && maximized == other.maximized &&
               left == other.left && top == other.top &&
               right == other.right && bottom == other.bottom;
    }
    bool operator!=(const WindowPlacementSettings& other) const { return !(*this == other); }
};

struct UiSettings {
    bool systemTheme = false;
    bool showNewProjectDialog = true;
    bool componentBoxListMode = false;
    WindowPlacementSettings windowPlacement;

    bool operator==(const UiSettings& other) const {
        return systemTheme == other.systemTheme &&
               showNewProjectDialog == other.showNewProjectDialog &&
               componentBoxListMode == other.componentBoxListMode &&
               windowPlacement == other.windowPlacement;
    }
    bool operator!=(const UiSettings& other) const { return !(*this == other); }
};

struct AppSettings {
    PathSettings paths;
    CompilerSettings compiler;
    DesignerSettings designer;
    EditorSettings editor;
    SupportLibrarySettings supportLibraries;
    UiSettings ui;

    bool operator==(const AppSettings& other) const {
        return paths == other.paths && compiler == other.compiler &&
               designer == other.designer && editor == other.editor &&
               supportLibraries == other.supportLibraries &&
               ui == other.ui;
    }
    bool operator!=(const AppSettings& other) const { return !(*this == other); }
};

// Convert between UTF-8 strings and native std::filesystem::path.
[[nodiscard]] std::filesystem::path Utf8ToPath(std::string_view utf8);
[[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path);

// Read a UTF-8 environment variable (empty if unset or empty).
[[nodiscard]] std::string GetEnvUtf8(const char* name);

// Split a PATH-style list (';' on Windows, ':' on POSIX).
[[nodiscard]] std::vector<std::string> SplitEnvPaths(std::string_view value);

// Current process executable path.
[[nodiscard]] std::filesystem::path CurrentExecutablePath();

// Platform standard user config directory (%APPDATA%\easy-core, $XDG_CONFIG_HOME/easy-core, Application Support).
[[nodiscard]] std::filesystem::path PlatformUserConfigDir();

// Effective settings.json path (EASYCORE_CONFIG -> portable config/ -> platform user config dir).
[[nodiscard]] std::filesystem::path ResolveSettingsPath(
    const std::filesystem::path& executableOverride = {});

// In-memory UTF-8 JSON serialization / parsing backed by yyjson.
[[nodiscard]] std::string SerializeSettingsJson(const AppSettings& settings);
[[nodiscard]] bool ParseSettingsJson(std::string_view json, AppSettings& out,
                                     std::string* error = nullptr);

// File load / atomic save helpers.
[[nodiscard]] bool LoadSettingsFile(const std::filesystem::path& path, AppSettings& out,
                                    std::string* error = nullptr);
[[nodiscard]] AppSettings LoadSettings(const std::filesystem::path& executableOverride = {});
[[nodiscard]] bool SaveSettingsFile(const std::filesystem::path& path, const AppSettings& settings,
                                    std::string* error = nullptr);
[[nodiscard]] bool SaveSettings(const AppSettings& settings, std::string* error = nullptr,
                                const std::filesystem::path& executableOverride = {});

// Unified cross-platform path discovery (UTF-8; directories include a trailing separator).
[[nodiscard]] std::string ResolveSupportLibraryDir(std::string* source = nullptr,
                                                   bool requireCoreMarker = true);
[[nodiscard]] std::string ResolveSupportLibraryDir(
    std::string* source, bool requireCoreMarker,
    const std::filesystem::path& executableOverride);

[[nodiscard]] std::string ResolveHomeDir(
    std::string* source = nullptr,
    const std::filesystem::path& executableOverride = {});

[[nodiscard]] std::string ResolveCompilerPath(
    std::string* source = nullptr,
    const std::filesystem::path& executableOverride = {});

[[nodiscard]] std::vector<std::string> ResolveModuleDirs(
    const std::filesystem::path& executableOverride = {});

}  // namespace easyc::config
