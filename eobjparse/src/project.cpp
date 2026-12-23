#include "eobjparse/project.hpp"

#include <unordered_set>

#include "eobjparse/archive/writer.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/program/statement.hpp"

namespace eobjparse {

namespace {

archive::Section MakePopulatedSection(
    u32 id, std::string name, u16 align, u32 important,
    const std::array<u8, 40>& reserved, bytes payload) {
    archive::Section sec;
    sec.id = id;
    sec.kind = archive::ToSectionKind(id);
    sec.name = std::move(name);
    sec.align = align;
    sec.important = important;
    sec.reserved = reserved;
    sec.dataSize = static_cast<u32>(payload.size());
    sec.data = std::move(payload);
    return sec;
}

std::string DefaultSectionNameUtf8(archive::SectionKind kind) {
    if (kind == archive::SectionKind::Closing)
        return {};
    return text::GbkToUtf8(archive::CanonicalSectionNameGbk(kind));
}

} // namespace

std::expected<Project, Diagnostic> ReadProject(const archive::Archive& archive) {
    Project project;
    project.protectedModule = archive.protectedModule;
    project.trailingArchiveData = archive.trailingData;

    // 1. 先解析系统信息段（SystemInfo），以确定整个归档使用的字符集。
    if (const auto* sec = archive.Find(archive::SectionKind::SystemInfo)) {
        auto sys = sections::ReadSystemInfo(std::span<const u8>(sec->data.data(), sec->data.size()));
        if (!sys)
            return std::unexpected(sys.error());
        project.systemInfo = std::move(*sys);
        project.hasSystemInfo = true;
    }
    const text::Charset charset = project.Charset();

    // 2. 在程序段之前解析 AuxInfo2，以便自动合并类模块的公开/隐藏标志。
    if (const auto* sec = archive.Find(archive::SectionKind::AuxInfo2)) {
        auto aux2 = sections::ReadAuxInfo2(std::span<const u8>(sec->data.data(), sec->data.size()));
        if (!aux2)
            return std::unexpected(aux2.error());
        project.auxInfo2 = std::move(*aux2);
    }

    // 3. 在 PackageInfo1 之前解析程序段（PackageInfo1 依赖子程序总数 handlerCount）。
    if (const auto* sec = archive.Find(archive::SectionKind::Program)) {
        auto prog = sections::ReadProgram(archive, charset);
        if (!prog)
            return std::unexpected(prog.error());
        project.program = std::move(*prog);
        project.hasProgram = true;
    }

    // 4. 在 ModuleRecord2 (0x0F) 之前解析 ModuleRecord (0x0C)，以便校对记录条数。
    if (const auto* sec = archive.Find(archive::SectionKind::ModuleRecord)) {
        auto mods = sections::ReadModuleRecords(
            std::span<const u8>(sec->data.data(), sec->data.size()), charset);
        if (!mods)
            return std::unexpected(mods.error());
        project.moduleRecords = std::move(*mods);
    }

    // 5. 按归档原始顺序遍历全部段，精确保留各段头元信息槽。
    project.sectionSlots.reserve(archive.sections.size());
    for (const auto& sec : archive.sections) {
        SectionSlot slot;
        slot.id = sec.id;
        slot.name = sec.name;
        slot.align = sec.align;
        slot.important = sec.important;
        slot.reserved = sec.reserved;

        const std::span<const u8> data(sec.data.data(), sec.data.size());
        if (!sec.kind) {
            slot.unknownPayload = sec.data;
            project.sectionSlots.push_back(std::move(slot));
            continue;
        }

        switch (*sec.kind) {
            case archive::SectionKind::SystemInfo:
            case archive::SectionKind::Program:
            case archive::SectionKind::AuxInfo2:
            case archive::SectionKind::ModuleRecord:
            case archive::SectionKind::Closing:
                break;

            case archive::SectionKind::UserInfo: {
                auto u = sections::ReadUserInfo(data, charset);
                if (!u) return std::unexpected(u.error());
                project.userInfo = std::move(*u);
                project.hasUserInfo = true;
                break;
            }
            case archive::SectionKind::ProgramResource: {
                auto r = sections::ReadProgramResource(data, charset);
                if (!r) return std::unexpected(r.error());
                project.resource = std::move(*r);
                break;
            }
            case archive::SectionKind::LostProgram: {
                auto lp = sections::ReadLostProgram(data, charset);
                if (!lp) return std::unexpected(lp.error());
                project.lostProgram = std::move(*lp);
                break;
            }
            case archive::SectionKind::EditInfo: {
                auto ei = sections::ReadEditInfo(data, true);
                if (!ei) return std::unexpected(ei.error());
                project.legacyEditInfo = std::move(*ei);
                break;
            }
            case archive::SectionKind::EditInfo2: {
                auto ei2 = sections::ReadEditInfo(data, false);
                if (!ei2) return std::unexpected(ei2.error());
                project.editInfo2 = std::move(*ei2);
                break;
            }
            case archive::SectionKind::InitialModule: {
                auto im = sections::ReadInitialModules(data, charset);
                if (!im) return std::unexpected(im.error());
                project.initialModules = std::move(*im);
                break;
            }
            case archive::SectionKind::AuxInfo1: {
                auto a1 = sections::ReadAuxInfo1(data);
                if (!a1) return std::unexpected(a1.error());
                project.auxInfo1 = std::move(*a1);
                break;
            }
            case archive::SectionKind::PackageInfo1: {
                auto pkg = sections::ReadPackageInfo(data, project.program.handlers.size(), charset);
                if (!pkg) return std::unexpected(pkg.error());
                project.packageInfo = std::move(*pkg);
                break;
            }
            case archive::SectionKind::EditFilter: {
                auto ef = sections::ReadEditFilter(data, charset);
                if (!ef) return std::unexpected(ef.error());
                project.editFilter = std::move(*ef);
                break;
            }
            case archive::SectionKind::ModuleRecord2: {
                const u32 primaryCount = static_cast<u32>(project.moduleRecords.modules.size());
                auto m2 = sections::ReadModuleRecords2(data, primaryCount, charset);
                if (!m2) return std::unexpected(m2.error());
                project.moduleRecords2 = std::move(*m2);
                break;
            }
            case archive::SectionKind::AuxInfo3: {
                auto a3 = sections::ReadAuxInfo3(data, charset);
                if (!a3) return std::unexpected(a3.error());
                project.auxInfo3 = std::move(*a3);
                break;
            }
            case archive::SectionKind::CompileCondition: {
                auto cc = sections::ReadCompileConditions(data, charset);
                if (!cc) return std::unexpected(cc.error());
                project.compileConditions = std::move(*cc);
                break;
            }
            case archive::SectionKind::ExtendedAttributes: {
                auto ea = sections::ReadExtendedAttributes(data);
                if (!ea) return std::unexpected(ea.error());
                project.extendedAttributes = std::move(*ea);
                break;
            }
        }
        project.sectionSlots.push_back(std::move(slot));
    }

    return project;
}

std::expected<Project, Diagnostic> LoadProjectBytes(
    std::span<const u8> raw, std::string_view passwordUtf8) {
    auto loaded = archive::LoadArchiveBytes(raw, passwordUtf8);
    if (!loaded)
        return std::unexpected(loaded.error());
    auto proj = ReadProject(loaded->archive);
    if (!proj)
        return std::unexpected(proj.error());
    proj->wasEncrypted = loaded->wasEncrypted;
    proj->modulePasswordHint = std::move(loaded->modulePasswordHint);
    return proj;
}

std::expected<Project, Diagnostic> LoadProjectFile(
    const std::filesystem::path& path, std::string_view passwordUtf8) {
    auto loaded = archive::LoadArchiveFile(path, passwordUtf8);
    if (!loaded)
        return std::unexpected(loaded.error());
    auto proj = ReadProject(loaded->archive);
    if (!proj)
        return std::unexpected(proj.error());
    proj->wasEncrypted = loaded->wasEncrypted;
    proj->modulePasswordHint = std::move(loaded->modulePasswordHint);
    return proj;
}

archive::Archive BuildArchiveFromProject(
    const Project& project, const WriteProjectOptions& options) {
    const text::Charset sourceCharset = project.Charset();
    const text::Charset targetCharset = options.targetCharset.value_or(sourceCharset);
    const bool charsetChanged = (targetCharset != sourceCharset);

    sections::WriteProgramOptions progOpt;
    progOpt.protectedLayout = project.protectedModule;
    progOpt.zeroPointerSlots = options.zeroPointerSlots;
    progOpt.rebuildVariableTables = options.rebuildVariableTables || charsetChanged;

    sections::WriteResourceOptions resOpt;
    resOpt.zeroPointerSlots = options.zeroPointerSlots;
    resOpt.zeroRuntimeHandles = options.zeroRuntimeHandles;
    resOpt.rebuildConstantValues = options.rebuildConstantValues || charsetChanged;

    sections::SystemInfo sysOut = project.systemInfo;
    if (options.targetCharset)
        sysOut.charset = *options.targetCharset;

    sections::ModuleRecords2 mod2Out = project.moduleRecords2;
    if (options.syncModuleRecords2 && project.moduleRecords.present) {
        std::size_t persistedCount = 0;
        for (const auto& m : project.moduleRecords.modules)
            if (!m.legacy)
                ++persistedCount;
        sections::SyncModuleRecords2(mod2Out, persistedCount);
    }

    sections::Program transcodedProgram;
    const sections::Program* programOut = &project.program;
    if (charsetChanged && project.hasProgram) {
        transcodedProgram = project.program;
        for (auto& h : transcodedProgram.handlers)
            (void)program::TranscodeHandlerCode(h.code, sourceCharset, targetCharset);
        programOut = &transcodedProgram;
    }

    auto serializeKnown = [&](archive::SectionKind kind) -> std::optional<bytes> {
        switch (kind) {
            case archive::SectionKind::SystemInfo:
                return project.hasSystemInfo ? std::optional<bytes>(sections::WriteSystemInfo(sysOut))
                                             : std::nullopt;
            case archive::SectionKind::UserInfo:
                return project.hasUserInfo
                    ? std::optional<bytes>(sections::WriteUserInfo(project.userInfo, targetCharset, false))
                    : std::nullopt;
            case archive::SectionKind::Program:
                return project.hasProgram
                    ? std::optional<bytes>(sections::WriteProgram(*programOut, targetCharset, progOpt))
                    : std::nullopt;
            case archive::SectionKind::ProgramResource:
                return project.resource.present
                    ? std::optional<bytes>(sections::WriteProgramResource(project.resource, targetCharset, resOpt))
                    : std::nullopt;
            case archive::SectionKind::LostProgram:
                return project.lostProgram.present
                    ? std::optional<bytes>(sections::WriteLostProgram(
                          project.lostProgram, targetCharset, progOpt.rebuildVariableTables))
                    : std::nullopt;
            case archive::SectionKind::EditInfo:
                return project.legacyEditInfo.present
                    ? std::optional<bytes>(sections::WriteEditInfo(project.legacyEditInfo))
                    : std::nullopt;
            case archive::SectionKind::EditInfo2:
                return project.editInfo2.present
                    ? std::optional<bytes>(sections::WriteEditInfo(project.editInfo2))
                    : std::nullopt;
            case archive::SectionKind::InitialModule:
                return project.initialModules.present
                    ? std::optional<bytes>(sections::WriteInitialModules(project.initialModules, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::AuxInfo1:
                return project.auxInfo1.present
                    ? std::optional<bytes>(sections::WriteAuxInfo1(project.auxInfo1))
                    : std::nullopt;
            case archive::SectionKind::AuxInfo2:
                return project.auxInfo2.present
                    ? std::optional<bytes>(sections::WriteAuxInfo2(project.auxInfo2))
                    : std::nullopt;
            case archive::SectionKind::ModuleRecord:
                return project.moduleRecords.present
                    ? std::optional<bytes>(sections::WriteModuleRecords(project.moduleRecords, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::PackageInfo1:
                return project.packageInfo.present
                    ? std::optional<bytes>(sections::WritePackageInfo(project.packageInfo, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::EditFilter:
                return project.editFilter.present
                    ? std::optional<bytes>(sections::WriteEditFilter(project.editFilter, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::ModuleRecord2:
                return mod2Out.present
                    ? std::optional<bytes>(sections::WriteModuleRecords2(mod2Out, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::AuxInfo3:
                return project.auxInfo3.present
                    ? std::optional<bytes>(sections::WriteAuxInfo3(project.auxInfo3, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::CompileCondition:
                return project.compileConditions.present
                    ? std::optional<bytes>(sections::WriteCompileConditions(project.compileConditions, targetCharset))
                    : std::nullopt;
            case archive::SectionKind::ExtendedAttributes:
                return (!project.extendedAttributes.entries.empty() || !project.extendedAttributes.extraTrailing.empty())
                    ? std::optional<bytes>(sections::WriteExtendedAttributes(project.extendedAttributes))
                    : std::nullopt;
            case archive::SectionKind::Closing:
                return bytes{};
        }
        return std::nullopt;
    };

    archive::Archive out;
    out.protectedModule = project.protectedModule;
    out.trailingData = project.trailingArchiveData;
    out.trailingBytes = project.trailingArchiveData.size();

    if (!project.sectionSlots.empty()) {
        std::unordered_set<u32> emitted;
        bool closingEmitted = false;
        auto emitNewSections = [&] {
            auto appendIfMissing = [&](archive::SectionKind k) {
                const u32 kid = archive::SectionKindId(k);
                if (emitted.contains(kid))
                    return;
                if (auto payload = serializeKnown(k)) {
                    out.sections.push_back(MakePopulatedSection(
                        kid, DefaultSectionNameUtf8(k), 0u, k == archive::SectionKind::EditFilter ? 1u : 0u, {}, std::move(*payload)));
                    emitted.insert(kid);
                }
            };
            appendIfMissing(archive::SectionKind::EditFilter);
            appendIfMissing(archive::SectionKind::ModuleRecord2);
            appendIfMissing(archive::SectionKind::AuxInfo3);
            appendIfMissing(archive::SectionKind::CompileCondition);
            appendIfMissing(archive::SectionKind::ExtendedAttributes);
        };
        for (const auto& slot : project.sectionSlots) {
            const auto kind = archive::ToSectionKind(slot.id);
            if (!kind) {
                out.sections.push_back(MakePopulatedSection(
                    slot.id, slot.name, slot.align, slot.important, slot.reserved, slot.unknownPayload));
                continue;
            }
            if (*kind == archive::SectionKind::Closing) {
                emitNewSections();
                out.sections.push_back(MakePopulatedSection(
                    slot.id, slot.name, slot.align, slot.important, slot.reserved, {}));
                closingEmitted = true;
                continue;
            }
            if (auto payload = serializeKnown(*kind)) {
                out.sections.push_back(MakePopulatedSection(
                    slot.id, slot.name, slot.align, slot.important, slot.reserved, std::move(*payload)));
                emitted.insert(slot.id);
            }
        }
        if (!closingEmitted) {
            emitNewSections();
            out.sections.push_back(MakePopulatedSection(
                archive::kClosingSectionId, {}, 0u, 0u, {}, {}));
        }
    } else {
        // 新建工程时使用原版 e.exe 的标准段排列顺序。
        const archive::SectionKind kOrder[] = {
            archive::SectionKind::SystemInfo,
            archive::SectionKind::UserInfo,
            archive::SectionKind::Program,
            archive::SectionKind::ProgramResource,
            archive::SectionKind::InitialModule,
            archive::SectionKind::PackageInfo1,
            archive::SectionKind::AuxInfo2,
            archive::SectionKind::ModuleRecord,
            archive::SectionKind::ModuleRecord2,
            archive::SectionKind::LostProgram,
            archive::SectionKind::AuxInfo3,
            archive::SectionKind::CompileCondition,
            archive::SectionKind::EditInfo2,
            archive::SectionKind::EditInfo,
            archive::SectionKind::AuxInfo1,
            archive::SectionKind::EditFilter,
            archive::SectionKind::ExtendedAttributes,
            archive::SectionKind::Closing,
        };
        for (const auto kind : kOrder) {
            if (auto payload = serializeKnown(kind)) {
                out.sections.push_back(MakePopulatedSection(
                    archive::SectionKindId(kind), DefaultSectionNameUtf8(kind), 0u, 0u, {},
                    std::move(*payload)));
            }
        }
    }

    return out;
}

bytes WriteProjectBytes(const Project& project, const WriteProjectOptions& options) {
    const archive::Archive arch = BuildArchiveFromProject(project, options);
    return archive::WriteArchive(arch, arch.protectedModule);
}

bool UpgradeProjectToUtf8(Project& project, std::string* error) {
    if (error) error->clear();
    const text::Charset oldCharset = project.Charset();
    if (oldCharset == text::Charset::Utf8)
        return false;

    if (project.hasProgram) {
        std::vector<sections::HandlerCode> convertedCode;
        convertedCode.reserve(project.program.handlers.size());
        for (const auto& handler : project.program.handlers) {
            auto& code = convertedCode.emplace_back(handler.code);
            if (!program::TranscodeHandlerCode(code, oldCharset, text::Charset::Utf8)) {
                if (error) *error = "无法将子程序「" + handler.name + "」的语句转换为 UTF-8。";
                return false;
            }
        }
        for (std::size_t index = 0; index < project.program.handlers.size(); ++index) {
            auto& h = project.program.handlers[index];
            h.code = std::move(convertedCode[index]);
            h.code.offsets = program::DecodeStatementOffsets(
                std::span<const u8>(h.code.statementOffsets.data(), h.code.statementOffsets.size()));
            h.localsRaw = sections::EncodeVariables(h.localVariables, text::Charset::Utf8, false);
            h.localCount = static_cast<u32>(h.localVariables.size());
            h.argumentsRaw = sections::EncodeVariables(h.argumentVariables, text::Charset::Utf8, false);
            h.argumentCount = static_cast<u32>(h.argumentVariables.size());
        }
        for (auto& a : project.program.assemblies) {
            a.variablesRaw = sections::EncodeVariables(a.variableList, text::Charset::Utf8, false);
            a.variableCount = static_cast<u32>(a.variableList.size());
        }
        project.program.globalVariablesRaw =
            sections::EncodeVariables(project.program.globals, text::Charset::Utf8, false);
        for (auto& dt : project.program.dataTypes) {
            dt.membersRaw = sections::EncodeVariables(dt.memberList, text::Charset::Utf8, false);
            dt.memberCount = static_cast<u32>(dt.memberList.size());
        }
        for (auto& d : project.program.dllCommands) {
            d.parametersRaw = sections::EncodeVariables(d.parameterList, text::Charset::Utf8, false);
            d.parameterCount = static_cast<u32>(d.parameterList.size());
        }
        for (auto& lib : project.program.libraries) {
            if (lib.wellFormed)
                lib.raw = sections::FormatLibraryDescriptor(lib);
        }
    }

    if (project.resource.present) {
        for (auto& c : project.resource.constants) {
            if (c.complete) {
                if (c.kind == edk::ids::ResourceKind::Constant)
                    c.rawValue = sections::EncodeConstantValue(c.decodedValue, text::Charset::Utf8);
                c.rawBody.clear();
            }
        }
        project.resource.rawConstantCollection.clear();
        for (auto& f : project.resource.forms) {
            f.rawUnitTable.clear();
            for (auto& u : f.units) {
                if (u.complete)
                    u.rawPayload.clear();
            }
            for (auto& m : f.menus) {
                if (m.complete)
                    m.rawPayload.clear();
            }
        }
    }

    if (!project.hasSystemInfo) {
        project.hasSystemInfo = true;
        project.systemInfo.major = 5;
        project.systemInfo.minor = 9;
        project.systemInfo.magic = sections::kSystemInfoMagic;
        project.systemInfo.sourceMajor = 5;
        project.systemInfo.sourceMinor = 0;
        project.systemInfo.fileType = sections::FileType::Source;
    }
    project.systemInfo.charset = text::Charset::Utf8;
    return true;
}

std::expected<bytes, Diagnostic> PublishModuleArchive(
    const Project& project, const PublishModuleOptions& options) {
    if (!project.hasSystemInfo || !project.hasProgram) {
        return std::unexpected(MakeError("PUB01", "发布模块失败：工程缺少系统信息段或程序段"));
    }

    const text::Charset sourceCharset = project.Charset();
    const text::Charset targetCharset = options.targetCharset.value_or(sourceCharset);
    const bool charsetChanged = (targetCharset != sourceCharset);

    const std::string password = options.protectWithPassword
        ? (!options.passwordUtf8.empty() ? options.passwordUtf8 : project.auxInfo3.password)
        : std::string{};
    const std::string hint = options.protectWithPassword
        ? (!options.hintUtf8.empty() ? options.hintUtf8 : project.auxInfo3.hint)
        : std::string{};
    const bool useProtectedLayout = options.protectWithPassword && !password.empty();

    archive::Archive arch;
    arch.protectedModule = useProtectedLayout;

    // 1. 系统信息段 (0x02) —— 将 fileType 置为 Module、reserved 置为 0。
    sections::SystemInfo sys = project.systemInfo;
    sys.charset = targetCharset;
    sys.fileType = sections::FileType::Module;
    sys.reserved = 0;
    arch.sections.push_back(MakePopulatedSection(
        archive::SectionKindId(archive::SectionKind::SystemInfo),
        DefaultSectionNameUtf8(archive::SectionKind::SystemInfo), 0u, 1u, {},
        sections::WriteSystemInfo(sys)));

    // 2. 用户信息段 (0x01) —— 按选项裁剪作者联系信息字段 strings[2..9]（与 e.exe:0x455781 一致）。
    if (project.hasUserInfo) {
        arch.sections.push_back(MakePopulatedSection(
            archive::SectionKindId(archive::SectionKind::UserInfo),
            DefaultSectionNameUtf8(archive::SectionKind::UserInfo), 0u, 0u, {},
            sections::WriteUserInfo(project.userInfo, targetCharset, options.stripUserInfoAuthor)));
    }

    // 3. 程序段 (0x03)
    sections::WriteProgramOptions progOpt;
    progOpt.protectedLayout = useProtectedLayout;
    progOpt.zeroPointerSlots = true;
    progOpt.rebuildVariableTables = charsetChanged;
    sections::Program pubProgramCopy;
    const sections::Program* pubProgramOut = &project.program;
    if (charsetChanged) {
        pubProgramCopy = project.program;
        for (auto& h : pubProgramCopy.handlers)
            (void)program::TranscodeHandlerCode(h.code, sourceCharset, targetCharset);
        pubProgramOut = &pubProgramCopy;
    }
    arch.sections.push_back(MakePopulatedSection(
        archive::SectionKindId(archive::SectionKind::Program),
        DefaultSectionNameUtf8(archive::SectionKind::Program), 0u, 1u, {},
        sections::WriteProgram(*pubProgramOut, targetCharset, progOpt)));

    // 4. 程序资源段 (0x04)
    if (project.resource.present) {
        sections::WriteResourceOptions resOpt;
        resOpt.zeroPointerSlots = true;
        resOpt.zeroRuntimeHandles = true;
        resOpt.rebuildConstantValues = charsetChanged;
        arch.sections.push_back(MakePopulatedSection(
            archive::SectionKindId(archive::SectionKind::ProgramResource),
            DefaultSectionNameUtf8(archive::SectionKind::ProgramResource), 0u, 1u, {},
            sections::WriteProgramResource(project.resource, targetCharset, resOpt)));
    }

    // 5. 初始模块段 (0x08)，若存在则写出
    if (project.initialModules.present) {
        arch.sections.push_back(MakePopulatedSection(
            archive::SectionKindId(archive::SectionKind::InitialModule),
            DefaultSectionNameUtf8(archive::SectionKind::InitialModule), 0u, 0u, {},
            sections::WriteInitialModules(project.initialModules, targetCharset)));
    }

    // 6. 易包信息段 1 (0x0D)，若存在则写出
    if (project.packageInfo.present) {
        arch.sections.push_back(MakePopulatedSection(
            archive::SectionKindId(archive::SectionKind::PackageInfo1),
            DefaultSectionNameUtf8(archive::SectionKind::PackageInfo1), 0u, 0u, {},
            sections::WritePackageInfo(project.packageInfo, targetCharset)));
    }

    // 7. 辅助信息段 2 (0x0B) —— 根据程序段中公开的类模块重新生成。
    sections::AuxInfo2 aux2;
    for (const auto& a : project.program.assemblies) {
        if (a.IsClass() && a.classFlags != 0)
            aux2.records.push_back({a.id, a.classFlags});
    }
    if (!aux2.records.empty()) {
        aux2.present = true;
        arch.sections.push_back(MakePopulatedSection(
            archive::SectionKindId(archive::SectionKind::AuxInfo2),
            DefaultSectionNameUtf8(archive::SectionKind::AuxInfo2), 0u, 0u, {},
            sections::WriteAuxInfo2(aux2)));
    }

    // 7.5. 扩展属性段 (0x12) —— 仅导出公开声明（公开数据类型/成员、公开类/方法、公开子程序/参数、公开DLL命令/参数）的扩展属性。
    if (!project.extendedAttributes.entries.empty()) {
        std::unordered_set<u32> publicTopTargets;
        std::unordered_set<u32> publicOwners;
        for (const auto& dt : project.program.dataTypes) {
            if ((dt.flags & 1u) != 0) {
                publicTopTargets.insert(dt.id);
                publicOwners.insert(dt.id);
            }
        }
        std::unordered_set<u32> publicClassIds;
        for (const auto& a : project.program.assemblies) {
            if (a.IsPublicClass()) {
                publicTopTargets.insert(a.id);
                publicOwners.insert(a.id);
                publicClassIds.insert(a.id);
            }
        }
        for (const auto& h : project.program.handlers) {
            if (h.IsPublic() || publicClassIds.contains(h.assembly)) {
                publicTopTargets.insert(h.id);
                publicOwners.insert(h.id);
            }
        }
        for (const auto& d : project.program.dllCommands) {
            if ((d.flags & 0x08u) != 0) {
                publicTopTargets.insert(d.id);
                publicOwners.insert(d.id);
            }
        }

        sections::ExtendedAttributes pubAttrs;
        pubAttrs.version = project.extendedAttributes.version;
        pubAttrs.flags = project.extendedAttributes.flags;
        for (const auto& e : project.extendedAttributes.entries) {
            bool keep = false;
            if (e.ownerId == 0) {
                keep = publicTopTargets.contains(e.targetId);
            } else {
                // 不导出子程序内部的局部变量属性，仅导出公开结构体成员 / 公开子程序参数 / 公开DLL参数 / 公开类成员。
                if (e.targetKind != sections::AttrTargetKind::Local)
                    keep = publicOwners.contains(e.ownerId);
            }
            if (keep)
                pubAttrs.entries.push_back(e);
        }
        if (!pubAttrs.entries.empty()) {
            pubAttrs.present = true;
            arch.sections.push_back(MakePopulatedSection(
                archive::SectionKindId(archive::SectionKind::ExtendedAttributes),
                DefaultSectionNameUtf8(archive::SectionKind::ExtendedAttributes), 0u, 0u, {},
                sections::WriteExtendedAttributes(pubAttrs)));
        }
    }

    // 注意：仅源码段（0x05、0x06、0x09、0x0A、0x0C、0x0E、0x0F、0x10、0x11）
    // 在发布模块时有意省略（由 archive::IsSourceOnlySection 校验）。

    // 8. 收尾段 (0x07)
    arch.sections.push_back(MakePopulatedSection(
        archive::kClosingSectionId, {}, 0u, 0u, {}, {}));

    bytes plain = archive::WriteArchive(arch, useProtectedLayout);
    if (!useProtectedLayout)
        return plain;

    const std::string passGbk = text::EncodeFromUtf8(password, targetCharset);
    const std::string hintGbk = text::EncodeFromUtf8(hint, targetCharset);
    auto encrypted = crypto::ProtectModule(
        std::span<const u8>(plain.data(), plain.size()),
        std::span<const u8>(reinterpret_cast<const u8*>(passGbk.data()), passGbk.size()),
        std::span<const u8>(reinterpret_cast<const u8*>(hintGbk.data()), hintGbk.size()));
    if (!encrypted)
        return std::unexpected(MakeError("PUB02", "加密易模块失败：" + encrypted.error()));
    return *encrypted;
}

} // namespace eobjparse
