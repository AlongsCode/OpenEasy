#include "easyc/project/model.hpp"

#include "eobjparse/sections/program.hpp"

namespace easyc::project {

std::expected<Project, Diagnostic> ReadProject(const eobjparse::archive::Archive& archive) {
    Project project;
    auto system = eobjparse::sections::ReadSystemInfo(archive);
    if (!system) return std::unexpected(FromEobjparse(system.error()));
    project.system = *system;
    const auto charset = system->charset;
    auto program = eobjparse::sections::ReadProgram(archive, charset);
    if (!program) return std::unexpected(FromEobjparse(program.error()));
    project.program = std::move(*program);
    auto modules = eobjparse::sections::ReadProjectModules(archive, charset, project.program);
    if (!modules) return std::unexpected(FromEobjparse(modules.error()));
    project.modules = std::move(*modules);
    auto resource = eobjparse::sections::ReadProgramResource(archive, charset);
    if (!resource) return std::unexpected(FromEobjparse(resource.error()));
    project.resource = std::move(*resource);
    if (archive.Find(eobjparse::archive::SectionKind::UserInfo)) {
        auto user = eobjparse::sections::ReadUserInfo(archive, charset);
        if (!user) return std::unexpected(FromEobjparse(user.error()));
        project.user = std::move(*user);
    }
    auto names = eobjparse::sections::ReadLostProgram(archive, charset);
    if (!names) return std::unexpected(FromEobjparse(names.error()));
    project.names = std::move(*names);
    auto initial = eobjparse::sections::ReadInitialModules(archive, charset);
    if (!initial) return std::unexpected(FromEobjparse(initial.error()));
    project.initialModules = std::move(*initial);
    auto conditions = eobjparse::sections::ReadCompileConditions(archive, charset);
    if (!conditions) return std::unexpected(FromEobjparse(conditions.error()));
    project.conditions = std::move(*conditions);
    auto extAttrs = eobjparse::sections::ReadExtendedAttributes(archive);
    if (!extAttrs) return std::unexpected(FromEobjparse(extAttrs.error()));
    project.extendedAttributes = std::move(*extAttrs);
    auto packages = eobjparse::sections::ReadPackageInfo(archive, project.program.handlers.size(), charset);
    if (!packages) return std::unexpected(FromEobjparse(packages.error()));
    project.packages = std::move(*packages);
    auto protection = eobjparse::sections::ReadAuxInfo3(archive, charset);
    if (!protection) return std::unexpected(FromEobjparse(protection.error()));
    project.moduleProtection = std::move(*protection);
    if (const auto* aux = archive.Find(eobjparse::archive::SectionKind::AuxInfo1))
        project.sourceEventNames = aux->data;
    return project;
}

} // namespace easyc::project
