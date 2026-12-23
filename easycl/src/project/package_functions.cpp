#include "easyc/project/package_functions.hpp"

#include <unordered_map>

#include "easyc/program/model.hpp"

namespace easyc::project {

// Module merge removes host signatures and puts imported handlers before the host.
void RemapHostPackageNames(eobjparse::sections::PackageInfo& packages,
                           const program::ProgramModel& host,
                           const program::ProgramModel& merged) {
    std::unordered_map<u32, std::string> byId;
    for (std::size_t i = 0; i < host.handlers.size(); ++i)
        if (!packages.packageNames.at(i).empty())
            byId.emplace(host.handlers[i].id, std::move(packages.packageNames[i]));
    packages.packageNames.assign(merged.handlers.size(), {});
    if (byId.empty())
        return;
    for (std::size_t i = 0; i < merged.handlers.size(); ++i)
        if (auto it = byId.find(merged.handlers[i].id); it != byId.end())
            packages.packageNames[i] = std::move(it->second);
}

}  // namespace easyc::project
