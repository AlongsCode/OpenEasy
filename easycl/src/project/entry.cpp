#include "easyc/project/entry.hpp"
#include "easyc/project/entry_names.hpp"

#include "edk/ids.hpp"

namespace easyc::project {

// 5.9 读档时按源语言表 0x65F360 精确替换入口名。保留模型中的原名供事件绑定使用。
EntryNames DefaultEntryNames(text::Charset charset) {
    switch (charset) {
        case text::Charset::Ascii: return {"_MainFunction", "_MainForm"};
        case text::Charset::Big5: return {"_啟動子程序", "_啟動窗口"};
        case text::Charset::Sjis: return {"_スタートサブルーチン", "_スタートフォーム"};
        default: return {"_启动子程序", "_启动窗口"};
    }
}

namespace {

// 英文归档不转码，已用目标 GBK 编码的默认名也能在 5.9 的最终查找中命中。
constexpr EntryNames kGbkBytes{
    "_\xC6\xF4\xB6\xAF\xD7\xD3\xB3\xCC\xD0\xF2", "_\xC6\xF4\xB6\xAF\xB4\xB0\xBF\xDA"};

// 窗体 id 空间：资源段窗口描述符里的窗体 id 是 0x52xxxxxx（例如 0x52010001）。
constexpr u32 kFormIdKind = 0x52000000u;

bool IsFormId(u32 id) { return (id & 0xFF000000u) == kFormIdKind; }

const eobjparse::sections::Form* FindForm(const eobjparse::sections::ProgramResource* resource, u32 formId) {
    if (!resource)
        return nullptr;
    for (const auto& form : resource->forms)
        if (form.id == formId)
            return &form;
    return nullptr;
}

bool IsImportedForm(const program::ProgramModel& model, const eobjparse::sections::Form& form) {
    return form.record.assemblyId != 0 &&
           (edk::ids::ScopeOf(form.record.assemblyId) == edk::ids::kScopeModuleImport ||
            model.IsImportedAssembly(form.record.assemblyId));
}

// 原版按窗体名找启动窗口；窗体被改名时找不到，原版会退到 _启动子程序（见 ResolveEntry）。
// 仅匹配宿主自身的窗体，跳过模块导入的 _启动窗口，避免 .ec 模块劫持宿主入口。
const eobjparse::sections::Form* FindStartupForm(const program::ProgramModel& model,
                                                 const eobjparse::sections::ProgramResource* resource,
                                                 std::string_view name,
                                                 std::string_view canonical) {
    if (!resource)
        return nullptr;
    for (const auto& form : resource->forms) {
        if (IsImportedForm(model, form))
            continue;
        if (form.name == name || form.name == canonical)
            return &form;
    }
    return nullptr;
}

const eobjparse::sections::Form* FindFirstHostForm(const program::ProgramModel& model,
                                                   const eobjparse::sections::ProgramResource* resource) {
    if (!resource)
        return nullptr;
    for (const auto& form : resource->forms) {
        if (!IsImportedForm(model, form))
            return &form;
    }
    return nullptr;
}

}  // namespace

std::string_view EntryKindName(EntryKind kind) {
    switch (kind) {
        case EntryKind::None: return "无";
        case EntryKind::Procedure: return "子程序";
        case EntryKind::Window: return "窗口";
    }
    return "无";
}

std::expected<EntryPoint, Diagnostic> ResolveEntry(const program::ProgramModel& model,
                                                   const eobjparse::sections::SystemInfo* systemInfo,
                                                   const eobjparse::sections::ProgramResource* resource, u32 entryPreference) {
    EntryPoint entry;

    // 程序段里已有入口：直接采用。窗口目标存的是窗体 id（0x52xxxxxx），子程序入口存子程序 id。
    if (model.mainMethod != 0) {
        entry.id = model.mainMethod;
        if (const eobjparse::sections::Form* form = FindForm(resource, entry.id)) {
            entry.kind = EntryKind::Window;
            entry.name = form->name;
            entry.assembly = form->record.assemblyId;
            return entry;
        }
        for (const auto& handler : model.handlers) {
            if (handler.id != entry.id)
                continue;
            entry.kind = EntryKind::Procedure;
            entry.name = handler.name;
            entry.assembly = handler.assembly;
            return entry;
        }
        // 找不到声明：只按 id 空间判断种类，名字给 hex（不编造）。
        entry.kind = IsFormId(entry.id) ? EntryKind::Window : EntryKind::Procedure;
        entry.name = "(未命名入口)";
        return entry;
    }

    const eobjparse::sections::CompileTarget target = systemInfo ? systemInfo->target : eobjparse::sections::CompileTarget::WindowsForm;
    const bool universal = target == eobjparse::sections::CompileTarget::UniversalApp;
    const bool windowTarget = target == eobjparse::sections::CompileTarget::WindowsForm || universal;
    const auto charset = systemInfo ? systemInfo->charset : text::Charset::Gbk;
    const auto names = DefaultEntryNames(charset);
    // 非源码归档在原版也跳过 Big5 / Shift-JIS 的通用转码；模型里的名称已由 reader 解码。
    const bool rawNames = charset == text::Charset::Ascii ||
        (systemInfo && systemInfo->fileType != eobjparse::sections::FileType::Source &&
         (charset == text::Charset::Big5 || charset == text::Charset::Sjis));
    const auto canonicalWindow = rawNames ? text::DecodeToUtf8(kGbkBytes.window, charset) : "_启动窗口";
    const auto canonicalProcedure = rawNames ? text::DecodeToUtf8(kGbkBytes.procedure, charset) : "_启动子程序";
    const bool moduleTarget =
        target == eobjparse::sections::CompileTarget::WindowsModule || target == eobjparse::sections::CompileTarget::LinuxModule;

    // 普通子程序入口：名字 `_启动子程序`，且所属程序集与子程序均不是模块导入
    // （未合并工程高半字节为 0x4；合并工程记录在 model.importedHandlerIds/importedAssemblyIds）。
    const program::Handler* procedure = nullptr;
    for (const auto& handler : model.handlers) {
        if (handler.assembly == 0 ||
            edk::ids::ScopeOf(handler.assembly) == edk::ids::kScopeModuleImport ||
            model.IsImportedHandler(handler.id) ||
            model.IsImportedAssembly(handler.assembly))
            continue;
        if (handler.name == names.procedure || handler.name == canonicalProcedure) {
            procedure = &handler;
            break;
        }
        if (universal && handler.name == "_启动")
            procedure = &handler;
    }

    // 全平台设计工程的首个宿主窗口是主窗口，显式指定的 mainMethod 仍优先。
    const auto* window = universal
        ? FindFirstHostForm(model, resource)
        : FindStartupForm(model, resource, names.window, canonicalWindow);

    // 0x457910：选项 1 优先窗口，其余优先子程序；窗口目标可回退到另一种入口。
    if (windowTarget && window && (entryPreference == 1 || !procedure)) {
        entry.kind = EntryKind::Window;
        entry.id = window->id;
        entry.assembly = window->record.assemblyId;
        entry.name = window->name;
        return entry;
    }
    if (procedure) {
        entry.kind = EntryKind::Procedure;
        entry.id = procedure->id;
        entry.assembly = procedure->assembly;
        entry.name = procedure->name;
        return entry;
    }
    // Exported procedures are roots of a DLL. A startup procedure is optional.
    if (moduleTarget || target == eobjparse::sections::CompileTarget::WindowsDll)
        return entry;
    if (universal)
        return std::unexpected(MakeError("E0002", "全平台工程找不到主窗口或 _启动子程序"));
    if (windowTarget)
        return std::unexpected(MakeError(
            "E0001", "窗口工程找不到 _启动窗口 窗体，也找不到 _启动子程序 入口子程序"));
    return std::unexpected(MakeError("E0002", "工程找不到入口子程序 _启动子程序"));
}

}  // namespace easyc::project
