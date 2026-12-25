#include "module_projection.hpp"
#include "easyc/program/declarations.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/util/reader.hpp"
#include "module_properties.hpp"
#include "packaging/form_serializer.h"
#include <algorithm>
#include <map>
#include <stdexcept>

namespace easyc::codegen
{
    namespace
    {
        using namespace easyc;
        using program::DeclarationRow;
        using program::IdMap;

        template <class T, class E>
        T require(std::expected<T, E> result)
        {
            if (!result)
                throw std::runtime_error(result.error().ToString());
            return std::move(*result);
        }
        void append(edk::bytes &data, u32 value) { data.append(&value, sizeof(value)); }
        void variables(edk::bytes &blob, u32 originalCount, const std::vector<program::Variable> &values)
        {
            auto rows = require(program::ReadDeclarations(blob, originalCount, "module variables"));
            if (values.size() != rows.size())
                throw std::runtime_error("module variable count mismatch");
            for (size_t i = 0; i < rows.size(); ++i)
            {
                auto &r = rows[i];
                auto &v = values[i];
                r.id = v.id;
                r.SetType(v.type);
            }
            blob = program::BuildDeclarationBlob(rows);
        }
        void relocateForm(eobjparse::sections::Form &form, const IdMap &ids, ModuleProperties *properties)
        {
            const bool imported = properties != nullptr;
            std::vector<u32> oldIds, newIds;
            if (imported)
            {
                const size_t count = form.units.size() + form.menus.size();
                if (count > form.rawUnitTable.size() / 8)
                    throw std::runtime_error("invalid imported control table");
                for (size_t i = 0; i < count; ++i)
                {
                    oldIds.push_back(ReadU32At(form.rawUnitTable, i * 4));
                    newIds.push_back(ids.Apply(oldIds.back()));
                }
            }
            std::map<u32, edk::bytes *> bodies;
            auto relocate = [&](u32 id, edk::bytes &raw)
            {
                PackageFormBytes bytes(raw.begin(), raw.end());
                auto field = [&](u32 pos)
                {
                    PackageFormSet(bytes, pos, ids.Apply(PackageFormGet(bytes, pos)));
                };
                if (imported)
                {
                    PackageFormSet(bytes, 0, ids.Type(PackageFormGet(bytes, 0)));
                    if (!PackageFormSpecial(id))
                        properties->convert(bytes, oldIds, newIds);
                    for (u32 pos = 4; pos <= 20; pos += 4)
                        field(pos);
                    auto pos = PackageFormCWndAt(bytes);
                    if (PackageFormSpecial(id))
                        field(pos);
                    else
                    {
                        field(pos + 24);
                        auto children = PackageFormGet(bytes, pos + 28);
                        for (u32 i = 0; i < children; ++i)
                            field(pos + 32 + 4 * i);
                    }
                }
                if (PackageFormSpecial(id))
                    field(PackageFormSpecialHandlerAt(bytes));
                else
                {
                    auto pos = PackageFormEventCountAt(bytes);
                    auto count = PackageFormGet(bytes, pos);
                    for (u32 i = 0; i < count; ++i)
                        field(pos + 8 + i * 8);
                }
                raw.assign(bytes.data(), bytes.size());
                bodies.emplace(id, &raw);
            };
            for (auto &u : form.units)
            {
                relocate(u.id, u.rawPayload);
                if (imported) {
                    // AppendModuleResource 已经重映射过 u.dataType，这里直接与重定位后的 rawPayload[0..3] 对齐，避免二次重映射
                    if (u.rawPayload.size() >= 4)
                        u.dataType = ReadU32At(u.rawPayload, 0);
                } else {
                    u.dataType = ids.Type(u.dataType);
                }
                if (imported && u.complete)
                {
                    const auto start = u.eventsEnd + 20;
                    if (start > u.rawPayload.size())
                        throw std::runtime_error("invalid module property offset");
                    u.properties.assign(u.rawPayload.data() + start, u.rawPayload.size() - start);
                }
            }
            for (auto &m : form.menus)
                relocate(m.id, m.rawPayload);
            std::vector<DeclarationRow> rows;
            for (size_t i = 0; i < bodies.size(); ++i)
            {
                auto id = ReadU32At(form.rawUnitTable, i * 4);
                if (imported)
                    id = ids.Apply(id);
                rows.push_back({id, *bodies.at(id)});
            }
            form.rawUnitTable = program::BuildDeclarationBlob(rows);
        }
    } // namespace

    std::vector<u32> PrepareModuleProjection(project::MergedProject &merged,
                                             const eobjparse::sections::ProgramResource &host,
                                             eobjparse::sections::InitialModules &initial, eobjparse::sections::LostProgram &names,
                                             text::Charset charset, const Libraries &libraries,
                                             const std::vector<bool> *continuePublic)
    {
        auto &m = merged.model;
        std::vector<u32> imported;
        auto keepPublicFor = [&](size_t moduleIndex) {
            return continuePublic && moduleIndex < continuePublic->size() && (*continuePublic)[moduleIndex];
        };
        for (auto &a : m.assemblies)
        {
            a.memberIdsRaw.clear();
            for (auto id : a.members)
                append(a.memberIdsRaw, id);
            variables(a.variablesRaw, a.variableCount, a.variableList);
        }
        for (auto &h : m.handlers)
        {
            const bool fromModule = merged.importedHandlerIds.contains(h.id);
            const auto handlerMapPtr = m.HandlerIdMapPtr(h.id);
            const auto implicit = merged.implicitArgumentCounts.find(h.id);
            const size_t extra = implicit == merged.implicitArgumentCounts.end() ? 0 : implicit->second;
            // The native class preparer inserts its own _自身. Its reconnect pass
            // resolves the relocated implicit reference against that parameter by saved
            // name.
            for (size_t i = 0; i < extra; ++i)
            {
                const auto &v = h.argumentVariables[i];
                const auto gbk = text::Utf8ToGbk(v.name);
                u32 sum = 0;
                for (u8 ch : gbk)
                    sum += (ch >= 'a' && ch <= 'z') ? ch - 32 : ch;
                const u32 key =
                    ((gbk.size() + 1) << 24) | ((sum & 65535) << 8) | static_cast<u8>(gbk.front());
                names.savedNames.push_back({v.id, key, v.name});
            }
            h.argumentCount -= extra;
            h.argumentVariables.erase(h.argumentVariables.begin(), h.argumentVariables.begin() + extra);
            variables(h.argumentsRaw, h.argumentCount, h.argumentVariables);
            variables(h.localsRaw, h.localCount, h.localVariables);
            auto result = program::MaterializeHandlerReferences(m, h, fromModule);
            if (!result)
                throw std::runtime_error(h.name + " " + result.error().ToString());
            if (fromModule && (h.assembly >> 28) != 4) {
                const auto modIt = std::ranges::find(merged.moduleMaps, handlerMapPtr);
                const bool keepPublic = modIt != merged.moduleMaps.end() &&
                    keepPublicFor(static_cast<size_t>(modIt - merged.moduleMaps.begin()));
                if (!keepPublic)
                    h.flags &= ~8u;
            }
        }
        // The 5.9 entry and name resolvers visit host declarations before imports.
        std::stable_partition(m.handlers.begin(), m.handlers.end(),
                              [&](const auto &h)
                              { return !merged.importedHandlerIds.contains(h.id); });
        std::stable_partition(m.assemblies.begin(), m.assemblies.end(),
                              [&](const auto &a)
                              { return !merged.importedAssemblyIds.contains(a.id); });
        m.libMinCmdCountsRaw.clear();
        m.libMinTypeCountsRaw.clear();
        m.libMinConstCountsRaw.clear();
        for (const auto &q : m.libraryRequirements)
        {
            append(m.libMinCmdCountsRaw, q.commands);
            const u16 types = static_cast<u16>(q.types), constants = static_cast<u16>(q.constants);
            m.libMinTypeCountsRaw.append(&types, sizeof(types));
            m.libMinConstCountsRaw.append(&constants, sizeof(constants));
        }
        std::map<u32, edk::bytes> constants;
        auto collect = [&](const eobjparse::sections::ProgramResource &resource, const IdMap &map, bool fromModule)
        {
            edk::bytes synthesizedFrame;
            const auto *framePtr = &resource.rawConstantCollection;
            if (framePtr->empty())
            {
                if (resource.constants.empty())
                    return;
                synthesizedFrame = eobjparse::sections::WriteConstantCollection(
                    resource.constants, charset, /*rebuildConstantValues=*/false);
                framePtr = &synthesizedFrame;
            }
            const auto &frame = *framePtr;
            if (frame.size() < 8 || ReadU32At(frame, 4) != frame.size() - 8)
                throw std::runtime_error("invalid module constant frame");
            auto count = ReadU32At(frame, 0);
            if (count > (frame.size() - 8) / 8)
                throw std::runtime_error("invalid module constant count");
            for (u32 i = 0; i < count; ++i)
            {
                auto id = map.Apply(ReadU32At(frame, 8 + i * 4));
                const size_t recordsStart = 8 + size_t(count) * 8;
                const auto offset = ReadU32At(frame, 8 + (count + i) * 4);
                if (offset > frame.size() - recordsStart)
                    throw std::runtime_error("invalid module constant offset");
                size_t at = recordsStart + offset;
                if (at > frame.size() || frame.size() - at < 4 || ReadU32At(frame, at) > frame.size() - at - 4)
                    throw std::runtime_error("invalid module constant");
                edk::bytes body(frame.data() + at + 4, ReadU32At(frame, at));
                if (fromModule)
                {
                    if (body.size() < 2)
                        throw std::runtime_error("short constant record");
                    body[0] &= static_cast<u8>(~(eobjparse::sections::kConstantPublicFlag | 0x01u));
                    imported.push_back(id);
                }
                constants[id] = std::move(body);
            }
        };
        const IdMap empty;
        const auto &hostMap = merged.hostMap ? *merged.hostMap : empty;
        ModuleProperties properties(libraries);
        collect(host, empty, false);
        size_t f = 0;
        for (; f < host.forms.size(); ++f)
            relocateForm(merged.resource.forms[f], hostMap, nullptr);
        auto initialIds = require(initial.ValidatedHandlerIds());
        initial.rawHandlerIds.clear();
        initial.handlerIds.clear();
        for (auto id : initialIds)
            initial.handlerIds.push_back(hostMap.Apply(id));
        for (size_t i = 0; i < merged.modules.modules.size(); ++i)
        {
            auto &module = merged.modules.modules[i];
            const auto &map = merged.moduleMaps.at(i) ? *merged.moduleMaps[i] : empty;
            for (auto entry : require(eobjparse::sections::ReadLostProgram(module.archive, charset)).savedNames)
            {
                if (map.Contains(entry.id))
                {
                    entry.id = map.Apply(entry.id);
                    names.savedNames.push_back(std::move(entry));
                }
            }
            auto addRows = [&](const edk::bytes &blob, u32 count)
            {
                for (u32 j = 0; j < count; ++j)
                    imported.push_back(map.Apply(ReadU32At(blob, j * 4)));
            };
            for (auto &h : module.model.handlers)
            {
                addRows(h.localsRaw, h.localCount);
                addRows(h.argumentsRaw, h.argumentCount);
            }
            for (auto &a : module.model.assemblies)
                addRows(a.variablesRaw, a.variableCount);
            for (auto &t : module.model.dataTypes)
                addRows(t.membersRaw, t.memberCount);
            for (auto &d : module.model.dllCommands)
                addRows(d.parametersRaw, d.parameterCount);
            for (auto &g : module.model.globals)
                imported.push_back(map.Apply(g.id));
            if (module.resource)
            {
                collect(*module.resource, map, !keepPublicFor(i));
                for (size_t j = 0; j < module.resource->forms.size(); ++j)
                    relocateForm(merged.resource.forms.at(f++), map, &properties);
            }
            // 易包函数表（0x0D PackageInfo1）已由 compile.cpp 传播到宿主 packages 并在代码生成期发射懒解析桩。
            const auto init = require(eobjparse::sections::ReadInitialModules(module.archive, charset));
            initial.names.insert(initial.names.end(), init.names.begin(), init.names.end());
            if (module.model.mainMethod)
                initial.names.push_back(module.resolvedPath);
        }
        for (auto id : require(std::move(merged.moduleInitializers)))
            initial.handlerIds.push_back(id);
        std::vector<DeclarationRow> rows;
        for (auto &c : merged.resource.constants)
            rows.push_back({c.id, std::move(constants.at(c.id))});
        auto block = program::BuildDeclarationBlob(rows);
        auto &frame = merged.resource.rawConstantCollection;
        frame.clear();
        append(frame, rows.size());
        append(frame, block.size());
        frame.append(block);
        return imported;
    }
} // namespace easyc::codegen
