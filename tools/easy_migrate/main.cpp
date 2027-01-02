#include "migration.hpp"
#include "ez_export.hpp"
#include "easy_lang/ez_project.hpp"
#include "ide_core/ide_project_store.hpp"
#include "layout.hpp"
#include "eobjparse/binary_io.hpp"
#include <edk/lib_package.hpp>
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace migrate {
namespace {
struct Options {
    bool convert = false;
    bool layout = false;
    bool to_ez = false;
    fs::path input, output, legacy_dir, target_dir, report;
};
constexpr auto usage =
    "用法：easy_migrate inspect <工程> [--legacy-dir <可信旧库目录>] [--report <报告.json>]\n"
    "      easy_migrate layout <工程> --legacy-dir <可信旧库目录> --report <布局草稿.json>\n"
    "      easy_migrate convert <工程> --legacy-dir <可信旧库目录> --target-dir <可信新库目录> --out <副本> [--report <报告.json>]\n"
    "      easy_migrate to-ez <工程> [--out <工程.eproj|新目录>] [--legacy-dir <可信旧库目录> --target-dir <可信新库目录>] [--report <报告.json>]";

Result parse(int argc, wchar_t** argv, Options& opts) {
    if (argc < 3 || argc % 2 == 0) return std::unexpected(usage);
    const std::wstring_view cmd = argv[1];
    opts.convert = cmd == L"convert";
    opts.layout = cmd == L"layout";
    opts.to_ez = cmd == L"to-ez";
    if (!opts.layout && !opts.convert && !opts.to_ez && cmd != L"inspect") return std::unexpected(usage);
    opts.input = argv[2];
    for (int i = 3; i < argc; i += 2) {
        const std::wstring_view key = argv[i];
        auto* field = key == L"--legacy-dir" ? &opts.legacy_dir :
                      key == L"--report" ? &opts.report :
                      (opts.convert || opts.to_ez) && key == L"--out" ? &opts.output :
                      (opts.convert || opts.to_ez) && key == L"--target-dir" ? &opts.target_dir : nullptr;
        if (!field || !field->empty() || !*argv[i + 1]) return std::unexpected(usage);
        *field = argv[i + 1];
    }
    if (opts.layout && (opts.legacy_dir.empty() || opts.report.empty())) return std::unexpected(usage);
    if (opts.convert && (opts.legacy_dir.empty() || opts.target_dir.empty() || opts.output.empty()))
        return std::unexpected(usage);
    if (opts.to_ez && opts.output.empty()) {
        const fs::path stem = opts.input.stem();
        if (stem.empty() || stem == L"." || stem == L"..")
            return std::unexpected("无法根据输入工程推断默认 .eproj 输出路径，请显式指定 --out。");
        fs::path eproj_name = stem;
        eproj_name += L".eproj";
        opts.output = (opts.input.has_parent_path() && !opts.input.parent_path().empty())
                          ? (opts.input.parent_path() / eproj_name)
                          : eproj_name;
    }
    if (opts.convert && !opts.output.empty() && _wcsicmp(opts.output.extension().c_str(), opts.input.extension().c_str()))
        return std::unexpected("副本必须使用与原件相同的扩展名。");
    if (!opts.report.empty() && _wcsicmp(opts.report.extension().c_str(), L".json"))
        return std::unexpected("报告必须使用 .json 扩展名。");
    return {};
}

// Stage next to the destination. MoveFile without replacement protects originals, links and existing copies.
Result publish(const fs::path& destination, const void* data, size_t size) {
    fs::path temp = destination;
    temp += L".tmp." + std::to_wstring(GetCurrentProcessId());
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return std::unexpected("无法创建临时文件：" + utf8(temp));
    DWORD written = 0;
    bool ok = size <= MAXDWORD && WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) &&
              written == size && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok && MoveFileW(temp.c_str(), destination.c_str())) return {};
    DeleteFileW(temp.c_str());
    return std::unexpected("无法写入目标文件，已有文件不会覆盖：" + utf8(destination));
}

Result identify(const Project& p, Report& report, bool& ert) {
    const auto& prog = p.program;
    report.put(report.root, "formatMajor", p.systemInfo.major);
    report.put(report.root, "formatMinor", p.systemInfo.minor);
    report.put(report.root, "sourceMajor", p.systemInfo.sourceMajor);
    report.put(report.root, "sourceMinor", p.systemInfo.sourceMinor);
    report.put(report.root, "target", static_cast<u32>(p.systemInfo.target));
    report.put(report.root, "charset", static_cast<u32>(p.Charset()));
    report.put(report.root, "fileType", static_cast<u32>(p.systemInfo.fileType));
    report.put(report.root, "forms", p.resource.forms.size());
    report.put(report.root, "handlers", prog.handlers.size());
    report.put(report.root, "modules", p.moduleRecords.modules.size());
    report.put(report.root, "globals", prog.globals.size());
    report.put(report.root, "assemblies", prog.assemblies.size());
    report.put(report.root, "dllCommands", prog.dllCommands.size());
    report.put(report.root, "dataTypes", prog.dataTypes.size());
    report.put(report.root, "constants", p.resource.constants.size());
    size_t cores = 0;
    for (size_t i = 0; i < prog.libraries.size(); ++i) {
        const auto& d = prog.libraries[i];
        auto* item = report.append(report.sources);
        report.put(item, "slot", i);
        report.put(item, "file", d.file);
        report.put(item, "name", d.name);
        report.put(item, "guid", d.guid);
        report.put(item, "major", d.major);
        report.put(item, "minor", d.minor);
        if (i < prog.libraryRequirements.size()) {
            const auto& count = prog.libraryRequirements[i];
            report.put(item, "minCommands", count.commands);
            report.put(item, "minTypes", count.types);
            report.put(item, "minConstants", count.constants);
        }
        const bool current = ids::matches(d.guid, edk::abi::kErtLibraryGuid);
        if (current || ids::matches(d.guid, edk::abi::kCoreLibraryGuid)) {
            ++cores;
            ert = current;
        }
    }
    if (!p.hasSystemInfo || !p.hasProgram || !prog.libraryRequirementsValid ||
        prog.libraries.empty() || prog.libraryRequirements.size() != prog.libraries.size())
        return std::unexpected("工程段或库数量要求不完整。");
    const auto& first = prog.libraries.front();
    if (cores != 1 || !ids::matches(first.guid, ert ? edk::abi::kErtLibraryGuid : edk::abi::kCoreLibraryGuid))
        return std::unexpected("无法确认唯一的 0 号核心库，请核对原库顺序和 GUID。");
    for (size_t i = 0; i < prog.libraries.size(); ++i) {
        const auto& d = prog.libraries[i];
        for (size_t j = 0; j < i; ++j)
            if (ids::equal(ids::stem(d.file), ids::stem(prog.libraries[j].file)))
                return std::unexpected("同名依赖重复或 GUID 冲突：" + d.file);
        if (!d.wellFormed || d.guid.empty() || d.file.empty())
            return std::unexpected("支持库描述符缺少文件名或 GUID：" + d.name);
        if (ids::equal(ids::stem(d.file), "win32") != ids::matches(d.guid, edk::abi::kWin32LibraryGuid))
            return std::unexpected("Win32 支持库文件名和 GUID 冲突：" + d.file);
        if ((ids::equal(ids::stem(d.file), "ert") && !ids::matches(d.guid, edk::abi::kErtLibraryGuid)) ||
            (ids::equal(ids::stem(d.file), "krnln") && !ids::matches(d.guid, edk::abi::kCoreLibraryGuid)))
            return std::unexpected("核心库文件名和 GUID 冲突：" + d.file);
    }
    report.put(report.root, "runtime", ert ? "ert" : "krnln");
    return {};
}

bool unchanged(const eobjparse::bytes& a, const eobjparse::bytes& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

Result process(const Options& opts, Report& report) {
    report.put(report.root, "mode", opts.to_ez ? "to-ez" : opts.convert ? "convert" : opts.layout ? "layout" : "inspect");
    report.put(report.root, "source", utf8(opts.input));
    const std::string initial = sha256(opts.input);
    if (initial.empty()) return std::unexpected("无法读取工程文件：" + utf8(opts.input));
    report.put(report.root, "sha256", initial);
    auto input = eobjparse::LoadProjectFile(opts.input);
    if (!input) return std::unexpected(input.error().ToString());
    auto& p = *input;
    for (const auto& w : p.resource.warnings) {
        report.problem("warning", w.ToString());
    }
    const auto orig_charset = p.Charset();
    bool ert = false;
    if (auto result = identify(p, report, ert); !result) return result;
    if (ert) {
        if (opts.layout) return std::unexpected("请提供转换前的传统窗体源文件。");
        if (opts.convert) return std::unexpected("工程已使用 ERT，无需重复转换。");
        if (!opts.to_ez) return {};
        if (p.wasEncrypted || p.protectedModule || p.program.protectedLayout)
            return std::unexpected("加密或受保护模块需要可读取的源码，请先提供未加密的原工程。");
        if (p.systemInfo.fileType == sec::FileType::Module) {
            for (auto& h : p.program.handlers) {
                if (h.code.statements.empty()) continue;
                if (h.code.statementOffsets.empty() && !prog::ReindexHandlerBlocks(h.code))
                    return std::unexpected("模块子程序语句流损坏，无法重建索引：" +
                                           (h.name.empty() ? std::to_string(h.id) : h.name));
                h.code.offsets = prog::DecodeStatementOffsets(h.code.statementOffsets);
            }
        }
        core::SdkMetadataIndex sdk;
        if (!opts.target_dir.empty()) {
            const fs::path input_parent = opts.input.parent_path();
            if (auto r = load_ert_target_metadata(p, opts.target_dir, sdk, report, input_parent); !r) return r;
        }
        (void)migrate_legacy_dll_cdecl_prefix(p, &report);
        (void)inject_legacy_dll_boundary_encoding(p, orig_charset, &report);
        if (initial != sha256(opts.input)) return std::unexpected("转换期间原工程已改变，请重试。");
        EzExportOptions ez_opts;
        ez_opts.fallback_project_name = utf8(opts.input.stem());
        ez_opts.upgraded_from_legacy = false;
        auto exported = export_project_to_ez(
            p, opts.output, !opts.target_dir.empty() ? &sdk : nullptr, &report, ez_opts);
        if (!exported) return std::unexpected(exported.error());
        return {};
    }
    const bool upgrading = opts.convert || opts.to_ez;
    if (upgrading && !core::predates_ert_source(p.systemInfo))
        return std::unexpected("源码版本要求 ERT，但工程仍声明旧核心，请检查工程依赖。");
    if (opts.to_ez && (opts.legacy_dir.empty() || opts.target_dir.empty()))
        return std::unexpected("旧版 krnln 工程升级为 Easy 文本工程需要同时指定 --legacy-dir 和 --target-dir。");
    if (opts.legacy_dir.empty()) return {};
    if (p.wasEncrypted || p.protectedModule || p.program.protectedLayout)
        return std::unexpected("加密或受保护模块需要可读取的源码，请先提供未加密的原工程。");
    const bool is_module = p.systemInfo.fileType == sec::FileType::Module;
    if (is_module) {
        // Legacy e.exe-compiled .ec strips editor statementOffsets/blocks; rebuild from bytecode stream.
        for (auto& h : p.program.handlers) {
            if (h.code.statements.empty()) continue;
            if (h.code.statementOffsets.empty() && !prog::ReindexHandlerBlocks(h.code))
                return std::unexpected("模块子程序语句流损坏，无法重建索引：" +
                                       (h.name.empty() ? std::to_string(h.id) : h.name));
            h.code.offsets = prog::DecodeStatementOffsets(h.code.statementOffsets);
        }
    } else {
        const auto index_errors = sec::CheckSourceStatementIndices(p.program);
        if (!index_errors.empty()) return std::unexpected(index_errors.front().diagnostic.ToString());
    }
    Environment old, target;
    app::EdkFneHost target_host;
    if (auto r = read_environment(p, opts.legacy_dir, true, old, report); !r) return r;
    if (opts.layout) {
        auto result = draft_layouts(p, old, report);
        if (initial != sha256(opts.input)) return std::unexpected("提取期间原工程已改变，请重试。");
        return result;
    }
    if (upgrading) {
        if (auto r = read_environment(p, opts.target_dir, false, target, report, &target_host); !r) return r;
    }
    const auto ext_search_dirs = build_ext_search_dirs(
        opts.legacy_dir, upgrading ? opts.target_dir : fs::path{}, opts.input);
    if (auto r = restore_statements(p, old, upgrading ? &target : nullptr, report, &ext_search_dirs); !r) return r;
    if (!upgrading) return {};
    if (auto r = rebind_declarations(p, old, target, report); !r) return r;
    (void)migrate_legacy_dll_cdecl_prefix(p, &report);
    (void)inject_legacy_dll_boundary_encoding(p, orig_charset, &report);
    if (orig_charset != eobjparse::text::Charset::Utf8 && (opts.to_ez || is_module) && !p.resource.forms.empty()) {
        // 旧版 GBK .e 升级为 UTF-8（.eproj / UTF-8 .ec）时，按已知原编码将 Win32 私有属性块严格转码为 UTF-8，
        // 避免“停止”等 GBK 字节碰巧合法撞上 2 字节 UTF-8 导致组件标题变空或乱码。
        (void)target_host.convert_project_win32_properties(p, /*to_gbk=*/false);
    }
    core::set_ert_source_version(p.systemInfo);
    auto& prog = p.program;
    prog.libraries = target.libraries;
    prog.libraryRequirements = target.requirements;
    auto blobs = sec::EncodeLibraryRequirements(prog.libraryRequirements);
    prog.libMinCmdCountsRaw = std::move(blobs.commandCounts);
    prog.libMinTypeCountsRaw = std::move(blobs.typeCounts);
    prog.libMinConstCountsRaw = std::move(blobs.constantCounts);
    if (opts.to_ez) {
        // Enrich extension library metadata offline from lib.meta.json / *.meta.json files in target/search dirs.
        easy_libmeta::LibraryMetaCatalog catalog;
        (void)catalog.scan_directory(opts.target_dir, /*recursive=*/true);
        for (const auto& dir : ext_search_dirs.dirs) {
            std::error_code dir_ec;
            const bool recursive =
                edk::pkg::is_package_libs_root(dir) ||
                (fs::is_directory(dir / edk::pkg::utf8_to_path(edk::pkg::kLibsDirName), dir_ec) && !dir_ec);
            (void)catalog.scan_directory(dir, recursive);
        }
        (void)load_libmeta_catalog_into_sdk(p, catalog, target.sdk, &report);
        // 对尚未匹配到离线 lib.meta.json 的第三方扩展支持库（如闭源 e2ee.fne），
        // 复用已启动的 target_host 从目标库目录、工程同目录与旧库目录加载真实元数据，避免导出成 类型_200xx / 库_命令xxx 占位名。
        {
            std::vector<fs::path> fne_dirs;
            if (!opts.target_dir.empty()) fne_dirs.push_back(opts.target_dir);
            for (const auto& d : ext_search_dirs.dirs) {
                if (d != opts.target_dir) fne_dirs.push_back(d);
            }
            (void)load_unresolved_extension_fne_metadata(p, fne_dirs, target_host, target.sdk, report);
        }
        if (initial != sha256(opts.input)) return std::unexpected("转换期间原工程已改变，请重试。");
        EzExportOptions ez_opts;
        ez_opts.fallback_project_name = utf8(opts.input.stem());
        ez_opts.upgraded_from_legacy = true;
        auto exported = export_project_to_ez(p, opts.output, &target.sdk, &report, ez_opts);
        if (!exported) return std::unexpected(exported.error());
        return {};
    }
    if (is_module && p.Charset() != eobjparse::text::Charset::Utf8) {
        std::string utf8_err;
        (void)eobjparse::UpgradeProjectToUtf8(p, &utf8_err);
        if (!utf8_err.empty())
            return std::unexpected(utf8_err);
    }
    eobjparse::WriteProjectOptions options{};
    options.zeroPointerSlots = true;
    options.zeroRuntimeHandles = true;
    options.rebuildVariableTables = true;
    auto data = eobjparse::WriteProjectBytes(p, options);
    auto checked = eobjparse::LoadProjectBytes({data.data(), data.size()});
    if (!checked || !checked->hasSystemInfo ||
        checked->systemInfo.fileType != p.systemInfo.fileType ||
        checked->Charset() != p.Charset() ||
        checked->systemInfo.sourceMajor != p.systemInfo.sourceMajor ||
        checked->systemInfo.sourceMinor != p.systemInfo.sourceMinor ||
        !checked->program.libraryRequirementsValid ||
        checked->program.libraries.size() != target.libraries.size() ||
        checked->program.handlers.size() != prog.handlers.size() ||
        checked->resource.forms.size() != p.resource.forms.size() ||
        checked->moduleRecords.modules.size() != p.moduleRecords.modules.size() ||
        checked->resource.constants.size() != p.resource.constants.size() ||
        checked->program.globals.size() != prog.globals.size() ||
        checked->program.assemblies.size() != prog.assemblies.size() ||
        checked->program.dllCommands.size() != prog.dllCommands.size() ||
        checked->program.dataTypes.size() != prog.dataTypes.size() ||
        checked->extendedAttributes.entries != p.extendedAttributes.entries ||
        !sec::CheckSourceStatementIndices(checked->program).empty())
        return std::unexpected("生成的工程未通过归档往返检查。");
    for (size_t i = 0; i < target.libraries.size(); ++i)
        if (!ids::equal(checked->program.libraries[i].guid, target.libraries[i].guid))
            return std::unexpected("生成的工程未保留新版依赖。");
    for (size_t i = 0; i < prog.handlers.size(); ++i) {
        const auto& a = prog.handlers[i];
        const auto& b = checked->program.handlers[i];
        if (a.id != b.id || a.resultType != b.resultType || !unchanged(a.code.statements, b.code.statements))
            return std::unexpected("子程序或待预编译正文写回不一致：" + a.name);
    }
    for (size_t i = 0; i < p.resource.forms.size(); ++i) {
        const auto& a = p.resource.forms[i];
        const auto& b = checked->resource.forms[i];
        if (a.id != b.id || a.units.size() != b.units.size() || a.menus.size() != b.menus.size())
            return std::unexpected("窗体组件或菜单写回不一致：" + a.name);
        for (size_t j = 0; j < a.units.size(); ++j) {
            const auto& u = a.units[j];
            const auto& v = b.units[j];
            if (u.id != v.id || u.dataType != v.dataType || u.parent != v.parent ||
                u.childIds != v.childIds || !unchanged(u.properties, v.properties) || u.events.size() != v.events.size())
                return std::unexpected("组件层级或私有数据写回不一致：" + u.name);
            for (size_t k = 0; k < u.events.size(); ++k)
                if (u.events[k].eventIndex != v.events[k].eventIndex || u.events[k].handlerId != v.events[k].handlerId)
                    return std::unexpected("组件事件写回不一致：" + u.name);
        }
    }
    if (initial != sha256(opts.input)) return std::unexpected("转换期间原工程已改变，请重试。");
    if (auto result = publish(opts.output, data.data(), data.size()); !result) return result;
    report.put(report.root, "output", utf8(opts.output));
    return {};
}
} // namespace
} // namespace migrate

int wmain(int argc, wchar_t** argv) {
    using namespace migrate;
    if (argc == 1 || (argc >= 2 && (std::wstring_view(argv[1]) == L"-h" ||
                                    std::wstring_view(argv[1]) == L"--help" ||
                                    std::wstring_view(argv[1]) == L"help" ||
                                    std::wstring_view(argv[1]) == L"/?"))) {
        SetConsoleOutputCP(CP_UTF8);
        std::fputs(
            "OpenEasy 旧工程升级与格式转换工具 (easy_migrate)\n\n"
            "用法:\n"
            "  easy_migrate inspect <工程> [--legacy-dir <旧库目录>] [--report <报告.json>]\n"
            "      扫描旧 .e/.ec 工程的依赖、边界编码与迁移问题（只读）\n"
            "  easy_migrate layout <工程> --legacy-dir <旧库目录> --report <布局草稿.json>\n"
            "      生成窗口控件与属性布局映射草稿\n"
            "  easy_migrate convert <工程> --legacy-dir <旧库目录> --target-dir <新库目录> --out <副本> [--report <报告.json>]\n"
            "      将旧 krnln 工程转换为 ERT 工程副本（不修改原件）\n"
            "  easy_migrate to-ez <工程> [--out <工程.eproj|新目录>] [--legacy-dir <旧库目录> --target-dir <新库目录>] [--report <报告.json>]\n"
            "      将 .e 工程导出/升级为 Easy 文本工程（*.eproj + *.ez）\n\n"
            "选项:\n"
            "  -h, --help      显示本帮助信息\n"
            "说明: 正常执行子命令时 stdout 会输出结构化 UTF-8 JSON 报告。\n",
            stdout);
        return 0;
    }
    Options opts;
    Report report;
    report.put(report.root, "converterVersion", "1.0");
    report.put(report.root, "hostBits", 32);
    report.put(report.root, "compilation", "not-run");
    report.put(report.root, "execution", "not-run");
    auto result = parse(argc, argv, opts);
    bool save_report = false;
    if (result) {
        std::error_code ec;
        if (!opts.report.empty() && (fs::exists(opts.report, ec) || ec))
            result = std::unexpected("报告路径已存在或不可用：" + utf8(opts.report));
        else {
            save_report = !opts.report.empty();
            fs::path colocated_src;
            if (opts.to_ez && easy_lang::is_eproj_path(opts.output)) {
                const fs::path stem = opts.output.stem();
                if (!stem.empty() && stem != L"." && stem != L"..") {
                    fs::path src_name = stem;
                    src_name += L".src";
                    colocated_src = (opts.output.has_parent_path() && !opts.output.parent_path().empty())
                                        ? (opts.output.parent_path() / src_name)
                                        : src_name;
                }
            }
            if (!opts.output.empty() && (fs::exists(opts.output, ec) || ec))
                result = std::unexpected("输出路径已存在或不可用：" + utf8(opts.output));
            else if (!colocated_src.empty() && (fs::exists(colocated_src, ec) || ec))
                result = std::unexpected("输出源码目录已存在或不可用：" + utf8(colocated_src));
            else if (save_report && !opts.report.parent_path().empty() && !fs::is_directory(opts.report.parent_path(), ec)) {
                result = std::unexpected("报告目录不可用：" + utf8(opts.report.parent_path()));
                save_report = false;
            } else result = process(opts, report);
        }
    }
    if (!result) report.problem("error", result.error());
    report.put(report.root, "restored", report.restored);
    report.put(report.root, "pending", report.pending);
    report.put(report.root, "dllBoundaryEncodingAdded", report.dll_boundary_encoding_added);
    report.put(report.root, "dllCallingConventionMigrated", report.dll_calling_convention_migrated);
    report.put(report.root, "status", !result ? "blocked" : report.needs_repair ? "repair" :
               (opts.convert || opts.to_ez) ? "converted" : opts.layout ? "draft" : "inspected");
    size_t len = 0;
    std::unique_ptr<char, decltype(&free)> json(yyjson_mut_write(report.doc.get(), 0, &len), free);
    if (!json) return 1;
    std::fwrite(json.get(), 1, len, stdout);
    std::fputc('\n', stdout);
    if (save_report) {
        if (auto r = publish(opts.report, json.get(), len); !r) {
            std::fprintf(stderr, "%s\n", r.error().c_str());
            return 1;
        }
    }
    return result ? (report.needs_repair ? 2 : 0) : 1;
}
