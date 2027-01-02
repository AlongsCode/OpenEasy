#include <eobjparse/universal_controls.hpp>
#include "ide_project_store_internal.hpp"
#include "ide_window_types.hpp"

#include "edk/abi.hpp"
#include "edk/runtime_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/text.hpp"
#include <yyjson.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace {

// 原版 BuildStatementCall(13 /* 返回 */, 0 /* ert/krnln */, 0, 0x6a, {NumberLiteral(0.0)})：
// 一条完整的 `返回 (0)` 语句（纯二进制令牌，与系统字符集无关）
eobjparse::bytes make_return_zero_statement_bytes() {
    static constexpr uint8_t kReturnZero[] = {
        0x6A,                                           // Token::CallStatement
        0x0D, 0x00, 0x00, 0x00,                         // command = 13 (返回)
        0x00, 0x00,                                     // library = 0 (ert / krnln)
        0x00, 0x00,                                     // flags = 0
        0x00, 0x00, 0x00, 0x00,                         // firstText len = 0
        0x00, 0x00, 0x00, 0x00,                         // secondText len = 0
        0x36,                                           // Token::NoCallTarget
        0x17,                                           // Token::NumberLiteral
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // double 0.0 (IEEE-754 LE)
        0x01                                            // Token::ArgumentsEnd
    };
    eobjparse::bytes b;
    b.assign(kReturnZero, sizeof(kReturnZero));
    return b;
}

std::array<eobjparse::u8, 16> generate_random_guid() {
    std::array<eobjparse::u8, 16> out{};
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    const uint64_t hi = gen();
    const uint64_t lo = gen();
    std::memcpy(out.data(), &hi, 8);
    std::memcpy(out.data() + 8, &lo, 8);
    out[6] = static_cast<eobjparse::u8>((out[6] & 0x0Fu) | 0x40u); // UUID v4
    out[8] = static_cast<eobjparse::u8>((out[8] & 0x3Fu) | 0x80u); // RFC 4122 variant
    return out;
}

} // namespace

const char* template_kind_title(ProjectTemplateKind kind) noexcept {
    switch (kind) {
        case ProjectTemplateKind::WinForm:          return "Windows窗口程序";
        case ProjectTemplateKind::WinConsole:       return "Windows控制台程序";
        case ProjectTemplateKind::WinDll:           return "Windows动态链接库";
        case ProjectTemplateKind::WinModule:        return "Windows易语言模块";
        case ProjectTemplateKind::LinuxConsole:     return "Linux控制台程序";
        case ProjectTemplateKind::LinuxModule:      return "Linux易语言模块";
        case ProjectTemplateKind::UniversalApp:     return "全平台程序";
        case ProjectTemplateKind::AndroidNativeApp: return "安卓原生程序 (实验性)";
        case ProjectTemplateKind::HarmonyNativeApp: return "鸿蒙原生程序 (实验性)";
        default:                                    return "易语言工程";
    }
}

bool utf8_lossless_in_gbk(std::string_view utf8) {
    if (utf8.empty()) return true;
    bool all_ascii = true;
    for (unsigned char c : utf8) {
        if (c >= 0x80u) { all_ascii = false; break; }
    }
    if (all_ascii) return true;
    const std::string gbk = eobjparse::text::Utf8ToGbk(utf8);
    if (gbk.empty()) return false;
    return eobjparse::text::GbkToUtf8(gbk) == utf8;
}

bool project_has_non_gbk_text(const eobjparse::Project& raw) {
    auto bad = [](std::string_view sv) { return !utf8_lossless_in_gbk(sv); };
    if (raw.hasUserInfo) {
        if (bad(raw.userInfo.programName) || bad(raw.userInfo.programDescription) ||
            bad(raw.userInfo.author) || bad(raw.userInfo.copyright)) {
            return true;
        }
    }
    for (const auto& a : raw.program.assemblies) {
        if (bad(a.name) || bad(a.remark)) return true;
        for (const auto& v : a.variableList) {
            if (bad(v.name) || bad(v.remark)) return true;
        }
    }
    for (const auto& h : raw.program.handlers) {
        if (bad(h.name) || bad(h.remark)) return true;
        for (const auto& p : h.argumentVariables) if (bad(p.name) || bad(p.remark)) return true;
        for (const auto& l : h.localVariables) if (bad(l.name) || bad(l.remark)) return true;
    }
    for (const auto& g : raw.program.globals) if (bad(g.name) || bad(g.remark)) return true;
    for (const auto& dt : raw.program.dataTypes) {
        if (bad(dt.name) || bad(dt.remark)) return true;
        for (const auto& m : dt.memberList) if (bad(m.name) || bad(m.remark)) return true;
    }
    for (const auto& d : raw.program.dllCommands) {
        if (bad(d.name) || bad(d.remark) || bad(d.library) || bad(d.api)) return true;
        for (const auto& p : d.parameterList) if (bad(p.name) || bad(p.remark)) return true;
    }
    for (const auto& c : raw.resource.constants) {
        if (bad(c.name) || bad(c.remark)) return true;
        if (c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
            bad(c.decodedValue.text)) {
            return true;
        }
    }
    for (const auto& f : raw.resource.forms) {
        if (bad(f.name) || bad(f.remark)) return true;
        for (const auto& u : f.units) if (bad(u.name) || bad(u.remark) || bad(u.tag)) return true;
        for (const auto& m : f.menus) if (bad(m.caption) || bad(m.name) || bad(m.remark)) return true;
    }
    return false;
}

void sync_library_requirements(eobjparse::Project& raw) {
    if (!raw.hasProgram) return;
    for (auto& lib : raw.program.libraries) {
        if (lib.raw.empty()) {
            lib.wellFormed = true;
            lib.raw = eobjparse::sections::FormatLibraryDescriptor(lib);
        }
    }
    const size_t n = raw.program.libraries.size();
    if (raw.program.libraryRequirements.size() != n) {
        raw.program.libraryRequirements.resize(n);
    }
    const auto req_blobs = eobjparse::sections::EncodeLibraryRequirements(raw.program.libraryRequirements);
    raw.program.libMinCmdCountsRaw = req_blobs.commandCounts;
    raw.program.libMinTypeCountsRaw = req_blobs.typeCounts;
    raw.program.libMinConstCountsRaw = req_blobs.constantCounts;
}

std::string project_target_change_error(const eobjparse::Project& raw,
                                        eobjparse::sections::CompileTarget target) {
    using Target = eobjparse::sections::CompileTarget;
    const auto previous = raw.systemInfo.target;
    if (previous == target) return {};
    if (eobjparse::sections::IsMobileNativeTarget(previous) !=
        eobjparse::sections::IsMobileNativeTarget(target)) {
        return "移动原生程序 (实验性) 与桌面/全平台工程不能直接互转。请新建目标工程并迁移所需代码。";
    }
    if (previous == Target::UniversalApp || target == Target::UniversalApp)
        return "全平台程序与普通工程不能直接互转。请新建目标工程并迁移所需代码。";
    return {};
}

bool create_new_project(ProjectTemplateKind kind,
                        const std::string& project_name_utf8,
                        const CoreLibraryMeta& core_meta,
                        IdeProjectDoc& out_doc,
                        uint32_t entry_preference) {
    IdeProjectDoc doc;
    doc.project_format = ProjectFormat::EzDir;
    auto& raw = doc.raw;

    // 1. 系统信息段 (0x02) —— 新版工程统一默认 UTF-8
    raw.hasSystemInfo = true;
    raw.systemInfo.major = 5;
    raw.systemInfo.minor = 9;
    raw.systemInfo.magic = eobjparse::sections::kSystemInfoMagic;
    raw.systemInfo.charset = eobjparse::text::Charset::Utf8;
    set_ert_source_version(raw.systemInfo);
    raw.systemInfo.fileType = eobjparse::sections::FileType::Source;
    raw.systemInfo.reserved = 0;
    raw.systemInfo.target = static_cast<eobjparse::sections::CompileTarget>(static_cast<uint32_t>(kind));

    // 2. 用户信息段 (0x01)
    raw.hasUserInfo = true;
    raw.userInfo.programName = project_name_utf8.empty() ? "新建程序" : project_name_utf8;
    raw.userInfo.major = 1;
    raw.userInfo.minor = 0;
    raw.userInfo.build = 0;
    raw.userInfo.revision = 0;
    raw.userInfo.omitVersion = 0;
    raw.userInfo.writeVersionInApp = true;

    // 3. 程序段 (0x03)
    raw.hasProgram = true;
    raw.program.magic = eobjparse::sections::kProgramMagic;
    raw.program.allocatedId = 0x10005u;
    raw.program.flags = 1u;
    raw.program.hasProgramGuid = true;
    raw.program.programGuid = generate_random_guid();

    if (edk::runtime::from_guid(core_meta.guid) != edk::runtime::CoreKind::Ert) return false;
    const bool universal = kind == ProjectTemplateKind::UniversalApp;
    eobjparse::sections::LibraryDescriptor runtime;
    runtime.file = "ert";
    runtime.guid = core_meta.guid;
    runtime.major = core_meta.major_ver;
    runtime.minor = core_meta.minor_ver;
    runtime.name = core_meta.name;
    runtime.wellFormed = true;
    runtime.raw = eobjparse::sections::FormatLibraryDescriptor(runtime);
    raw.program.libraries.push_back(std::move(runtime));

    eobjparse::sections::LibraryRequirement req;
    req.commands = core_meta.cmd_count;
    req.types = core_meta.type_count;
    req.constants = core_meta.const_count;
    raw.program.libraryRequirements.push_back(req);
    if (project_ui_kind(raw.systemInfo.target) != edk::runtime::UiKind::None) {
        eobjparse::sections::LibraryDescriptor ui;
        ui.file = universal ? "algui" : "win32";
        ui.guid = universal ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
        ui.name = universal ? "AlGUI 界面支持库" : "Windows 基础窗口支持库";
        ui.major = 1;
        ui.minor = 0;
        ui.wellFormed = true;
        ui.raw = eobjparse::sections::FormatLibraryDescriptor(ui);
        raw.program.libraries.push_back(std::move(ui));
        raw.program.libraryRequirements.emplace_back();
    }
    const auto req_blobs = eobjparse::sections::EncodeLibraryRequirements(raw.program.libraryRequirements);
    raw.program.libMinCmdCountsRaw = req_blobs.commandCounts;
    raw.program.libMinTypeCountsRaw = req_blobs.typeCounts;
    raw.program.libMinConstCountsRaw = req_blobs.constantCounts;

    // 4. 程序资源段 (0x04)
    raw.resource.present = true;

    auto make_handler = [](uint32_t id, uint32_t asm_id, uint32_t flags,
                           uint32_t result_type, const std::string& name,
                           eobjparse::bytes statements) {
        eobjparse::sections::Handler h;
        h.id = id;
        h.assembly = asm_id;
        h.flags = flags;
        h.resultType = result_type;
        h.name = name;
        h.code.statements = std::move(statements);
        (void)eobjparse::program::ReindexHandlerBlocks(h.code);
        return h;
    };
    auto make_empty_handler = [&](uint32_t id, uint32_t asm_id, uint32_t flags,
                                  uint32_t result_type, const std::string& name) {
        return make_handler(id, asm_id, flags, result_type, name, store_detail::make_empty_statement_bytes());
    };

    if (kind == ProjectTemplateKind::WinForm && entry_preference == 2u) {
        // 对齐原版易语言「系统配置 -> 基本 -> 通过名称为“_启动子程序”的子程序启动」：
        // 新建 Windows 窗口程序时创建「程序集1」与「_启动子程序 (整数型)」，不预先生成「_启动窗口」；
        // 保留 WindowsForm 目标与 win32 支持库，后续可随时插入窗口并由载入()调入。
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kMainId = 0x04010001u;

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.name = "程序集1";
        a.members.push_back(kMainId);

        auto main_h = make_handler(
            kMainId, kAsmId, 0u, edk::abi::Raw(edk::abi::SystemDataType::Int), "_启动子程序",
            make_return_zero_statement_bytes());
        main_h.remark = "本子程序在程序启动后最先执行";
        raw.program.handlers.push_back(std::move(main_h));
        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod = 0u;
    } else if (kind == ProjectTemplateKind::WinForm) {
        constexpr uint32_t kFormId = 0x52010001u;
        constexpr uint32_t kRootUnitId = 0x06010000u;

        // 对齐原版易语言（e-window-exe-new-proj.e）与 MFC CreateBlankWindowProgram：
        // 新建 Windows 窗口程序默认只创建「_启动窗口」（record.assemblyId = 0），
        // 不预先生成「窗口程序集_启动窗口」，直到首次添加事件时才由 ensure_form_assembly 延迟创建。
        raw.program.mainMethod = 0u;

        eobjparse::sections::Form form;
        form.id = kFormId;
        form.name = "_启动窗口";
        form.remark = "在程序启动后自动调入本窗口";
        form.record.assemblyId = 0u;

        eobjparse::sections::FormUnit root;
        root.id = kRootUnitId;
        root.dataType = window_root_type(raw);
        root.name = "_启动窗口";
        root.remark = form.remark;
        root.left = 50;
        root.top = 50;
        root.width = 380;
        root.height = 250;
        root.parent = 0u;
        root.flags = 1u;
        root.tabIndex = -1;
        root.complete = true;
        form.units.push_back(std::move(root));
        raw.resource.forms.push_back(std::move(form));
    } else if (universal) {
        std::string name;
        size_t fi, ai;
        if (!insert_new_form(raw, name, fi, ai)) return false;
    } else if (eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target)) {
        constexpr uint32_t kFormId = 0x52010001u;
        constexpr uint32_t kRootUnitId = 0x16010001u;
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kInitId = 0x04010001u;

        eobjparse::sections::Form form;
        form.id = kFormId;
        form.name = "主页面";
        form.remark = "移动原生主页面（@后端: mobile）";
        form.record.assemblyId = kAsmId;

        eobjparse::sections::FormUnit root;
        root.id = kRootUnitId;
        root.dataType = eobjparse::universal::kMobilePageDataType;
        root.name = "主页面";
        root.remark = form.remark;
        root.left = 0;
        root.top = 0;
        root.width = 390;
        root.height = 844;
        root.parent = 0u;
        root.flags = 1u;
        root.tabIndex = -1;
        root.complete = true;
        form.units.push_back(std::move(root));
        raw.resource.forms.push_back(std::move(form));

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.owner = kFormId;
        a.name = "主页面";
        a.members.push_back(kInitId);

        auto init_h = make_empty_handler(kInitId, kAsmId, 0u, 0u, "初始化");
        init_h.remark = "页面首次展示时调用";
        raw.program.handlers.push_back(std::move(init_h));
        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod = 0u;

        doc.mobile_page_uis["主页面"] = default_mobile_page_ui_ez(
            raw.systemInfo.target, raw.userInfo.programName, "主页面", true);
    } else {
        constexpr uint32_t kAsmId = 0x09010000u;
        constexpr uint32_t kMainId = 0x04010001u;

        eobjparse::sections::Assembly a;
        a.id = kAsmId;
        a.name = "程序集1";
        a.members.push_back(kMainId);

        const bool is_console =
            (kind == ProjectTemplateKind::WinConsole || kind == ProjectTemplateKind::LinuxConsole);
        const uint32_t main_ret =
            is_console ? edk::abi::Raw(edk::abi::SystemDataType::Int) : 0u;
        auto main_h = is_console
            ? make_handler(kMainId, kAsmId, 0u, main_ret, "_启动子程序",
                           make_return_zero_statement_bytes())
            : make_empty_handler(kMainId, kAsmId, 0u, main_ret, "_启动子程序");
        if (is_console) {
            main_h.remark = "本子程序在程序启动后最先执行";
        }
        raw.program.handlers.push_back(std::move(main_h));

        if (kind == ProjectTemplateKind::WinDll) {
            constexpr uint32_t kPubId = 0x04010002u;
            constexpr uint32_t kPrivId = 0x04010003u;
            a.members.push_back(kPubId);
            a.members.push_back(kPrivId);
            raw.program.handlers.push_back(make_empty_handler(kPubId, kAsmId, 8u, 0u, "TestPub1"));
            raw.program.handlers.push_back(make_empty_handler(kPrivId, kAsmId, 0u, 0u, "未公开子程序"));
        } else if (kind == ProjectTemplateKind::WinModule || kind == ProjectTemplateKind::LinuxModule) {
            constexpr uint32_t kTmpId = 0x04010002u;
            a.members.push_back(kTmpId);
            raw.program.handlers.push_back(make_empty_handler(kTmpId, kAsmId, 0u, 0u, "_临时子程序"));
        }

        raw.program.assemblies.push_back(std::move(a));
        raw.program.mainMethod =
            (kind == ProjectTemplateKind::WinModule || kind == ProjectTemplateKind::LinuxModule)
                ? 0u
                : kMainId;
    }

    doc.loaded = true;
    doc.dirty = false;
    out_doc = std::move(doc);
    return true;
}

MigrationDiagnosticSummary parse_migration_diagnostic(std::string_view raw_output_utf8) {
    MigrationDiagnosticSummary out;

    auto read_str_field = [](yyjson_val* obj, const char* key) -> std::string {
        if (!obj) return {};
        yyjson_val* v = yyjson_obj_get(obj, key);
        if (!v || !yyjson_is_str(v)) return {};
        const char* s = yyjson_get_str(v);
        const size_t n = yyjson_get_len(v);
        return s ? std::string(s, n) : std::string{};
    };

    auto try_parse_json = [](std::string_view slice) -> yyjson_doc* {
        if (slice.empty()) return nullptr;
        return yyjson_read(slice.data(), slice.size(), YYJSON_READ_NOFLAG);
    };

    const std::string trimmed_all = store_detail::trim_utf8(std::string(raw_output_utf8));
    yyjson_doc* jdoc = nullptr;
    if (!trimmed_all.empty()) {
        if (trimmed_all.front() == '{') {
            jdoc = try_parse_json(trimmed_all);
        }
        if (!jdoc) {
            // Try individual lines (stdout/stderr may contain non-JSON log lines before/after JSON)
            size_t pos = 0;
            while (pos < raw_output_utf8.size() && !jdoc) {
                const size_t nl = raw_output_utf8.find('\n', pos);
                const std::string_view line = (nl == std::string_view::npos)
                    ? raw_output_utf8.substr(pos)
                    : raw_output_utf8.substr(pos, nl - pos);
                const std::string tline = store_detail::trim_utf8(std::string(line));
                if (!tline.empty() && tline.front() == '{' && tline.back() == '}') {
                    jdoc = try_parse_json(tline);
                }
                if (nl == std::string_view::npos) break;
                pos = nl + 1;
            }
        }
        if (!jdoc) {
            const size_t first_brace = raw_output_utf8.find('{');
            const size_t last_brace = raw_output_utf8.rfind('}');
            if (first_brace != std::string_view::npos &&
                last_brace != std::string_view::npos && last_brace > first_brace) {
                jdoc = try_parse_json(raw_output_utf8.substr(first_brace, last_brace - first_brace + 1));
            }
        }
    }

    if (jdoc) {
        yyjson_val* root = yyjson_doc_get_root(jdoc);
        if (yyjson_is_obj(root)) {
            out.parsed_json = true;
            out.status = read_str_field(root, "status");
            out.top_error = store_detail::trim_utf8(read_str_field(root, "error"));
            if (yyjson_val* rv = yyjson_obj_get(root, "restored"); rv && yyjson_is_num(rv)) {
                out.restored = yyjson_get_uint(rv);
            }
            if (yyjson_val* pv = yyjson_obj_get(root, "pending"); pv && yyjson_is_num(pv)) {
                out.pending = yyjson_get_uint(pv);
            }
            if (yyjson_val* issues = yyjson_obj_get(root, "issues"); yyjson_is_arr(issues)) {
                size_t idx = 0, max = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach(issues, idx, max, item) {
                    if (!yyjson_is_obj(item)) continue;
                    MigrationDiagnosticIssue iss;
                    iss.severity = read_str_field(item, "severity");
                    iss.message = store_detail::trim_utf8(read_str_field(item, "message"));
                    iss.handler = store_detail::trim_utf8(read_str_field(item, "handler"));
                    if (yyjson_val* ov = yyjson_obj_get(item, "offset"); ov && yyjson_is_num(ov)) {
                        iss.offset = static_cast<uint32_t>(yyjson_get_uint(ov));
                        iss.has_offset = true;
                    }
                    if (iss.message.empty() && iss.handler.empty()) continue;

                    std::string prefix;
                    if (iss.severity == "error") prefix = "[错误] ";
                    else if (iss.severity == "repair") prefix = "[待修复] ";
                    else if (iss.severity == "warning") prefix = "[警告] ";
                    else if (!iss.severity.empty()) prefix = "[" + iss.severity + "] ";

                    std::string line = prefix;
                    const bool msg_has_handler = !iss.handler.empty() &&
                        iss.message.find(iss.handler) != std::string::npos;
                    if (!iss.handler.empty() && !msg_has_handler) {
                        line += iss.handler;
                        if (iss.has_offset) line += " (+" + std::to_string(iss.offset) + ")";
                        if (!iss.message.empty()) line += "：";
                    }
                    line += iss.message;
                    iss.display_line = std::move(line);
                    out.issues.push_back(std::move(iss));
                }
            }

            if (out.status == "repair") {
                out.summary_line = "工程转换生成待修复副本";
            } else if (out.status == "converted") {
                out.summary_line = "工程转换完成";
            } else {
                out.summary_line = "工程转换未完成，原文件未改动";
            }
            std::vector<std::string> parts;
            if (!out.status.empty()) parts.push_back("状态：" + out.status);
            if (out.restored > 0 || out.pending > 0) {
                parts.push_back("已还原 " + std::to_string(out.restored) + " 条");
                parts.push_back("待处理 " + std::to_string(out.pending) + " 条");
            }
            if (!out.issues.empty()) {
                parts.push_back("共 " + std::to_string(out.issues.size()) + " 项问题");
            }
            if (!parts.empty()) {
                out.summary_line += "（";
                for (size_t i = 0; i < parts.size(); ++i) {
                    if (i > 0) out.summary_line += "，";
                    out.summary_line += parts[i];
                }
                out.summary_line += "）。";
            } else {
                out.summary_line += "。";
            }
        }
        yyjson_doc_free(jdoc);
    }

    if (!out.parsed_json) {
        size_t pos = 0;
        while (pos < raw_output_utf8.size()) {
            const size_t nl = raw_output_utf8.find('\n', pos);
            const std::string_view line = (nl == std::string_view::npos)
                ? raw_output_utf8.substr(pos)
                : raw_output_utf8.substr(pos, nl - pos);
            const std::string t = store_detail::trim_utf8(std::string(line));
            if (!t.empty()) out.plain_lines.push_back(t);
            if (nl == std::string_view::npos) break;
            pos = nl + 1;
        }
        if (out.plain_lines.empty()) {
            out.summary_line = "工程转换未完成，原文件未改动。";
        } else {
            out.summary_line = "工程转换未完成，原文件未改动：" + out.plain_lines.front();
        }
    }
    return out;
}

bool repair_and_save_source_statement_indices(IdeProjectDoc& doc,
                                              std::string& out_error,
                                              SaveProjectStats& out_stats) {
    if (doc.source_statement_issues.empty()) {
        out_error = "当前工程没有需要修复的语句索引。";
        return false;
    }

    auto repaired = doc;
    for (auto& handler : repaired.raw.program.handlers) {
        if (std::ranges::none_of(doc.source_statement_issues, [&](const auto& issue) {
                return issue.handlerId == handler.id;
            })) {
            continue;
        }
        if (!eobjparse::program::ReindexHandlerBlocks(handler.code)) {
            out_error = "无法恢复子程序「" + handler.name + "」的语句索引。";
            return false;
        }
        handler.code.offsets = eobjparse::program::DecodeStatementOffsets(
            {handler.code.statementOffsets.data(), handler.code.statementOffsets.size()});
    }
    const auto issues = eobjparse::sections::CheckSourceStatementIndices(repaired.raw.program);
    if (!issues.empty()) {
        out_error = issues.front().diagnostic.ToString();
        return false;
    }

    SaveProjectOptions options;
    options.upgrade_to_utf8 = false;
    options.original_backup_suffix = ".before-repair-" + doc.file_sha256.substr(0, 12) + ".bak";
    if (!save_project_to_file(repaired, doc.path_utf8, out_error, options, &out_stats))
        return false;

    repaired.source_statement_issues.clear();
    doc = std::move(repaired);
    return true;
}

} // namespace easycore_ide::core
