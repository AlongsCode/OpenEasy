#include "mcp_server.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <easy_libmeta/meta_catalog.hpp>
#include <yyjson/yyjson.h>

#include "easyc/util/text.hpp"
#include "easyc/version.hpp"

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace easyc::cli {
namespace {

namespace fs = std::filesystem;

struct DocDeleter {
    void operator()(yyjson_doc* d) const noexcept {
        if (d) yyjson_doc_free(d);
    }
};
struct MutDocDeleter {
    void operator()(yyjson_mut_doc* d) const noexcept {
        if (d) yyjson_mut_doc_free(d);
    }
};
using DocPtr = std::unique_ptr<yyjson_doc, DocDeleter>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, MutDocDeleter>;

fs::path path_from_utf8(std::string_view text) {
#if defined(_WIN32)
    return fs::path(easyc::text::Utf8ToWide(std::string(text)));
#else
    return fs::path(std::string(text));
#endif
}

std::string path_to_utf8(const fs::path& p) {
#if defined(_WIN32)
    return easyc::text::WideToUtf8(p.wstring());
#else
    return p.string();
#endif
}

std::string trim_copy(std::string_view s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}

std::string lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(c < 128u ? std::tolower(c) : c));
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

bool is_safe_leaf(std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '\0') return false;
    }
    return name.find("..") == std::string_view::npos;
}

bool read_file_utf8_capped(const fs::path& p, size_t max_bytes, std::string& out) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || ec) return false;
    const auto sz = fs::file_size(p, ec);
    if (ec || sz > max_bytes) return false;
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    out.assign(static_cast<size_t>(sz), '\0');
    if (sz > 0) in.read(out.data(), static_cast<std::streamsize>(sz));
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB &&
        static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

void parse_skill_frontmatter(std::string_view content, std::string& out_name, std::string& out_desc) {
    size_t pos = 0;
    auto next_line = [&](std::string_view& line) -> bool {
        if (pos >= content.size()) return false;
        size_t nl = content.find('\n', pos);
        if (nl == std::string_view::npos) nl = content.size();
        line = content.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = (nl < content.size()) ? (nl + 1) : nl;
        return true;
    };
    std::string_view first;
    if (!next_line(first) || trim_copy(first) != "---") return;
    std::string_view line;
    while (next_line(line)) {
        if (trim_copy(line) == "---") break;
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        const std::string key = lower_ascii(trim_copy(line.substr(0, colon)));
        std::string val = trim_copy(line.substr(colon + 1));
        if (val.size() >= 2 &&
            ((val.front() == '"' && val.back() == '"') ||
             (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }
        if (key == "name" && !val.empty()) out_name = val;
        else if (key == "description" && !val.empty()) out_desc = val;
    }
}

void add_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

std::string dump_doc(yyjson_mut_doc* doc) {
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(doc, 0, nullptr, &len, nullptr);
    if (!raw) return "{}";
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::string get_str_arg(yyjson_val* obj, const char* key, std::string_view fallback = {}) {
    if (!obj || !yyjson_is_obj(obj)) return std::string(fallback);
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_str(v)) return std::string(yyjson_get_str(v), yyjson_get_len(v));
    return std::string(fallback);
}

bool get_bool_arg(yyjson_val* obj, const char* key, bool fallback = false) {
    if (!obj || !yyjson_is_obj(obj)) return fallback;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_bool(v)) return yyjson_get_bool(v);
    return fallback;
}

int64_t get_int_arg(yyjson_val* obj, const char* key, int64_t fallback = 0) {
    if (!obj || !yyjson_is_obj(obj)) return fallback;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v && yyjson_is_int(v)) return yyjson_get_sint(v);
    if (v && yyjson_is_num(v)) return static_cast<int64_t>(yyjson_get_num(v));
    return fallback;
}

std::string data_type_label(edk::abi::data_type_t dt, const easy_libmeta::LibraryMeta* owner_lib = nullptr) {
    const bool is_ary = (dt & edk::abi::dt_is_ary) != 0u;
    const edk::abi::data_type_t base = dt & ~edk::abi::dt_is_ary;
    std::string label;
    switch (base) {
        case edk::abi::sdt_null: label = "无"; break;
        case edk::abi::sdt_byte: label = "字节型"; break;
        case edk::abi::sdt_short: label = "短整数型"; break;
        case edk::abi::sdt_int: label = "整数型"; break;
        case edk::abi::sdt_int64: label = "长整数型"; break;
        case edk::abi::sdt_uint16: label = "无符号短整数型"; break;
        case edk::abi::sdt_uint32: label = "无符号整数型"; break;
        case edk::abi::sdt_uint64: label = "无符号长整数型"; break;
        case edk::abi::sdt_float: label = "小数型"; break;
        case edk::abi::sdt_double: label = "双精度小数型"; break;
        case edk::abi::sdt_bool: label = "逻辑型"; break;
        case edk::abi::sdt_date_time: label = "日期时间型"; break;
        case edk::abi::sdt_sub_ptr: label = "子程序指针"; break;
        case edk::abi::sdt_text: label = "文本型"; break;
        case edk::abi::sdt_bin: label = "字节集"; break;
        case edk::abi::sdt_all: label = "通用型"; break;
        case edk::abi::sdt_int_ptr: label = "整数指针型"; break;
        case edk::abi::sdt_ptr: label = "无符号指针型"; break;
        case edk::abi::kJsonDataType: label = "JSON"; break;
        case edk::abi::kErrorInfoDataType: label = "错误信息"; break;
        case edk::abi::kTimerDataType: label = "定时器"; break;
        default: break;
    }
    if (label.empty() && owner_lib && base >= 1u && base <= owner_lib->types.size()) {
        const auto& t = owner_lib->types[base - 1u];
        if (!t.name.empty()) label = t.name;
    }
    if (label.empty()) {
        const uint32_t low = base & 0xFFFFu;
        if (owner_lib && low >= 1u && low <= owner_lib->types.size()) {
            const auto& t = owner_lib->types[low - 1u];
            if (!t.name.empty()) label = t.name;
        }
    }
    if (label.empty()) {
        std::ostringstream oss;
        oss << "0x" << std::hex << std::uppercase << base;
        label = oss.str();
    }
    if (is_ary) label += "数组";
    return label;
}

struct McpSkillEntry {
    std::string name;
    std::string description;
    std::string source;        // "builtin" | "library"
    std::string library_stem;  // non-empty for libs/<stem>/SKILL.md
    fs::path    path;
};

fs::path get_self_exe_path() {
#if defined(_WIN32)
    wchar_t buf[32768] = {};
    const DWORD n = ::GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) return fs::path(buf);
    return {};
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec);
#endif
}

struct McpContext {
    fs::path self_exe;
    fs::path toolchain_root;
    fs::path libs_dir;
    fs::path ai_dir;
    easy_libmeta::LibraryMetaCatalog catalog;
    std::vector<McpSkillEntry> skills;
    bool loaded = false;

    void init(const std::string& toolchain_override) {
        self_exe = get_self_exe_path();
        std::error_code ec;
        std::vector<fs::path> candidates;
        if (!toolchain_override.empty()) {
            candidates.push_back(path_from_utf8(toolchain_override));
        }
#if defined(_WIN32)
        auto push_env = [&](const wchar_t* var) {
            wchar_t buf[32768] = {};
            const DWORD n = ::GetEnvironmentVariableW(var, buf, static_cast<DWORD>(std::size(buf)));
            if (n > 0 && n < std::size(buf)) candidates.emplace_back(buf);
        };
        push_env(L"EASYCORE_HOME");
        push_env(L"EASY_TOOLCHAIN_ROOT");
#else
        if (const char* e = std::getenv("EASYCORE_HOME"); e && *e) candidates.emplace_back(e);
#endif
        if (!self_exe.empty()) {
            fs::path cur = self_exe.parent_path();
            for (int i = 0; i < 6 && !cur.empty(); ++i) {
                candidates.push_back(cur);
                candidates.push_back(cur / "bin");
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
        for (const auto& c : candidates) {
            if (toolchain_root.empty() && fs::is_directory(c / "libs", ec)) {
                toolchain_root = fs::weakly_canonical(c, ec);
                if (ec) toolchain_root = c;
                libs_dir = toolchain_root / "libs";
            }
            if (ai_dir.empty()) {
                if (fs::is_directory(c / "ai" / "skills", ec) || fs::is_regular_file(c / "ai" / "AGENTS.md", ec)) {
                    ai_dir = c / "ai";
                } else if (fs::is_directory(c / "tools" / "ai" / "skills", ec)) {
                    ai_dir = c / "tools" / "ai";
                }
            }
        }
    }

    void ensure_loaded() {
        if (loaded) return;
        loaded = true;
        std::error_code ec;
        if (!libs_dir.empty() && fs::is_directory(libs_dir, ec)) {
            (void)catalog.scan_directory(libs_dir, true);
        }

        std::map<std::string, McpSkillEntry> by_name;
        auto scan_lib_dir = [&](const fs::path& dir) {
            if (dir.empty() || !fs::is_directory(dir, ec)) return;
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code iec;
                if (!it->is_directory(iec) || iec) continue;
                const std::string stem = path_to_utf8(it->path().filename());
                if (!is_safe_leaf(stem)) continue;
                const fs::path md = it->path() / "SKILL.md";
                std::string text;
                if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
                McpSkillEntry e;
                e.name = "lib-" + stem;
                parse_skill_frontmatter(text, e.name, e.description);
                if (!is_safe_leaf(e.name)) e.name = "lib-" + stem;
                e.source = "library";
                e.library_stem = stem;
                e.path = md;
                by_name[e.name] = std::move(e);
            }
        };

        scan_lib_dir(libs_dir);
        if (!toolchain_root.empty() && fs::is_directory(toolchain_root.parent_path() / "thirdrt", ec)) {
            scan_lib_dir(toolchain_root.parent_path() / "thirdrt");
        }

        if (!ai_dir.empty() && fs::is_directory(ai_dir / "skills", ec)) {
            for (fs::directory_iterator it(ai_dir / "skills", ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code iec;
                if (!it->is_directory(iec) || iec) continue;
                const std::string dir_name = path_to_utf8(it->path().filename());
                if (!is_safe_leaf(dir_name)) continue;
                const fs::path md = it->path() / "SKILL.md";
                std::string text;
                if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
                McpSkillEntry e;
                e.name = dir_name;
                parse_skill_frontmatter(text, e.name, e.description);
                if (!is_safe_leaf(e.name)) e.name = dir_name;
                e.source = "builtin";
                e.path = md;
                by_name[e.name] = std::move(e);
            }
        }
        for (auto& [_, entry] : by_name) {
            skills.push_back(std::move(entry));
        }
    }

    const McpSkillEntry* find_skill_for_library(std::string_view stem) const {
        const std::string low = lower_ascii(trim_copy(stem));
        if (low.empty()) return nullptr;
        for (const auto& s : skills) {
            if (!s.library_stem.empty() && lower_ascii(s.library_stem) == low) return &s;
        }
        return nullptr;
    }

    const McpSkillEntry* find_skill(std::string_view name) const {
        const std::string trimmed = trim_copy(name);
        if (!is_safe_leaf(trimmed)) return nullptr;
        for (const auto& s : skills) {
            if (s.name == trimmed) return &s;
        }
        const std::string low = lower_ascii(trimmed);
        for (const auto& s : skills) {
            if (lower_ascii(s.name) == low) return &s;
            if (!s.library_stem.empty() &&
                (lower_ascii(s.library_stem) == low || lower_ascii("lib-" + s.library_stem) == low)) {
                return &s;
            }
        }
        return nullptr;
    }
};

#if defined(_WIN32)
std::wstring quote_win_arg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool run_self_cli(const fs::path& exe_path,
                  const std::vector<std::string>& args,
                  std::string& out_stdout,
                  std::string& out_stderr,
                  int& out_exit_code) {
    out_stdout.clear();
    out_stderr.clear();
    out_exit_code = -1;
    if (exe_path.empty()) {
        out_stderr = "无法定位 easycl 可执行文件路径。";
        return false;
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE out_r = nullptr, out_w = nullptr;
    HANDLE err_r = nullptr, err_w = nullptr;
    if (!::CreatePipe(&out_r, &out_w, &sa, 0)) {
        out_stderr = "CreatePipe(stdout) 失败。";
        return false;
    }
    if (!::CreatePipe(&err_r, &err_w, &sa, 0)) {
        ::CloseHandle(out_r);
        ::CloseHandle(out_w);
        out_stderr = "CreatePipe(stderr) 失败。";
        return false;
    }
    ::SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdline = quote_win_arg(exe_path.wstring());
    for (const auto& a : args) {
        cmdline.push_back(L' ');
        cmdline += quote_win_arg(easyc::text::Utf8ToWide(a));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = INVALID_HANDLE_VALUE;
    si.hStdOutput = out_w;
    si.hStdError = err_w;

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        exe_path.wstring().c_str(),
        cmdline.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);
    ::CloseHandle(out_w);
    ::CloseHandle(err_w);
    if (!ok) {
        ::CloseHandle(out_r);
        ::CloseHandle(err_r);
        out_stderr = "CreateProcessW 启动子进程失败，错误码 " + std::to_string(::GetLastError());
        return false;
    }

    auto drain_pipe = [](HANDLE h, std::string& dst) {
        std::array<char, 8192> buf{};
        DWORD got = 0;
        while (::ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got > 0) {
            dst.append(buf.data(), got);
        }
    };
    std::thread err_thread(drain_pipe, err_r, std::ref(out_stderr));
    drain_pipe(out_r, out_stdout);
    err_thread.join();

    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    ::GetExitCodeProcess(pi.hProcess, &code);
    out_exit_code = static_cast<int>(code);

    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(out_r);
    ::CloseHandle(err_r);
    return true;
}
#else
bool run_self_cli(const fs::path& exe_path,
                  const std::vector<std::string>& args,
                  std::string& out_stdout,
                  std::string& out_stderr,
                  int& out_exit_code) {
    out_stdout.clear();
    out_stderr.clear();
    out_exit_code = -1;
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) return false;
    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        std::vector<char*> argv;
        std::string exe_s = exe_path.string();
        argv.push_back(exe_s.data());
        std::vector<std::string> copy = args;
        for (auto& s : copy) argv.push_back(s.data());
        argv.push_back(nullptr);
        execv(exe_s.c_str(), argv.data());
        _exit(127);
    }
    close(out_pipe[1]);
    close(err_pipe[1]);
    auto drain_fd = [](int fd, std::string& dst) {
        std::array<char, 8192> buf{};
        ssize_t n = 0;
        while ((n = read(fd, buf.data(), buf.size())) > 0) dst.append(buf.data(), static_cast<size_t>(n));
    };
    std::thread err_t(drain_fd, err_pipe[0], std::ref(out_stderr));
    drain_fd(out_pipe[0], out_stdout);
    err_t.join();
    close(out_pipe[0]);
    close(err_pipe[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    out_exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    return true;
}
#endif

struct ToolResult {
    bool is_error = false;
    std::string text;
};

ToolResult handle_list_libraries(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string q = trim_copy(get_str_arg(args, "query"));
    const bool only_with_skill = get_bool_arg(args, "only_with_skill", false);

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "toolchainRoot", path_to_utf8(ctx.toolchain_root));
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "libraries");
    size_t count = 0;
    for (const auto& lib : ctx.catalog.libraries()) {
        const McpSkillEntry* sk = ctx.find_skill_for_library(lib.file_stem);
        if (only_with_skill && !sk) continue;
        if (!q.empty() && !contains_ci(lib.file_stem, q) && !contains_ci(lib.name, q) &&
            !contains_ci(lib.explain, q)) {
            continue;
        }
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), o, "stem", lib.file_stem);
        add_str(m.get(), o, "name", lib.name);
        add_str(m.get(), o, "version",
                std::to_string(lib.version.major) + "." + std::to_string(lib.version.minor));
        yyjson_mut_obj_add_uint(m.get(), o, "commands", lib.commands.size());
        yyjson_mut_obj_add_uint(m.get(), o, "types", lib.types.size());
        yyjson_mut_obj_add_uint(m.get(), o, "constants", lib.constants.size());
        yyjson_mut_obj_add_uint(m.get(), o, "attributes", lib.attr_schemas.size());
        if (sk) {
            yyjson_mut_obj_add_bool(m.get(), o, "hasSkill", true);
            add_str(m.get(), o, "skillName", sk->name);
        }
        if (!lib.explain.empty()) {
            const size_t nl = lib.explain.find('\n');
            std::string brief = (nl == std::string::npos) ? lib.explain : lib.explain.substr(0, nl);
            if (brief.size() > 160) {
                size_t cut = 160;
                while (cut > 0 && (static_cast<unsigned char>(brief[cut]) & 0xC0u) == 0x80u) --cut;
                brief.resize(cut);
            }
            add_str(m.get(), o, "explain", brief);
        }
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "total", count);
    return {false, dump_doc(m.get())};
}

ToolResult handle_list_skills(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string lib_filter = trim_copy(get_str_arg(args, "library"));
    const std::string source_filter = lower_ascii(trim_copy(get_str_arg(args, "source")));

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "skills");
    size_t count = 0;
    for (const auto& s : ctx.skills) {
        if (!source_filter.empty() && s.source != source_filter) continue;
        if (!lib_filter.empty()) {
            if (s.library_stem.empty()) continue;
            if (!contains_ci(s.library_stem, lib_filter) && !contains_ci(s.name, lib_filter)) continue;
        }
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), o, "name", s.name);
        add_str(m.get(), o, "source", s.source);
        if (!s.library_stem.empty()) add_str(m.get(), o, "library", s.library_stem);
        add_str(m.get(), o, "description", s.description);
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "total", count);
    return {false, dump_doc(m.get())};
}

ToolResult handle_read_skill(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string name = trim_copy(get_str_arg(args, "name"));
    if (name.empty()) {
        return {true, "请提供技能名称（name），例如 e26-modern-syntax、lib-esql 或支持库短名 esql。"};
    }
    const McpSkillEntry* sk = ctx.find_skill(name);
    if (!sk) {
        return {true, "未找到名为“" + name + "”的技能，请先调用 openeasy_list_skills 查看可用列表。"};
    }
    std::string content;
    if (!read_file_utf8_capped(sk->path, 256u * 1024u, content)) {
        return {true, "无法读取技能文件：" + path_to_utf8(sk->path)};
    }
    return {false, content};
}

ToolResult handle_search_sdk(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string query = trim_copy(get_str_arg(args, "query"));
    const std::string kind = lower_ascii(trim_copy(get_str_arg(args, "kind", "all")));
    const std::string lib_filter = trim_copy(get_str_arg(args, "library"));
    const size_t limit = static_cast<size_t>(std::clamp<int64_t>(get_int_arg(args, "limit", 25), 1, 60));

    std::vector<std::string> tokens;
    {
        const std::string q_low = lower_ascii(query);
        size_t pos = 0;
        while (pos < q_low.size()) {
            while (pos < q_low.size() && (q_low[pos] == ' ' || q_low[pos] == '\t' || q_low[pos] == '.')) ++pos;
            const size_t st = pos;
            while (pos < q_low.size() && q_low[pos] != ' ' && q_low[pos] != '\t' && q_low[pos] != '.') ++pos;
            if (pos > st) tokens.push_back(q_low.substr(st, pos - st));
        }
    }
    const std::string eff_q = (tokens.size() == 1) ? tokens.front() : lower_ascii(query);

    auto score = [&](std::string_view primary, std::string_view secondary, std::string_view tertiary) -> int32_t {
        if (tokens.empty()) return 10;
        const std::string p = lower_ascii(primary);
        const std::string s = lower_ascii(secondary);
        const std::string t = lower_ascii(tertiary);
        if (p == eff_q || (!s.empty() && s == eff_q)) return 100;
        int32_t total = 0;
        for (const auto& tok : tokens) {
            if (p == tok || (!s.empty() && s == tok)) total += 60;
            else if (p.starts_with(tok) || (!s.empty() && s.starts_with(tok))) total += 40;
            else if (p.find(tok) != std::string::npos || (!s.empty() && s.find(tok) != std::string::npos)) total += 24;
            else if (t.find(tok) != std::string::npos) total += 8;
            else return 0;
        }
        return total;
    };

    struct Hit {
        int32_t score = 0;
        std::string sort_name;
        std::string lib_stem;
        std::string kind_str;
        std::function<void(yyjson_mut_doc*, yyjson_mut_val*)> write;
    };
    std::vector<Hit> hits;

    const bool want_all = kind.empty() || kind == "all";
    const bool want_cmd = want_all || kind == "command";
    const bool want_method = want_all || kind == "method" || kind == "command";
    const bool want_type = want_all || kind == "type" || kind == "control";
    const bool want_const = want_all || kind == "constant";
    const bool want_attr = want_all || kind == "attribute";

    for (const auto& lib : ctx.catalog.libraries()) {
        if (!lib_filter.empty() && !contains_ci(lib.file_stem, lib_filter) && !contains_ci(lib.name, lib_filter)) {
            continue;
        }
        std::set<std::int32_t> method_indices;
        for (const auto& t : lib.types) {
            for (auto mid : t.method_cmd_ids) method_indices.insert(mid);
        }

        if (want_cmd) {
            for (const auto& cmd : lib.commands) {
                if ((cmd.state & static_cast<uint16_t>(edk::abi::CommandState::Hidden)) != 0u) continue;
                if (method_indices.contains(cmd.index)) continue;
                const int32_t sc = score(cmd.name, cmd.english, cmd.explain);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::CommandMeta* cptr = &cmd;
                hits.push_back({sc + 5, cmd.name, lib.file_stem, "command",
                    [lptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "command");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", cptr->name);
                        if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                        add_str(d, o, "returnType", data_type_label(cptr->return_type, lptr));
                        yyjson_mut_val* aa = yyjson_mut_obj_add_arr(d, o, "args");
                        for (const auto& a : cptr->args) {
                            yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, aa);
                            add_str(d, ao, "name", a.name);
                            add_str(d, ao, "type", data_type_label(a.type, lptr));
                            yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0u);
                            yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0u);
                            if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                        }
                        if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                    }});
            }
        }

        for (const auto& t : lib.types) {
            if ((t.state & edk::abi::ldt_is_hided) != 0u) continue;
            if (want_type) {
                const int32_t sc = score(t.name, t.english, t.explain);
                if (sc > 0) {
                    const easy_libmeta::LibraryMeta* lptr = &lib;
                    const easy_libmeta::TypeMeta* tptr = &t;
                    const bool is_ctrl = t.has_interface ||
                                         ((t.state & (edk::abi::ldt_win_unit | edk::abi::ldt_universal_unit)) != 0u);
                    hits.push_back({sc + 10, t.name, lib.file_stem, is_ctrl ? "control" : "type",
                        [lptr, tptr, is_ctrl](yyjson_mut_doc* d, yyjson_mut_val* o) {
                            add_str(d, o, "kind", is_ctrl ? "control" : "type");
                            add_str(d, o, "library", lptr->file_stem);
                            add_str(d, o, "name", tptr->name);
                            if (!tptr->english.empty()) add_str(d, o, "english", tptr->english);
                            if (!tptr->explain.empty()) add_str(d, o, "explain", tptr->explain);
                            yyjson_mut_val* ma = yyjson_mut_obj_add_arr(d, o, "methods");
                            for (auto mid : tptr->method_cmd_ids) {
                                if (mid >= 0 && static_cast<size_t>(mid) < lptr->commands.size()) {
                                    const auto& mc = lptr->commands[static_cast<size_t>(mid)];
                                    if (!mc.name.empty()) {
                                        yyjson_mut_arr_add_strncpy(d, ma, mc.name.data(), mc.name.size());
                                    }
                                }
                            }
                            if (!tptr->properties.empty()) {
                                yyjson_mut_val* pa = yyjson_mut_obj_add_arr(d, o, "properties");
                                for (const auto& p : tptr->properties) {
                                    yyjson_mut_arr_add_strncpy(d, pa, p.name.data(), p.name.size());
                                }
                            }
                            if (!tptr->events.empty()) {
                                yyjson_mut_val* ea = yyjson_mut_obj_add_arr(d, o, "events");
                                for (const auto& e : tptr->events) {
                                    yyjson_mut_arr_add_strncpy(d, ea, e.name.data(), e.name.size());
                                }
                            }
                        }});
                }
            }

            if (want_method) {
                for (auto mid : t.method_cmd_ids) {
                    if (mid < 0 || static_cast<size_t>(mid) >= lib.commands.size()) continue;
                    const auto& mc = lib.commands[static_cast<size_t>(mid)];
                    if ((mc.state & static_cast<uint16_t>(edk::abi::CommandState::Hidden)) != 0u) continue;
                    const std::string combo = t.name + "." + mc.name;
                    const std::string en_combo = (!t.english.empty() && !mc.english.empty())
                                                     ? (t.english + "." + mc.english)
                                                     : mc.english;
                    const int32_t sc = std::max(score(combo, en_combo, mc.explain),
                                                score(mc.name, mc.english, mc.explain));
                    if (sc <= 0) continue;
                    const easy_libmeta::LibraryMeta* lptr = &lib;
                    const easy_libmeta::TypeMeta* tptr = &t;
                    const easy_libmeta::CommandMeta* cptr = &mc;
                    hits.push_back({sc + 8, combo, lib.file_stem, "method",
                        [lptr, tptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                            add_str(d, o, "kind", "method");
                            add_str(d, o, "library", lptr->file_stem);
                            add_str(d, o, "owner", tptr->name);
                            add_str(d, o, "name", cptr->name);
                            if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                            add_str(d, o, "returnType", data_type_label(cptr->return_type, lptr));
                            yyjson_mut_val* aa = yyjson_mut_obj_add_arr(d, o, "args");
                            for (const auto& a : cptr->args) {
                                yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, aa);
                                add_str(d, ao, "name", a.name);
                                add_str(d, ao, "type", data_type_label(a.type, lptr));
                                yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0u);
                                yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0u);
                                if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                            }
                            if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                        }});
                }
            }
        }

        if (want_const) {
            for (const auto& c : lib.constants) {
                const int32_t sc = score(c.name, c.english, c.explain);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::ConstantMeta* cptr = &c;
                hits.push_back({sc, c.name, lib.file_stem, "constant",
                    [lptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "constant");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", cptr->name);
                        if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                        if (cptr->kind == edk::abi::ConstType::Text) {
                            add_str(d, o, "value", cptr->text_value);
                        } else if (cptr->kind == edk::abi::ConstType::Bool) {
                            yyjson_mut_obj_add_bool(d, o, "value", cptr->bool_value);
                        } else if (cptr->kind == edk::abi::ConstType::Num) {
                            yyjson_mut_obj_add_real(d, o, "value", cptr->num_value);
                        }
                        if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                    }});
            }
        }

        if (want_attr) {
            for (const auto& a : lib.attr_schemas) {
                const int32_t sc = score(a.name, a.alias, a.doc);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::AttrSchemaMeta* aptr = &a;
                hits.push_back({sc + 6, a.name, lib.file_stem, "attribute",
                    [lptr, aptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "attribute");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", aptr->name);
                        if (!aptr->alias.empty()) add_str(d, o, "alias", aptr->alias);
                        if (!aptr->default_value.empty()) add_str(d, o, "defaultValue", aptr->default_value);
                        if (!aptr->enum_options.empty()) add_str(d, o, "enumOptions", aptr->enum_options);
                        if (!aptr->doc.empty()) add_str(d, o, "doc", aptr->doc);
                    }});
            }
        }
    }

    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.sort_name < b.sort_name;
    });
    const size_t total_matches = hits.size();
    if (hits.size() > limit) hits.resize(limit);

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "totalMatches", total_matches);
    yyjson_mut_obj_add_uint(m.get(), root, "returned", hits.size());
    yyjson_mut_val* items = yyjson_mut_obj_add_arr(m.get(), root, "items");
    std::vector<std::string> matched_libs;
    auto push_lib = [&](std::string_view l) {
        if (l.empty()) return;
        const std::string low = lower_ascii(l);
        for (const auto& e : matched_libs) if (lower_ascii(e) == low) return;
        matched_libs.emplace_back(l);
    };
    if (!lib_filter.empty()) push_lib(lib_filter);
    for (const auto& h : hits) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), items);
        h.write(m.get(), o);
        push_lib(h.lib_stem);
    }

    std::vector<const McpSkillEntry*> related;
    for (const auto& l : matched_libs) {
        if (const McpSkillEntry* sk = ctx.find_skill_for_library(l)) {
            if (std::find(related.begin(), related.end(), sk) == related.end()) related.push_back(sk);
        }
    }
    if (!related.empty()) {
        yyjson_mut_val* rs = yyjson_mut_obj_add_arr(m.get(), root, "relatedSkills");
        for (const McpSkillEntry* sk : related) {
            yyjson_mut_val* so = yyjson_mut_arr_add_obj(m.get(), rs);
            add_str(m.get(), so, "name", sk->name);
            add_str(m.get(), so, "library", sk->library_stem);
            add_str(m.get(), so, "description", sk->description);
        }
    }
    return {false, dump_doc(m.get())};
}

ToolResult handle_cli_delegate(McpContext& ctx,
                               const std::vector<std::string>& cli_args,
                               bool allow_toolchain_flag) {
    std::vector<std::string> args = cli_args;
    if (allow_toolchain_flag && !ctx.toolchain_root.empty()) {
        const bool has_tc = std::find(args.begin(), args.end(), "--toolchain") != args.end();
        if (!has_tc) {
            args.push_back("--toolchain");
            args.push_back(path_to_utf8(ctx.toolchain_root));
        }
    }
    std::string out_s, err_s;
    int code = 0;
    if (!run_self_cli(ctx.self_exe, args, out_s, err_s, code)) {
        return {true, err_s};
    }
    std::string combined = out_s;
    if (!err_s.empty()) {
        if (!combined.empty() && combined.back() != '\n') combined.push_back('\n');
        combined += err_s;
    }
    if (combined.empty()) {
        combined = code == 0 ? "OK" : ("easycl 退出码 " + std::to_string(code));
    }
    return {code != 0, combined};
}

void add_tool_def(yyjson_mut_doc* m,
                  yyjson_mut_val* tools_arr,
                  const char* name,
                  const char* description,
                  const char* schema_json) {
    yyjson_mut_val* t = yyjson_mut_arr_add_obj(m, tools_arr);
    add_str(m, t, "name", name);
    add_str(m, t, "description", description);
    DocPtr sdoc(yyjson_read(schema_json, std::strlen(schema_json), 0));
    if (sdoc) {
        yyjson_mut_val* s = yyjson_val_mut_copy(m, yyjson_doc_get_root(sdoc.get()));
        yyjson_mut_obj_add_val(m, t, "inputSchema", s);
    }
}

void build_tools_list(yyjson_mut_doc* m, yyjson_mut_val* result) {
    yyjson_mut_val* tools = yyjson_mut_obj_add_arr(m, result, "tools");
    add_tool_def(m, tools, "openeasy_doctor",
                 "检查 OpenEasy 安装目录、核心支持库与 Windows/Linux/Android 工具链就绪状态。",
                 R"({"type":"object","properties":{}})");
    add_tool_def(m, tools, "openeasy_list_libraries",
                 "列出所有已安装的 OpenEasy 支持库（含命令/类型/常量/扩展属性数量及是否自带避坑 SKILL.md）。",
                 R"({"type":"object","properties":{"query":{"type":"string","description":"可选关键词过滤"},"only_with_skill":{"type":"boolean","description":"可选，仅返回自带 SKILL.md 的支持库"}}})");
    add_tool_def(m, tools, "openeasy_search_sdk",
                 "检索支持库离线元数据 lib.meta.json（命令、类型/控件、成员方法、常量、声明式扩展属性），命中带技能的支持库时自动返回 relatedSkills。",
                 R"({"type":"object","properties":{"query":{"type":"string","description":"中文名、英文名或空格多词关键词"},"kind":{"type":"string","enum":["all","command","method","type","control","constant","attribute"]},"library":{"type":"string","description":"可选，按支持库短名过滤，如 esql / internet / Exmlrpc"},"limit":{"type":"integer","minimum":1,"maximum":60}}})");
    add_tool_def(m, tools, "openeasy_list_skills",
                 "列出易镜通用 AI 技能（ai/skills）与各支持库随带避坑技能（libs/<库名>/SKILL.md）。",
                 R"({"type":"object","properties":{"library":{"type":"string","description":"可选，按支持库短名过滤"},"source":{"type":"string","enum":["builtin","library"],"description":"可选，按来源过滤"}}})");
    add_tool_def(m, tools, "openeasy_read_skill",
                 "读取指定技能的完整 SKILL.md 文档（支持直接传技能名如 e26-modern-syntax、lib-esql 或支持库短名如 esql）。",
                 R"({"type":"object","properties":{"name":{"type":"string","description":"技能名称或支持库短名"}},"required":["name"]})");
    add_tool_def(m, tools, "openeasy_outline",
                 "读取 .e / .eproj / e26 目录工程结构大纲（程序集、类、子程序、窗体与依赖）。",
                 R"({"type":"object","properties":{"project":{"type":"string","description":"工程路径（.e / .eproj / 目录）"},"merge_modules":{"type":"boolean"},"json":{"type":"boolean","description":"默认 true，输出结构化 JSON"}},"required":["project"]})");
    add_tool_def(m, tools, "openeasy_source",
                 "导出 .e / .eproj 工程的可读易语言源码（支持按程序集、子程序或窗体过滤）。",
                 R"({"type":"object","properties":{"project":{"type":"string","description":"工程路径"},"assembly":{"type":"string","description":"可选：程序集或类名称/id"},"handler":{"type":"string","description":"可选：子程序名称/id"},"forms":{"type":"boolean","description":"可选：包含窗体与控件事件绑定"},"merge_modules":{"type":"boolean"},"json":{"type":"boolean"}},"required":["project"]})");
    add_tool_def(m, tools, "openeasy_search",
                 "在 .e / .eproj 工程中全文检索源码、注释与声明符号。",
                 R"({"type":"object","properties":{"project":{"type":"string","description":"工程路径"},"query":{"type":"string","description":"搜索关键字"},"merge_modules":{"type":"boolean"},"json":{"type":"boolean"}},"required":["project","query"]})");
    add_tool_def(m, tools, "openeasy_check",
                 "校验 .e / .eproj / e26 目录工程的归档完整性、语义与类型检查。",
                 R"({"type":"object","properties":{"project":{"type":"string","description":"工程路径"},"target":{"type":"string","enum":["win32","win64","linux-x64","android-arm64","android-x64","android-armv7a"],"description":"目标架构（默认 win32）"},"merge_modules":{"type":"boolean"},"verbose":{"type":"boolean"}},"required":["project"]})");
    add_tool_def(m, tools, "openeasy_compile",
                 "编译 .e / .eproj / e26 目录工程为指定目标产物（exe / dll / ec / epk / so / aar / lib / a）。",
                 R"({"type":"object","properties":{"project":{"type":"string","description":"工程路径"},"output":{"type":"string","description":"输出文件路径"},"target":{"type":"string","enum":["win32","win64","linux-x64","android-arm64","android-x64","android-armv7a"],"description":"目标架构（默认 win32）"},"static_link":{"type":"boolean","description":"是否静态链接"},"static_lib":{"type":"boolean","description":"是否编译为静态库 .lib/.a"},"debug":{"type":"boolean","description":"是否生成调试信息"}},"required":["project","output"]})");
}

void append_target_flag(std::vector<std::string>& args, std::string_view target) {
    const std::string t = lower_ascii(trim_copy(target));
    if (t == "win64" || t == "x64") args.push_back("--x64");
    else if (t == "linux-x64" || t == "linux") args.push_back("--linux-x64");
    else if (t == "android-arm64") args.push_back("--android-arm64");
    else if (t == "android-x64") args.push_back("--android-x64");
    else if (t == "android-armv7a") args.push_back("--android-armv7a");
}

ToolResult dispatch_tool_call(McpContext& ctx, std::string_view tool_name, yyjson_val* args) {
    if (tool_name == "openeasy_doctor") {
        return handle_cli_delegate(ctx, {"doctor"}, true);
    }
    if (tool_name == "openeasy_list_libraries") {
        return handle_list_libraries(ctx, args);
    }
    if (tool_name == "openeasy_search_sdk") {
        return handle_search_sdk(ctx, args);
    }
    if (tool_name == "openeasy_list_skills") {
        return handle_list_skills(ctx, args);
    }
    if (tool_name == "openeasy_read_skill") {
        return handle_read_skill(ctx, args);
    }
    if (tool_name == "openeasy_outline") {
        const std::string proj = trim_copy(get_str_arg(args, "project"));
        if (proj.empty()) return {true, "缺少必填参数 project。"};
        std::vector<std::string> cli = {"outline", proj};
        if (get_bool_arg(args, "json", true)) cli.push_back("--json");
        if (get_bool_arg(args, "merge_modules", false)) cli.push_back("--merge-modules");
        return handle_cli_delegate(ctx, cli, true);
    }
    if (tool_name == "openeasy_source") {
        const std::string proj = trim_copy(get_str_arg(args, "project"));
        if (proj.empty()) return {true, "缺少必填参数 project。"};
        std::vector<std::string> cli = {"source", proj};
        if (const std::string a = trim_copy(get_str_arg(args, "assembly")); !a.empty()) {
            cli.push_back("--assembly");
            cli.push_back(a);
        }
        if (const std::string h = trim_copy(get_str_arg(args, "handler")); !h.empty()) {
            cli.push_back("--handler");
            cli.push_back(h);
        }
        if (get_bool_arg(args, "forms", false)) cli.push_back("--forms");
        if (get_bool_arg(args, "json", false)) cli.push_back("--json");
        if (get_bool_arg(args, "merge_modules", false)) cli.push_back("--merge-modules");
        return handle_cli_delegate(ctx, cli, true);
    }
    if (tool_name == "openeasy_search") {
        const std::string proj = trim_copy(get_str_arg(args, "project"));
        const std::string q = trim_copy(get_str_arg(args, "query"));
        if (proj.empty() || q.empty()) return {true, "缺少必填参数 project 或 query。"};
        std::vector<std::string> cli = {"search", proj, "-q", q};
        if (get_bool_arg(args, "json", true)) cli.push_back("--json");
        if (get_bool_arg(args, "merge_modules", false)) cli.push_back("--merge-modules");
        return handle_cli_delegate(ctx, cli, true);
    }
    if (tool_name == "openeasy_check") {
        const std::string proj = trim_copy(get_str_arg(args, "project"));
        if (proj.empty()) return {true, "缺少必填参数 project。"};
        std::vector<std::string> cli = {"check", proj};
        append_target_flag(cli, get_str_arg(args, "target"));
        if (get_bool_arg(args, "merge_modules", false)) cli.push_back("--merge-modules");
        if (get_bool_arg(args, "verbose", false)) cli.push_back("-v");
        return handle_cli_delegate(ctx, cli, true);
    }
    if (tool_name == "openeasy_compile") {
        const std::string proj = trim_copy(get_str_arg(args, "project"));
        const std::string out = trim_copy(get_str_arg(args, "output"));
        if (proj.empty() || out.empty()) return {true, "缺少必填参数 project 或 output。"};
        std::vector<std::string> cli = {"compile", proj, "-o", out};
        append_target_flag(cli, get_str_arg(args, "target"));
        if (get_bool_arg(args, "static_link", false)) cli.push_back("--static");
        if (get_bool_arg(args, "static_lib", false)) cli.push_back("--static-lib");
        if (get_bool_arg(args, "debug", false)) cli.push_back("--debug");
        return handle_cli_delegate(ctx, cli, true);
    }
    return {true, "未知 MCP 工具：" + std::string(tool_name)};
}

enum class FrameKind { Newline, ContentLength };

bool read_next_message(std::string& out_payload, FrameKind& out_frame) {
    out_payload.clear();
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = trim_copy(line);
        if (trimmed.empty()) continue;

        const std::string low = lower_ascii(trimmed);
        if (low.starts_with("content-length:")) {
            const size_t len = static_cast<size_t>(std::strtoull(trimmed.c_str() + 15, nullptr, 10));
            // 读到空行为止
            std::string hdr;
            while (std::getline(std::cin, hdr)) {
                if (!hdr.empty() && hdr.back() == '\r') hdr.pop_back();
                if (hdr.empty()) break;
            }
            if (len == 0 || len > 32u * 1024u * 1024u) return false;
            out_payload.resize(len);
            std::cin.read(out_payload.data(), static_cast<std::streamsize>(len));
            if (static_cast<size_t>(std::cin.gcount()) != len) return false;
            out_frame = FrameKind::ContentLength;
            return true;
        }

        out_payload = trimmed;
        out_frame = FrameKind::Newline;
        return true;
    }
    return false;
}

void write_message(const std::string& json_payload, FrameKind frame) {
    if (frame == FrameKind::ContentLength) {
        std::string hdr = "Content-Length: " + std::to_string(json_payload.size()) + "\r\n\r\n";
        std::fwrite(hdr.data(), 1, hdr.size(), stdout);
        std::fwrite(json_payload.data(), 1, json_payload.size(), stdout);
    } else {
        std::fwrite(json_payload.data(), 1, json_payload.size(), stdout);
        std::fputc('\n', stdout);
    }
    std::fflush(stdout);
}

void copy_id_into(yyjson_mut_doc* m, yyjson_mut_val* resp, yyjson_val* id_val) {
    if (!id_val) {
        yyjson_mut_obj_add_null(m, resp, "id");
        return;
    }
    yyjson_mut_obj_add_val(m, resp, "id", yyjson_val_mut_copy(m, id_val));
}

}  // namespace

int RunMcpServer(const std::string& toolchainOverrideUtf8) {
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    McpContext ctx;
    ctx.init(toolchainOverrideUtf8);

    std::string payload;
    FrameKind frame = FrameKind::Newline;
    while (read_next_message(payload, frame)) {
        DocPtr req(yyjson_read(payload.data(), payload.size(), 0));
        if (!req || !yyjson_is_obj(yyjson_doc_get_root(req.get()))) {
            MutDocPtr m(yyjson_mut_doc_new(nullptr));
            yyjson_mut_val* r = yyjson_mut_obj(m.get());
            yyjson_mut_doc_set_root(m.get(), r);
            add_str(m.get(), r, "jsonrpc", "2.0");
            yyjson_mut_obj_add_null(m.get(), r, "id");
            yyjson_mut_val* e = yyjson_mut_obj_add_obj(m.get(), r, "error");
            yyjson_mut_obj_add_int(m.get(), e, "code", -32700);
            add_str(m.get(), e, "message", "Parse error");
            write_message(dump_doc(m.get()), frame);
            continue;
        }
        yyjson_val* root = yyjson_doc_get_root(req.get());
        yyjson_val* id_val = yyjson_obj_get(root, "id");
        const std::string method = get_str_arg(root, "method");
        yyjson_val* params = yyjson_obj_get(root, "params");

        // JSON-RPC 通知无 id，无需回包
        if (!id_val) {
            continue;
        }

        MutDocPtr m(yyjson_mut_doc_new(nullptr));
        yyjson_mut_val* resp = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), resp);
        add_str(m.get(), resp, "jsonrpc", "2.0");
        copy_id_into(m.get(), resp, id_val);

        if (method == "initialize") {
            const std::string client_ver = get_str_arg(params, "protocolVersion", "2024-11-05");
            yyjson_mut_val* res = yyjson_mut_obj_add_obj(m.get(), resp, "result");
            add_str(m.get(), res, "protocolVersion", client_ver.empty() ? "2024-11-05" : client_ver);
            yyjson_mut_val* caps = yyjson_mut_obj_add_obj(m.get(), res, "capabilities");
            yyjson_mut_obj_add_obj(m.get(), caps, "tools");
            yyjson_mut_val* info = yyjson_mut_obj_add_obj(m.get(), res, "serverInfo");
            add_str(m.get(), info, "name", "openeasy-mcp");
            add_str(m.get(), info, "version", easyc::kVersion);
            add_str(m.get(), res, "instructions",
                    "OpenEasy 易语言 / e26 编译与知识服务。写代码前请优先调用 openeasy_list_skills / openeasy_read_skill "
                    "和 openeasy_search_sdk 核对真实命令与避坑指南，写完后调用 openeasy_check 确认 0 错误。");
        } else if (method == "ping") {
            yyjson_mut_obj_add_obj(m.get(), resp, "result");
        } else if (method == "tools/list") {
            yyjson_mut_val* res = yyjson_mut_obj_add_obj(m.get(), resp, "result");
            build_tools_list(m.get(), res);
        } else if (method == "tools/call") {
            const std::string tool_name = get_str_arg(params, "name");
            yyjson_val* tool_args = params ? yyjson_obj_get(params, "arguments") : nullptr;
            const ToolResult tr = dispatch_tool_call(ctx, tool_name, tool_args);
            yyjson_mut_val* res = yyjson_mut_obj_add_obj(m.get(), resp, "result");
            yyjson_mut_val* content = yyjson_mut_obj_add_arr(m.get(), res, "content");
            yyjson_mut_val* block = yyjson_mut_arr_add_obj(m.get(), content);
            add_str(m.get(), block, "type", "text");
            add_str(m.get(), block, "text", tr.text);
            yyjson_mut_obj_add_bool(m.get(), res, "isError", tr.is_error);
        } else {
            yyjson_mut_val* e = yyjson_mut_obj_add_obj(m.get(), resp, "error");
            yyjson_mut_obj_add_int(m.get(), e, "code", -32601);
            add_str(m.get(), e, "message", "Method not found: " + method);
        }

        write_message(dump_doc(m.get()), frame);
    }
    return 0;
}

}  // namespace easyc::cli
