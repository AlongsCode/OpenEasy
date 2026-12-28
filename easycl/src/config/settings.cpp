#include "easyc/config/settings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>

#include "easyc/util/text.hpp"
#include <edk/lib_package.hpp>
#include "yyjson/yyjson.h"

#if defined(_WIN32)
#include <windows.h>
#if defined(_MSC_VER)
#pragma comment(lib, "advapi32.lib")
#endif
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace easyc::config {

namespace {

namespace fs = std::filesystem;

#if defined(_WIN32)
constexpr char kPathSep = '\\';
constexpr char kEnvListSep = ';';
constexpr std::string_view kCompilerName = "easycl.exe";
#else
constexpr char kPathSep = '/';
constexpr char kEnvListSep = ':';
constexpr std::string_view kCompilerName = "easycl";
#endif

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

std::string TrimCopy(std::string_view view);

void SanitizeSettings(AppSettings& settings) {
    settings.designer.gridWidth = ClampGridStep(settings.designer.gridWidth);
    settings.designer.gridHeight = ClampGridStep(settings.designer.gridHeight);
    settings.editor.fontFamily = TrimCopy(settings.editor.fontFamily);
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

std::string TrimCopy(std::string_view view) {
    std::size_t begin = 0;
    std::size_t end = view.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(view[begin])))
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(view[end - 1])))
        --end;
    return std::string(view.substr(begin, end - begin));
}

bool EqualsAsciiNoCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    }
    return true;
}

std::string NormalizeDirectoryPath(std::string value) {
    if (value.empty())
        return {};
#if defined(_WIN32)
    for (char& ch : value)
        if (ch == '/')
            ch = '\\';
#endif
    if (value.back() != '\\' && value.back() != '/')
        value.push_back(kPathSep);
    return value;
}

std::string StripTrailingSeparators(std::string value) {
    while (value.size() > 1 && (value.back() == '\\' || value.back() == '/')) {
#if defined(_WIN32)
        if (value.size() == 3 && value[1] == ':')
            break;
#endif
        value.pop_back();
    }
    return value;
}

bool IsRegularFile(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec) && !ec;
}

bool IsDirectory(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(path, ec) && !ec;
}

bool PathExists(const fs::path& path) {
    std::error_code ec;
    return fs::exists(path, ec) && !ec;
}

fs::path EffectiveExecutableDir(const fs::path& executableOverride) {
    const fs::path exe = executableOverride.empty() ? CurrentExecutablePath() : executableOverride;
    if (exe.empty())
        return {};
    std::error_code ec;
    if (fs::is_directory(exe, ec) && !ec)
        return exe.lexically_normal();
    return exe.parent_path().lexically_normal();
}

std::vector<fs::path> CandidateHomeRoots(const fs::path& exeDir) {
    std::vector<fs::path> roots;
    if (exeDir.empty())
        return roots;
    auto pushUnique = [&](const fs::path& candidate) {
        if (candidate.empty())
            return;
        const fs::path normalized = candidate.lexically_normal();
        for (const auto& existing : roots)
            if (existing == normalized)
                return;
        roots.push_back(normalized);
    };
    pushUnique(exeDir);
    if (exeDir.has_parent_path()) {
        const fs::path parent = exeDir.parent_path();
        pushUnique(parent);
        if (parent.has_parent_path())
            pushUnique(parent.parent_path());
    }
    return roots;
}

fs::path FindPortableRoot(const fs::path& executableOverride) {
    for (const auto& root : CandidateHomeRoots(EffectiveExecutableDir(executableOverride))) {
        if (IsRegularFile(root / "portable"))
            return root;
    }
    return {};
}

bool HasRuntimeLibrary(const fs::path& dir) {
    return edk::pkg::has_core_ert(dir, "win32");
}

std::string ResolveCoreLibFromBase(const fs::path& base, bool isDirectLibHint, bool requireCoreMarker) {
    if (base.empty())
        return {};
    if (isDirectLibHint) {
        const fs::path dir = base.lexically_normal();
        if (requireCoreMarker && !HasRuntimeLibrary(dir))
            return {};
        return NormalizeDirectoryPath(PathToUtf8(dir));
    }
    const fs::path modern = (base / "libs").lexically_normal();
    if (HasRuntimeLibrary(modern))
        return NormalizeDirectoryPath(PathToUtf8(modern));
    const fs::path legacy = (base / "lib" / "win32").lexically_normal();
    if (HasRuntimeLibrary(legacy))
        return NormalizeDirectoryPath(PathToUtf8(legacy));
    if (requireCoreMarker)
        return {};
    return NormalizeDirectoryPath(PathToUtf8(IsDirectory(modern) ? modern : legacy));
}

std::string ResolveCompilerFromHint(const std::string& raw) {
    if (raw.empty())
        return {};
    const fs::path hint = Utf8ToPath(raw).lexically_normal();
    if (IsRegularFile(hint))
        return PathToUtf8(hint);
    if (IsDirectory(hint)) {
        const fs::path direct = hint / Utf8ToPath(kCompilerName);
        if (IsRegularFile(direct))
            return PathToUtf8(direct);
        const fs::path nested = hint / "easycl" / Utf8ToPath(kCompilerName);
        if (IsRegularFile(nested))
            return PathToUtf8(nested);
    }
    return {};
}

std::string ResolveCompilerFromHome(const fs::path& home) {
    if (home.empty())
        return {};
    const fs::path exeName = Utf8ToPath(kCompilerName);
    const fs::path candidates[] = {
        home / "bin" / "easycl" / exeName,
        home / "bin" / exeName,
        home / "easycl" / exeName,
        home / exeName,
    };
    for (const auto& candidate : candidates) {
        if (IsRegularFile(candidate))
            return PathToUtf8(candidate.lexically_normal());
    }
    return {};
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

fs::path Utf8ToPath(std::string_view utf8) {
#if defined(_WIN32)
    return fs::path(easyc::text::Utf8ToWide(utf8));
#else
    return fs::path(utf8);
#endif
}

std::string PathToUtf8(const fs::path& path) {
#if defined(_WIN32)
    return easyc::text::WideToUtf8(path.wstring());
#else
    return path.string();
#endif
}

std::string GetEnvUtf8(const char* name) {
    if (name == nullptr || *name == '\0')
        return {};
#if defined(_WIN32)
    const std::wstring wideName = easyc::text::Utf8ToWide(name);
    const DWORD needed = ::GetEnvironmentVariableW(wideName.c_str(), nullptr, 0);
    if (needed == 0)
        return {};
    std::wstring value(needed, L'\0');
    const DWORD written = ::GetEnvironmentVariableW(wideName.c_str(), value.data(), needed);
    if (written == 0 || written >= needed)
        return {};
    value.resize(written);
    return easyc::text::WideToUtf8(value);
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}

std::vector<std::string> SplitEnvPaths(std::string_view value) {
    std::vector<std::string> items;
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t end = value.find(kEnvListSep, start);
        std::string part = TrimCopy(value.substr(
            start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (part.size() >= 2 && part.front() == '"' && part.back() == '"')
            part = part.substr(1, part.size() - 2);
        if (!part.empty())
            items.push_back(std::move(part));
        if (end == std::string_view::npos)
            break;
        start = end + 1;
    }
    return items;
}

fs::path CurrentExecutablePath() {
#if defined(_WIN32)
    std::wstring buffer(512, L'\0');
    while (true) {
        const DWORD length =
            ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
            return {};
        if (length < buffer.size()) {
            buffer.resize(length);
            return fs::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0)
        return {};
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
        return {};
    buffer.resize(std::char_traits<char>::length(buffer.c_str()));
    return fs::path(buffer);
#else
    std::error_code ec;
    fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path{} : exe;
#endif
}

fs::path PlatformUserConfigDir() {
#if defined(_WIN32)
    if (const std::string appData = GetEnvUtf8("APPDATA"); !appData.empty())
        return Utf8ToPath(appData) / "easy-core";
    if (const std::string profile = GetEnvUtf8("USERPROFILE"); !profile.empty())
        return Utf8ToPath(profile) / ".config" / "easy-core";
    return fs::path("easy-core");
#elif defined(__APPLE__)
    if (const std::string home = GetEnvUtf8("HOME"); !home.empty())
        return Utf8ToPath(home) / "Library" / "Application Support" / "easy-core";
    return fs::path(".easy-core");
#else
    if (const std::string xdg = GetEnvUtf8("XDG_CONFIG_HOME"); !xdg.empty())
        return Utf8ToPath(xdg) / "easy-core";
    if (const std::string home = GetEnvUtf8("HOME"); !home.empty())
        return Utf8ToPath(home) / ".config" / "easy-core";
    return fs::path(".easy-core");
#endif
}

fs::path ResolveSettingsPath(const fs::path& executableOverride) {
    if (const auto root = FindPortableRoot(executableOverride); !root.empty())
        return root / "config" / "settings.json";

    // 1) 显式环境变量 OPENEASY_CONFIG > EASYCORE_CONFIG
    for (const char* envVar : {"OPENEASY_CONFIG", "EASYCORE_CONFIG"}) {
        if (const std::string envConfig = TrimCopy(GetEnvUtf8(envVar)); !envConfig.empty()) {
            const bool endsWithSep = envConfig.back() == '\\' || envConfig.back() == '/';
            const fs::path path = Utf8ToPath(envConfig);
            if (endsWithSep || IsDirectory(path))
                return (path / "settings.json").lexically_normal();
            return path.lexically_normal();
        }
    }

    // 2) 本地/便携根目录：当前安装目录优先，其次 OPENEASY_HOME / EASYCORE_HOME
    std::vector<fs::path> portableRoots;
    for (const auto& root : CandidateHomeRoots(EffectiveExecutableDir(executableOverride)))
        portableRoots.push_back(root);
    for (const char* envVar : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
        if (const std::string envHome = TrimCopy(GetEnvUtf8(envVar)); !envHome.empty())
            portableRoots.push_back(Utf8ToPath(envHome).lexically_normal());
    }

    for (const auto& root : portableRoots) {
        const fs::path candidate = root / "config" / "settings.json";
        if (IsRegularFile(candidate))
            return candidate.lexically_normal();
    }
    for (const auto& root : portableRoots) {
        if (IsDirectory(root / "config") || PathExists(root / "portable"))
            return (root / "config" / "settings.json").lexically_normal();
    }

    // 3) 平台标准用户配置目录
    return (PlatformUserConfigDir() / "settings.json").lexically_normal();
}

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
    if (IsRegularFile(path))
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

std::string ResolveSupportLibraryDir(std::string* source, bool requireCoreMarker) {
    return ResolveSupportLibraryDir(source, requireCoreMarker, fs::path{});
}

std::string ResolveSupportLibraryDir(std::string* source, bool requireCoreMarker,
                                     const fs::path& executableOverride) {
    if (source != nullptr)
        source->clear();

    if (const auto root = FindPortableRoot(executableOverride); !root.empty()) {
        for (const fs::path& lib : {root / "libs", root / "lib" / "win32"}) {
            if (HasRuntimeLibrary(lib)) {
                if (source != nullptr) *source = "便携包目录";
                return NormalizeDirectoryPath(PathToUtf8(lib.lexically_normal()));
            }
        }
        return {};
    }

    // 1) 显式环境变量：OPENEASY_LIB_DIR > EASYCORE_LIB_DIR > OPENEASY_HOME
    struct EnvCandidate {
        const char* name;
        const char* label;
        bool isDirectLib;
    };
    static constexpr EnvCandidate kPrimaryEnvCandidates[] = {
        {"OPENEASY_LIB_DIR", "环境变量 OPENEASY_LIB_DIR", true},
        {"EASYCORE_LIB_DIR", "环境变量 EASYCORE_LIB_DIR", true},
        {"OPENEASY_HOME", "环境变量 OPENEASY_HOME", false},
    };
    for (const auto& candidate : kPrimaryEnvCandidates) {
        const std::string value = TrimCopy(GetEnvUtf8(candidate.name));
        if (value.empty())
            continue;
        const std::string resolved =
            ResolveCoreLibFromBase(Utf8ToPath(value), candidate.isDirectLib, requireCoreMarker);
        if (!resolved.empty()) {
            if (source != nullptr)
                *source = candidate.label;
            return resolved;
        }
    }

    // 2) settings.json 中的显式 paths.libDir / paths.home
    const fs::path settingsPath = ResolveSettingsPath(executableOverride);
    if (IsRegularFile(settingsPath)) {
        AppSettings settings;
        if (LoadSettingsFile(settingsPath, settings)) {
            if (const std::string dir = TrimCopy(settings.paths.libDir); !dir.empty()) {
                const std::string resolved =
                    ResolveCoreLibFromBase(Utf8ToPath(dir), true, requireCoreMarker);
                if (!resolved.empty()) {
                    if (source != nullptr)
                        *source = "配置文件 paths.libDir";
                    return resolved;
                }
            }
            if (const std::string home = TrimCopy(settings.paths.home); !home.empty()) {
                const std::string resolved =
                    ResolveCoreLibFromBase(Utf8ToPath(home), false, requireCoreMarker);
                if (!resolved.empty()) {
                    if (source != nullptr)
                        *source = "配置文件 paths.home";
                    return resolved;
                }
            }
        }
    }

    // 3) 正式发行的 easycl/ 与 libs/（或旧版 lib/）同级，优先于历史遗留 EASYCORE_HOME，
    // 确保命令行直接调用当前安装的 easycl.exe 时不会被旧版环境变量劫持。
    const auto exeDir = EffectiveExecutableDir(executableOverride);
    const auto bundled = EqualsAsciiNoCase(PathToUtf8(exeDir.filename()), "easycl");
    for (const auto& root : CandidateHomeRoots(exeDir)) {
        const fs::path base = bundled ? exeDir.parent_path() : root;
        for (const fs::path& dir : {base / "libs", base / "lib" / "win32"}) {
            if (HasRuntimeLibrary(dir)) {
                if (source != nullptr) *source = "随附运行库目录";
                return NormalizeDirectoryPath(PathToUtf8(dir.lexically_normal()));
            }
        }
        if (bundled) break;
        // 开发构建 easycl/build-x86 与工作区 bin/ 共用同一发行布局。
        for (const fs::path& dev : {root / "bin" / "libs", root / "bin" / "lib" / "win32"}) {
            if (HasRuntimeLibrary(dev)) {
                if (source != nullptr) *source = "工作区运行库目录";
                return NormalizeDirectoryPath(PathToUtf8(dev.lexically_normal()));
            }
        }
    }

    // 4) 历史兼容环境变量兜底（须通过有效运行库布局校验）
    static constexpr EnvCandidate kLegacyEnvCandidates[] = {
        {"EASYCORE_HOME", "环境变量 EASYCORE_HOME", false},
        {"EASY_TOOLCHAIN_ROOT", "环境变量 EASY_TOOLCHAIN_ROOT", false},
    };
    for (const auto& candidate : kLegacyEnvCandidates) {
        const std::string value = TrimCopy(GetEnvUtf8(candidate.name));
        if (value.empty())
            continue;
        const std::string resolved =
            ResolveCoreLibFromBase(Utf8ToPath(value), candidate.isDirectLib, requireCoreMarker);
        if (!resolved.empty()) {
            if (source != nullptr)
                *source = candidate.label;
            return resolved;
        }
    }
    return {};
}

std::string ResolveHomeDir(std::string* source, const fs::path& executableOverride) {
    if (source != nullptr)
        source->clear();

    if (const auto root = FindPortableRoot(executableOverride); !root.empty()) {
        if (source != nullptr)
            *source = "便携包目录";
        return NormalizeDirectoryPath(PathToUtf8(root));
    }

    // 1) OPENEASY_HOME（须存在有效目录，避免失效路径阻断随附目录发现）
    if (const auto home = TrimCopy(GetEnvUtf8("OPENEASY_HOME")); !home.empty()) {
        const fs::path p = Utf8ToPath(home).lexically_normal();
        if (!ResolveCoreLibFromBase(p, false, true).empty() || IsDirectory(p / "libs") || IsDirectory(p / "easycl")) {
            if (source != nullptr)
                *source = "环境变量 OPENEASY_HOME";
            return NormalizeDirectoryPath(PathToUtf8(p));
        }
    }

    const fs::path settingsPath = ResolveSettingsPath(executableOverride);
    if (IsRegularFile(settingsPath)) {
        AppSettings settings;
        if (LoadSettingsFile(settingsPath, settings)) {
            if (const std::string home = TrimCopy(settings.paths.home); !home.empty()) {
                if (source != nullptr)
                    *source = "配置文件 paths.home";
                return NormalizeDirectoryPath(PathToUtf8(Utf8ToPath(home).lexically_normal()));
            }
        }
    }

    // 2) 随附运行库推导（优先于遗留 EASYCORE_HOME，确保独立安装不被旧变量串台）
    std::string libSource;
    const std::string libDir = ResolveSupportLibraryDir(&libSource, true, executableOverride);
    if (!libDir.empty()) {
        const fs::path path = edk::pkg::install_root_from_lib_dir(Utf8ToPath(StripTrailingSeparators(libDir)));
        if (source != nullptr)
            *source = libSource;
        return NormalizeDirectoryPath(PathToUtf8(path.lexically_normal()));
    }

    // 3) 历史兼容环境变量兜底
    for (const char* envVar : {"EASYCORE_HOME", "EASY_TOOLCHAIN_ROOT"}) {
        if (const auto home = TrimCopy(GetEnvUtf8(envVar)); !home.empty()) {
            const fs::path p = Utf8ToPath(home).lexically_normal();
            if (IsDirectory(p)) {
                if (source != nullptr)
                    *source = std::string("环境变量 ") + envVar;
                return NormalizeDirectoryPath(PathToUtf8(p));
            }
        }
    }

    const fs::path exeDir = EffectiveExecutableDir(executableOverride);
    if (!exeDir.empty()) {
        fs::path root = exeDir;
        if (EqualsAsciiNoCase(PathToUtf8(root.filename()), "easycl"))
            root = root.parent_path();
        if (EqualsAsciiNoCase(PathToUtf8(root.filename()), "bin"))
            root = root.parent_path();
        if (source != nullptr)
            *source = "可执行文件相对目录";
        return NormalizeDirectoryPath(PathToUtf8(root.lexically_normal()));
    }
    return {};
}

std::string ResolveCompilerPath(std::string* source, const fs::path& executableOverride) {
    if (source != nullptr)
        source->clear();

    if (const auto root = FindPortableRoot(executableOverride); !root.empty()) {
        auto compiler = ResolveCompilerFromHome(root);
        if (!compiler.empty() && source != nullptr)
            *source = "便携包目录";
        return compiler;
    }

    // 1) 显式环境变量：OPENEASY_COMPILER > EASYCORE_COMPILER > OPENEASY_HOME
    for (const char* envVar : {"OPENEASY_COMPILER", "EASYCORE_COMPILER"}) {
        if (const std::string envCompiler = TrimCopy(GetEnvUtf8(envVar)); !envCompiler.empty()) {
            if (const std::string resolved = ResolveCompilerFromHint(envCompiler); !resolved.empty()) {
                if (source != nullptr)
                    *source = std::string("环境变量 ") + envVar;
                return resolved;
            }
        }
    }
    if (const std::string envHome = TrimCopy(GetEnvUtf8("OPENEASY_HOME")); !envHome.empty()) {
        if (const std::string resolved = ResolveCompilerFromHome(Utf8ToPath(envHome)); !resolved.empty()) {
            if (source != nullptr)
                *source = "环境变量 OPENEASY_HOME";
            return resolved;
        }
    }

    // 2) settings.json 中的 paths.compiler / paths.home
    const fs::path settingsPath = ResolveSettingsPath(executableOverride);
    if (IsRegularFile(settingsPath)) {
        AppSettings settings;
        if (LoadSettingsFile(settingsPath, settings)) {
            if (const std::string cfgCompiler = TrimCopy(settings.paths.compiler); !cfgCompiler.empty()) {
                if (const std::string resolved = ResolveCompilerFromHint(cfgCompiler); !resolved.empty()) {
                    if (source != nullptr)
                        *source = "配置文件 paths.compiler";
                    return resolved;
                }
            }
            if (const std::string cfgHome = TrimCopy(settings.paths.home); !cfgHome.empty()) {
                if (const std::string resolved = ResolveCompilerFromHome(Utf8ToPath(cfgHome)); !resolved.empty()) {
                    if (source != nullptr)
                        *source = "配置文件 paths.home";
                    return resolved;
                }
            }
        }
    }

    // 3) 相对当前可执行文件目录
    const fs::path exeDir = EffectiveExecutableDir(executableOverride);
    if (!exeDir.empty()) {
        const fs::path exeName = Utf8ToPath(kCompilerName);
        const fs::path candidates[] = {
            exeDir / "easycl" / exeName,
            exeDir / exeName,
            exeDir.parent_path() / "bin" / "easycl" / exeName,
            exeDir.parent_path() / "easycl" / exeName,
        };
        for (const auto& candidate : candidates) {
            if (IsRegularFile(candidate)) {
                if (source != nullptr)
                    *source = "随附编译器目录";
                return PathToUtf8(candidate.lexically_normal());
            }
        }
    }

    // 4) 历史兼容环境变量 EASYCORE_HOME 兜底
    if (const std::string envHome = TrimCopy(GetEnvUtf8("EASYCORE_HOME")); !envHome.empty()) {
        if (const std::string resolved = ResolveCompilerFromHome(Utf8ToPath(envHome)); !resolved.empty()) {
            if (source != nullptr)
                *source = "环境变量 EASYCORE_HOME";
            return resolved;
        }
    }

    return {};
}

std::vector<std::string> ResolveModuleDirs(const fs::path& executableOverride) {
    std::vector<std::string> dirs;
    auto pushUnique = [&](const std::string& raw) {
        const std::string trimmed = TrimCopy(raw);
        if (trimmed.empty())
            return;
        const std::string normalized = StripTrailingSeparators(PathToUtf8(Utf8ToPath(trimmed).lexically_normal()));
        for (const auto& existing : dirs) {
#if defined(_WIN32)
            if (EqualsAsciiNoCase(existing, normalized))
                return;
#else
            if (existing == normalized)
                return;
#endif
        }
        dirs.push_back(normalized);
    };

    const auto portable = FindPortableRoot(executableOverride);
    if (!portable.empty()) {
        AppSettings settings;
        if (LoadSettingsFile(portable / "config" / "settings.json", settings)) {
            for (const auto& item : settings.paths.moduleDirs) {
                const auto dir = Utf8ToPath(item).lexically_normal();
                if (!dir.empty() && !dir.has_root_path() && *dir.begin() != "..")
                    pushUnique(PathToUtf8(portable / dir));
            }
        }
        if (const auto ecom = portable / "ecom"; IsDirectory(ecom))
            pushUnique(PathToUtf8(ecom));
        return dirs;
    }

    // 1) 环境变量：OPENEASY_MODULE_PATH 优先，向后兼容 EASYCORE_MODULE_PATH / EASYC_MODULE_PATH
    for (const char* envName : {"OPENEASY_MODULE_PATH", "EASYCORE_MODULE_PATH", "EASYC_MODULE_PATH"}) {
        for (const auto& item : SplitEnvPaths(GetEnvUtf8(envName)))
            pushUnique(item);
    }

    // 2) settings.json 的 paths.moduleDirs
    const fs::path settingsPath = ResolveSettingsPath(executableOverride);
    if (IsRegularFile(settingsPath)) {
        AppSettings settings;
        if (LoadSettingsFile(settingsPath, settings)) {
            for (const auto& item : settings.paths.moduleDirs)
                pushUnique(item);
        }
    }

    // 3) 工具链根目录下的 ecom
    if (const std::string homeDir = ResolveHomeDir(nullptr, executableOverride); !homeDir.empty()) {
        const fs::path ecom = Utf8ToPath(homeDir) / "ecom";
        if (IsDirectory(ecom))
            pushUnique(PathToUtf8(ecom));
    }

    return dirs;
}

}  // namespace easyc::config
