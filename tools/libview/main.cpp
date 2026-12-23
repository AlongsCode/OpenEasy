// EasyLibView：支持库与 .ec 模块检查器
// CLI:
//   EasyLibView.exe [path.fne|path.fnl|path.ec|lib.meta.json|libs/<name>] [--light] [--tab 0..4] [--probe] [--shot out.png]
//   EasyLibView.exe --register-all | --unregister-all | --register-fne | --unregister-fne | --register-ec | --unregister-ec
//   EasyLibView.exe --dump <path> [--probe] | --export-meta <in.fne> <out.json>

#include "ec_module_core.hpp"
#include "fne_sandbox_client.hpp"
#include "libview_core.hpp"
#include "libview_ui.hpp"
#include "win_assoc.hpp"

#include <edk/lib_package.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

#ifdef _WIN32
std::string wide_to_utf8(const wchar_t* ws) {
    if (!ws || !ws[0]) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<std::size_t>(n - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), n, nullptr, nullptr);
    return out;
}

void attach_console_for_cli() {
    if (::AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
        ::SetConsoleOutputCP(CP_UTF8);
    }
}
#endif

int run_main(const std::vector<std::string>& args) {
    bool do_register_all = false;
    bool do_unregister_all = false;
    bool do_register_fne = false;
    bool do_unregister_fne = false;
    bool do_register_ec = false;
    bool do_unregister_ec = false;
    bool do_dump = false;
    bool do_export = false;
    bool force_probe = false;
    bool light_mode = false;
    int32_t initial_tab = 0;
    std::string shot_path;
    std::string export_in;
    std::string export_out;
    std::string target_arg;

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--register-all") {
            do_register_all = true;
        } else if (a == "--unregister-all") {
            do_unregister_all = true;
        } else if (a == "--register-fne") {
            do_register_fne = true;
        } else if (a == "--unregister-fne") {
            do_unregister_fne = true;
        } else if (a == "--register-ec") {
            do_register_ec = true;
        } else if (a == "--unregister-ec") {
            do_unregister_ec = true;
        } else if (a == "--dump") {
            do_dump = true;
            if (i + 1 < args.size() && args[i + 1].rfind("--", 0) != 0) {
                target_arg = args[++i];
            }
        } else if (a == "--export-meta" && i + 2 < args.size()) {
            do_export = true;
            export_in = args[++i];
            export_out = args[++i];
        } else if (a == "--probe") {
            force_probe = true;
        } else if (a == "--light") {
            light_mode = true;
        } else if (a == "--tab" && i + 1 < args.size()) {
            initial_tab = static_cast<int32_t>(std::strtol(args[++i].c_str(), nullptr, 10));
        } else if (a == "--shot" && i + 1 < args.size()) {
            shot_path = args[++i];
        } else if (a == "--help" || a == "-h") {
#ifdef _WIN32
            attach_console_for_cli();
#endif
            std::printf(
                "EasyLibView - EasyMaxCore Support Library & .ec Module Inspector\n"
                "Usage:\n"
                "  EasyLibView.exe [path.fne | path.fnl | path.ec | lib.meta.json | libs/<name>]\n"
                "  EasyLibView.exe --register-all | --unregister-all  (.eproj / .e / .ez, .fne / .fnl / .ec)\n"
                "  EasyLibView.exe --register-fne | --unregister-fne\n"
                "  EasyLibView.exe --register-ec  | --unregister-ec\n"
                "  EasyLibView.exe --dump <path> [--probe]\n"
                "  EasyLibView.exe --export-meta <in.fne> <out.json>\n"
                "  EasyLibView.exe [path] [--light] [--tab 0..4] [--shot out.png]\n");
            return 0;
        } else if (a.rfind("--", 0) != 0 && target_arg.empty()) {
            target_arg = a;
        }
    }

    const auto self_exe = libview::current_executable_path();
    const auto exe_dir = self_exe.empty() ? std::filesystem::current_path() : self_exe.parent_path();

    if (do_register_all) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        std::string err;
        if (!libview::register_suite_associations(exe_dir, &err)) {
            std::fprintf(stderr, "register-all failed: %s\n", err.c_str());
            return 1;
        }
        std::printf("Registered EasyMaxCore suite (.eproj / .e / .ez -> EasyLens, .fne / .fnl / .ec -> EasyLibView)\n");
        return 0;
    }

    if (do_unregister_all) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        std::string err;
        (void)libview::unregister_suite_associations(&err);
        std::printf("Unregistered EasyMaxCore suite file associations (.eproj / .e / .ez, .fne / .fnl / .ec).\n");
        return 0;
    }

    if (do_register_fne || do_register_ec) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        std::string err;
        if (do_register_fne && !libview::register_fne_association(&err)) {
            std::fprintf(stderr, "register-fne failed: %s\n", err.c_str());
            return 1;
        }
        if (do_register_ec && !libview::register_ec_association(&err)) {
            std::fprintf(stderr, "register-ec failed: %s\n", err.c_str());
            return 1;
        }
        std::printf("Registered viewer associations -> %s\n", edk::pkg::path_to_utf8(self_exe).c_str());
        return 0;
    }

    if (do_unregister_fne || do_unregister_ec) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        std::string err;
        if (do_unregister_fne) (void)libview::unregister_fne_association(&err);
        if (do_unregister_ec)  (void)libview::unregister_ec_association(&err);
        std::printf("Unregistered viewer associations.\n");
        return 0;
    }

    if (do_export) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        const auto pr = libview::probe_fne_in_sandbox(edk::pkg::utf8_to_path(export_in), exe_dir, true);
        if (!pr.ok) {
            std::fprintf(stderr, "export-meta failed: %s\n", pr.error.c_str());
            return 1;
        }
        std::ofstream out(edk::pkg::utf8_to_path(export_out), std::ios::binary | std::ios::trunc);
        if (!out) {
            std::fprintf(stderr, "Cannot open output file: %s\n", export_out.c_str());
            return 1;
        }
        out.write(pr.meta_json.data(), static_cast<std::streamsize>(pr.meta_json.size()));
        std::printf("Exported %zu bytes (%u-bit sandbox) -> %s\n",
                    pr.meta_json.size(), pr.bitness, export_out.c_str());
        return 0;
    }

    if (do_dump) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
        const auto tp = edk::pkg::utf8_to_path(target_arg);
        if (edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(tp.extension()), ".ec")) {
            const auto libs_root = libview::discover_libs_root(exe_dir);
            libview::LoadedEcModule mod;
            std::string err;
            if (!libview::load_ec_module_file(tp, libs_root, mod, err)) {
                std::fprintf(stderr, "dump .ec failed: %s\n", err.c_str());
                return 1;
            }
            const std::string report = libview::format_ec_cli_dump(mod);
            std::fwrite(report.data(), 1, report.size(), stdout);
            return 0;
        }
        libview::LoadOptions lopts{};
        lopts.exe_dir = exe_dir;
        lopts.force_sandbox_probe = force_probe;
        libview::LoadedLibrary loaded;
        std::string err;
        if (!libview::load_library_target(tp, lopts, loaded, err)) {
            std::fprintf(stderr, "dump failed: %s\n", err.c_str());
            return 1;
        }
        const std::string report = libview::format_cli_dump(loaded);
        std::fwrite(report.data(), 1, report.size(), stdout);
        return 0;
    }

    if (!shot_path.empty()) {
#ifdef _WIN32
        attach_console_for_cli();
#endif
    }

    libview::ui::GuiLaunchOptions gopts{};
    if (!target_arg.empty()) gopts.initial_path = edk::pkg::utf8_to_path(target_arg);
    gopts.force_probe = force_probe;
    gopts.light_mode = light_mode;
    gopts.initial_tab = initial_tab;
    gopts.shot_path = shot_path;
    return libview::ui::run_gui_app(gopts);
}

} // namespace

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    std::vector<std::string> args;
    if (wargv) {
        args.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            args.push_back(wide_to_utf8(wargv[i]));
        }
        ::LocalFree(wargv);
    }
    return run_main(args);
}
#else
int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) args.emplace_back(argv[i]);
    return run_main(args);
}
#endif
