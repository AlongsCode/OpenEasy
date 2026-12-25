#include "driver/module_compile.hpp"

#include "eobjparse/archive/format.hpp"
#include "eobjparse/archive/records.hpp"
#include "eobjparse/archive/writer.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "easyc/program/classes.hpp"
#include "easyc/program/declarations.hpp"
#include "easyc/program/remap.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#include <objbase.h>
#endif

namespace easyc::codegen {
namespace {

constexpr u8 kArchiveHeader[8] = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
constexpr std::size_t kSystemInfoFileTypeOffset = 16;
constexpr std::size_t kSystemInfoCompileTargetOffset = 24;
constexpr u32 kModuleFileType = 3u;
constexpr u32 kWindowsModuleTarget = 1000u;

void WriteLe32At(edk::bytes& data, std::size_t offset, u32 value) {
    if (offset > data.size() || data.size() - offset < 4)
        throw std::runtime_error("EC archive patch out of range");
    u8* dst = data.mutable_data() + offset;
    dst[0] = static_cast<u8>(value & 0xFFu);
    dst[1] = static_cast<u8>((value >> 8) & 0xFFu);
    dst[2] = static_cast<u8>((value >> 16) & 0xFFu);
    dst[3] = static_cast<u8>((value >> 24) & 0xFFu);
}

edk::bytes SerializeProgramSection(const program::ProgramModel& model,
                                     text::Charset charset,
                                     bool protectedModule) {
    if (!model.libraryRequirementsValid ||
        model.libMinCmdCountsRaw.size() != model.libraries.size() * 4 ||
        model.libMinTypeCountsRaw.size() != model.libraries.size() * 2 ||
        model.libMinConstCountsRaw.size() != model.libraries.size() * 2 ||
        ((model.flags & 1u) != 0 && !model.hasProgramGuid))
        throw std::runtime_error("EC module program metadata is incomplete");

    eobjparse::sections::WriteProgramOptions opts;
    opts.protectedLayout = protectedModule;
    opts.zeroPointerSlots = true;
    return eobjparse::sections::WriteProgram(model, charset, opts);
}

edk::bytes SerializeResourceSection(const eobjparse::sections::ProgramResource& resource,
                                      text::Charset charset) {
    eobjparse::ByteWriter w;
    std::vector<eobjparse::PointerFrameEntry> formFrame;
    formFrame.reserve(resource.forms.size());
    for (const auto& form : resource.forms)
        formFrame.push_back({form.id, 0u});
    eobjparse::WritePointerFrame(w, formFrame);
    for (const auto& form : resource.forms) {
        w.U32(form.record.legacyUninitializedWord0);
        w.U32(form.record.assemblyId);
        w.Text(form.name, charset);
        w.Text(form.remark, charset);
        w.U32(static_cast<u32>(form.units.size() + form.menus.size()));
        w.Blob(form.rawUnitTable);
    }
    if (!resource.rawConstantCollection.empty()) {
        w.Raw(resource.rawConstantCollection.data(), resource.rawConstantCollection.size());
    } else if (!resource.constants.empty()) {
        const auto frame = eobjparse::sections::WriteConstantCollection(
            resource.constants, charset, /*rebuildConstantValues=*/false);
        w.Raw(frame.data(), frame.size());
    } else {
        w.Zeros(8);
    }
    w.Blob(resource.rawTemporaryFrame);
    return std::move(w.buffer);
}

edk::bytes SerializeInitialModulesSection(const eobjparse::sections::InitialModules& initial,
                                            text::Charset charset) {
    return eobjparse::sections::WriteInitialModules(initial, charset);
}

edk::bytes SerializePackageFunctionsSection(const eobjparse::sections::PackageInfo& packages,
                                              text::Charset charset) {
    return eobjparse::sections::WritePackageInfo(packages, charset);
}

edk::bytes SerializeClassPublicitySection(const program::ProgramModel& model) {
    eobjparse::ByteWriter w;
    for (const auto& a : model.assemblies) {
        if (a.IsPublicClass()) {
            w.U32(a.id);
            w.U32(a.classFlags);
        }
    }
    return std::move(w.buffer);
}

bool IsSourceOnlySection(u32 id) {
    // 剥离全部仅源码段（0x05/0x06/0x09/0x0A/0x0C/0x0E/0x0F/0x10/0x11）
    // 以及辅助信息段 2（0x0B），后者会在下文依据已公开类模块重新生成。
    return eobjparse::archive::IsSourceOnlySection(id) ||
           id == eobjparse::archive::SectionKindId(eobjparse::archive::SectionKind::AuxInfo2);
}

void AppendArchiveSection(edk::bytes& out,
                          const std::array<std::uint8_t, eobjparse::archive::kRecordSize>& baseRecord,
                          u32 sequence,
                          const edk::bytes& payload,
                          bool encrypted) {
    eobjparse::archive::SectionRecord record{};
    std::memcpy(&record, baseRecord.data(), sizeof(record));
    record.sequence = sequence;
    record.dataChecksum = eobjparse::archive::Xor4({payload.data(), payload.size()});
    record.dataSize = static_cast<u32>(payload.size());
    eobjparse::bytes frame;
    eobjparse::archive::AppendSectionFrame(
        frame, record, std::span<const u8>(payload.data(), payload.size()), encrypted);
    out.append(frame.data(), frame.size());
}

std::array<std::uint8_t, eobjparse::archive::kRecordSize> MakeNamedSectionRecord(
    u32 id, std::string_view utf8Name, u32 important) {
    eobjparse::archive::SectionRecord record{};
    record.id = id;
    record.important = important;
    const std::string gbk = text::EncodeFromUtf8(utf8Name, text::Charset::Gbk);
    eobjparse::archive::EncryptSectionName(id, gbk, record.name);
    std::array<std::uint8_t, eobjparse::archive::kRecordSize> raw{};
    std::memcpy(raw.data(), &record, sizeof(record));
    return raw;
}

}  // namespace

std::vector<bool> ModuleContinuePublicFlags(const eobjparse::sections::ModuleRecords& records) {
    std::vector<bool> flags;
    flags.reserve(records.modules.size());
    for (const auto& mod : records.modules)
        flags.push_back(!mod.legacy && (mod.flags & 1u) != 0);
    return flags;
}

void ApplyModulePublishVisibility(project::MergedProject& merged,
                                  const eobjparse::sections::ModuleRecords& records) {
    const auto continuePublic = ModuleContinuePublicFlags(records);
    std::set<u32> clearAssemblies, clearDataTypes, clearDllCommands, clearGlobals;
    for (std::size_t i = 0; i < merged.modules.modules.size(); ++i) {
        if (i < continuePublic.size() && continuePublic[i])
            continue;
        if (i >= merged.moduleMaps.size() || !merged.moduleMaps[i])
            continue;
        const auto& map = *merged.moduleMaps[i];
        const auto& modModel = merged.modules.modules[i].model;
        for (const auto& a : modModel.assemblies)
            clearAssemblies.insert(map.Apply(a.id));
        for (const auto& t : modModel.dataTypes)
            clearDataTypes.insert(map.Apply(t.id));
        for (const auto& d : modModel.dllCommands)
            clearDllCommands.insert(map.Apply(d.id));
        for (const auto& g : modModel.globals)
            clearGlobals.insert(map.Apply(g.id));
    }

    for (auto& a : merged.model.assemblies) {
        if (clearAssemblies.contains(a.id))
            a.classFlags &= ~1u;
        if (merged.importedAssemblyIds.contains(a.id) && a.IsClass() && !a.IsPublicClass())
            a.name.clear();
    }
    for (auto& t : merged.model.dataTypes) {
        if (clearDataTypes.contains(t.id))
            t.flags &= ~1u;
    }
    for (auto& d : merged.model.dllCommands) {
        if (clearDllCommands.contains(d.id))
            d.flags &= ~(eobjparse::sections::kDllCommandPublicFlag | 0x08u);
    }
    if (!clearGlobals.empty() && merged.model.storedGlobalVariableCount > 0) {
        auto rows = program::ReadDeclarations(merged.model.globalVariablesRaw,
                                              merged.model.storedGlobalVariableCount,
                                              "module globals");
        if (!rows)
            throw std::runtime_error(rows.error().ToString());
        for (auto& row : *rows) {
            if (clearGlobals.contains(row.id) && row.body.size() > 5)
                row.body[5] &= static_cast<u8>(~1u);
        }
        merged.model.globalVariablesRaw = program::BuildDeclarationBlob(*rows);
        for (auto& g : merged.model.globals) {
            if (clearGlobals.contains(g.id))
                g.flags &= static_cast<u16>(~0x0100u);
        }
    }
}

edk::bytes BuildModuleArchiveBytes(
    const eobjparse::archive::Archive& sourceArchive,
    const program::ProgramModel& model,
    const eobjparse::sections::ProgramResource& resource,
    const eobjparse::sections::InitialModules& initial,
    const eobjparse::sections::PackageInfo& packages,
    const eobjparse::sections::AuxInfo3& protection,
    text::Charset charset,
    bool hasReferences,
    bool forceModuleTarget,
    const eobjparse::sections::ExtendedAttributes* attributes) {
    const bool encrypted = protection.HasPassword();
    const edk::bytes classPublicity = SerializeClassPublicitySection(model);
    const bool hasAnyClass = std::ranges::any_of(model.assemblies, [](const auto& a) { return a.IsClass(); });
    const bool hasPackages = !packages.Empty();
    const bool hasResourceContent = !resource.forms.empty() || !resource.constants.empty() ||
                                    !resource.rawConstantCollection.empty();
    const bool hasInitialContent = !initial.handlerIds.empty() || !initial.names.empty();
    edk::bytes extendedAttributesPayload;
    if (attributes) {
        // 模块只发布本次选中的实现，导入方不再用自己的宏重新筛选。
        auto published = *attributes;
        std::erase_if(published.entries, [](const auto& a) {
            return eobjparse::sections::IsEnableCondition(a.name);
        });
        if (!published.Empty() || !published.extraTrailing.empty())
            extendedAttributesPayload = eobjparse::sections::WriteExtendedAttributes(published);
    }

    edk::bytes out;
    out.append(kArchiveHeader, sizeof(kArchiveHeader));

    u32 sequence = 1;
    bool insertedResource = false;
    bool insertedInitial = false;
    bool insertedClassPublicity = false;
    bool insertedPackageInfo = false;
    bool insertedExtendedAttributes = false;
    for (const auto& section : sourceArchive.sections) {
        if (IsSourceOnlySection(section.id))
            continue;
        if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::PackageInfo1) && !hasPackages)
            continue;

        if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::Closing)) {
            if (hasReferences && hasResourceContent && !insertedResource) {
                const auto resRecord = MakeNamedSectionRecord(
                    static_cast<u32>(eobjparse::archive::SectionKind::ProgramResource), "程序资源段", 1u);
                const edk::bytes resPayload = SerializeResourceSection(resource, charset);
                AppendArchiveSection(out, resRecord, sequence++, resPayload, encrypted);
                insertedResource = true;
            }
            if (hasReferences && hasInitialContent && !insertedInitial) {
                const auto initRecord = MakeNamedSectionRecord(
                    static_cast<u32>(eobjparse::archive::SectionKind::InitialModule), "初始模块段", 0u);
                const edk::bytes initPayload = SerializeInitialModulesSection(initial, charset);
                AppendArchiveSection(out, initRecord, sequence++, initPayload, encrypted);
                insertedInitial = true;
            }
            if ((!classPublicity.empty() || hasAnyClass) && !insertedClassPublicity) {
                const auto aux2Record = MakeNamedSectionRecord(
                    static_cast<u32>(eobjparse::archive::SectionKind::AuxInfo2), "辅助信息段2", 0u);
                AppendArchiveSection(out, aux2Record, sequence++, classPublicity, encrypted);
                insertedClassPublicity = true;
            }
            if (hasPackages && !insertedPackageInfo) {
                const auto pkgRecord = MakeNamedSectionRecord(
                    static_cast<u32>(eobjparse::archive::SectionKind::PackageInfo1), "易包信息段1", 0u);
                const edk::bytes pkgPayload = SerializePackageFunctionsSection(packages, charset);
                AppendArchiveSection(out, pkgRecord, sequence++, pkgPayload, encrypted);
                insertedPackageInfo = true;
            }
            if (!extendedAttributesPayload.empty() && !insertedExtendedAttributes) {
                const auto attrRecord = MakeNamedSectionRecord(
                    static_cast<u32>(eobjparse::archive::SectionKind::ExtendedAttributes), "扩展属性段", 0u);
                AppendArchiveSection(out, attrRecord, sequence++, extendedAttributesPayload, encrypted);
                insertedExtendedAttributes = true;
            }
        }

        edk::bytes payload = section.data;
        if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::SystemInfo)) {
            if (payload.size() < kSystemInfoFileTypeOffset + sizeof(u32))
                throw std::runtime_error("EC module system info section is truncated");
            WriteLe32At(payload, kSystemInfoFileTypeOffset, kModuleFileType);
            if (forceModuleTarget && payload.size() >= kSystemInfoCompileTargetOffset + sizeof(u32))
                WriteLe32At(payload, kSystemInfoCompileTargetOffset, kWindowsModuleTarget);
        } else if (attributes && section.id == static_cast<u32>(eobjparse::archive::SectionKind::ExtendedAttributes)) {
            insertedExtendedAttributes = true;
            if (extendedAttributesPayload.empty()) continue;
            payload = extendedAttributesPayload;
        } else if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::Program)) {
            payload = SerializeProgramSection(model, charset, encrypted);
        } else if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::ProgramResource)) {
            insertedResource = true;
            if (hasReferences)
                payload = SerializeResourceSection(resource, charset);
        } else if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::InitialModule)) {
            insertedInitial = true;
            if (hasReferences)
                payload = SerializeInitialModulesSection(initial, charset);
        } else if (section.id == static_cast<u32>(eobjparse::archive::SectionKind::PackageInfo1)) {
            payload = SerializePackageFunctionsSection(packages, charset);
            insertedPackageInfo = true;
        }

        AppendArchiveSection(out, section.rawRecord, sequence++, payload, encrypted);
    }

    if (!encrypted)
        return out;

    const std::string encodedPassword = text::EncodeFromUtf8(protection.password, charset);
    const std::string encodedHint = text::EncodeFromUtf8(protection.hint, charset);
    const edk::bytes::view pwView(reinterpret_cast<const u8*>(encodedPassword.data()),
                                    encodedPassword.size());
    const edk::bytes::view hintView(reinterpret_cast<const u8*>(encodedHint.data()),
                                      encodedHint.size());
    auto wrapped = eobjparse::crypto::ProtectModule(edk::bytes::view(out), pwView, hintView);
    if (!wrapped)
        throw std::runtime_error(wrapped.error());
    return std::move(*wrapped);
}

edk::bytes BuildPackageCompanionEcBytes(
    const eobjparse::archive::Archive& sourceArchive,
    const program::ProgramModel& sourceModel,
    const eobjparse::sections::ProgramResource& sourceResource,
    std::string_view packageName,
    const eobjparse::sections::AuxInfo3& protection,
    text::Charset charset,
    const eobjparse::sections::ExtendedAttributes* attributes) {
    program::ProgramModel model = sourceModel;
    eobjparse::sections::ProgramResource resource = sourceResource;
    eobjparse::sections::InitialModules initial;
    eobjparse::sections::PackageInfo packages;

    // 保留普通程序集里的公开子程序声明，以及公开类（含继承链基类）的类布局与全部方法声明
    // （保留类成员顺序以保证宿主与 .epk 虚表槽位严格一致），清空全部函数体与局部变量。
    std::set<u32> retainedClasses;
    for (const auto& a : model.assemblies) {
        if (!a.IsPublicClass() || a.name.empty())
            continue;
        u32 cur = a.id;
        for (size_t depth = 0; depth < model.assemblies.size() && cur && cur != 0xFFFFFFFFu; ++depth) {
            const auto* cls = model.FindAssembly(cur);
            if (!cls || !cls->IsClass() || cls->name.empty())
                break;
            if (!retainedClasses.insert(cls->id).second)
                break;
            cur = cls->baseClass;
        }
    }

    const auto sourceClasses = program::ClassModel::Build(model, charset);
    std::vector<program::Handler> retainedHandlers;
    std::set<u32> retainedAssemblies = retainedClasses;
    for (auto& h : model.handlers) {
        const auto* owner = model.FindAssembly(h.assembly);
        if (!owner)
            continue;
        const bool keepOrdinary = owner->IsOrdinary() && h.IsPublic();
        bool keepClassMethod = retainedClasses.contains(owner->id);
        if (keepClassMethod && (h.name == "_初始化" || h.name == "_销毁")) {
            // 空的 _初始化/_销毁 不写入配套 .ec，避免宿主每次构造/析构无谓跨包调用。
            const auto* clsInfo = sourceClasses.Find(owner->id);
            const bool hasBody = clsInfo &&
                ((h.name == "_初始化" && clsInfo->initializeId == h.id) ||
                 (h.name == "_销毁" && clsInfo->destroyId == h.id));
            if (!hasBody)
                keepClassMethod = false;
        }
        if (!keepOrdinary && !keepClassMethod)
            continue;
        h.localCount = 0;
        h.localsRaw = {};
        h.localVariables.clear();
        h.code = {};
        retainedAssemblies.insert(h.assembly);
        retainedHandlers.push_back(std::move(h));
    }

    const std::string epkMarker = "_-@M<EPK_" + std::string(packageName) + ">";
    std::vector<program::Assembly> assemblies;
    for (auto& a : model.assemblies) {
        if (!retainedAssemblies.contains(a.id))
            continue;
        eobjparse::ByteWriter memberWriter;
        a.members.clear();
        for (const auto& h : retainedHandlers) {
            if (h.assembly == a.id) {
                memberWriter.U32(h.id);
                a.members.push_back(h.id);
            }
        }
        a.memberIdsRaw = std::move(memberWriter.buffer);
        if (!a.IsClass()) {
            a.variableCount = 0;
            a.variablesRaw = {};
            a.variableList.clear();
        }
        if (a.remark.find("_-@M<EPK_") == std::string::npos) {
            if (!a.remark.empty())
                a.remark += "\r\n";
            a.remark += epkMarker;
        }
        assemblies.push_back(std::move(a));
    }

    model.assemblies = std::move(assemblies);
    model.handlers = std::move(retainedHandlers);
    model.mainMethod = 0;
    model.storedGlobalVariableCount = 0;
    model.globalVariablesRaw = {};
    model.globals.clear();
    model.dllCommands.clear();
    resource.forms.clear();

    packages.packageNames.assign(model.handlers.size(), std::string(packageName));
    return BuildModuleArchiveBytes(
        sourceArchive, model, resource, initial, packages, protection, charset,
        /*hasReferences=*/true, /*forceModuleTarget=*/true, attributes);
}

void WriteNewBinaryFile(const std::filesystem::path& target, std::span<const u8> bytes) {
    namespace fs = std::filesystem;
    if (fs::exists(target))
        throw std::runtime_error("output already exists: " + text::WideToUtf8(target.wstring()));
    const fs::path parent = target.parent_path();
    if (!parent.empty() && !fs::exists(parent))
        throw std::runtime_error("output directory does not exist: " + text::WideToUtf8(parent.wstring()));

    fs::path tempPath;
#if defined(_WIN32)
    GUID guid{};
    wchar_t guidText[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, guidText, 40))
        throw std::runtime_error("cannot allocate temporary output filename");
    tempPath = parent / (std::wstring(L"ec-") + guidText + L".tmp");
#else
    tempPath = target;
    tempPath += ".tmp";
#endif

    try {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out)
            throw std::runtime_error("cannot create temporary output file");
        out.exceptions(std::ios::badbit | std::ios::failbit);
        if (!bytes.empty())
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        out.close();
#if defined(_WIN32)
        if (!MoveFileExW(tempPath.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("cannot publish output file: " + text::WideToUtf8(target.wstring()));
#else
        fs::rename(tempPath, target);
#endif
    } catch (...) {
        std::error_code ignored;
        fs::remove(tempPath, ignored);
        throw;
    }
}

}  // namespace easyc::codegen
