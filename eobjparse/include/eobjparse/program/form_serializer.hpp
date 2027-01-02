#pragma once

// 窗口事件绑定器与运行期 PE 窗口资源段序列化器（对应 e.exe 4E6670/4E84C0/430FA0/42EE90）。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "edk/form_layout.hpp"
#include "edk/ids.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::program {

struct FormEventParameter {
    u32 type = 0;
    u32 flags = 0;
    bool array = false;
};

struct FormEventDesc {
    i32 index = 0;
    std::string name; // UTF-8
    u32 resultType = 0;
    std::vector<FormEventParameter> parameters;
};

struct FormTypeEvents {
    u32 datatype = 0;
    bool acceptsBuiltinEvents = false;
    std::vector<FormEventDesc> events;
};

struct FormHandlerDesc {
    u32 id = 0;
    u32 assembly = 0;
    u32 resultType = 0;
    u32 flags = 0;
    std::string name; // UTF-8
    std::vector<FormEventParameter> parameters;
};

struct FormUnitPayload {
    u32 id = 0;
    std::string name; // UTF-8
    bytes payload;
};

struct FormSource {
    u32 id = 0;
    u32 pointerToken = 0;
    edk::form::FormRecordHeader record{};
    std::string name; // UTF-8
    std::vector<FormUnitPayload> units;
};

[[nodiscard]] inline std::optional<std::pair<std::string, std::string>> SplitEventHandlerName(
    std::string_view name) {
    if (name.size() < 4 || name.front() != '_')
        return std::nullopt;
    const std::size_t sep = name.rfind('_');
    if (sep == std::string_view::npos || sep < 2)
        return std::nullopt;
    const std::string_view unit = name.substr(1, sep - 1);
    const std::string_view event = name.substr(sep + 1);
    if (unit.empty() || event.empty())
        return std::nullopt;
    return std::make_pair(std::string(unit), std::string(event));
}

namespace detail {

inline u32 GetU32(const bytes& b, std::size_t at) {
    if (at > b.size() || b.size() - at < 4)
        throw "Truncated form field";
    u32 n = 0;
    std::memcpy(&n, b.data() + at, 4);
    return n;
}

inline void SetU32(bytes& b, std::size_t at, u32 n) {
    if (at > b.size() || b.size() - at < 4)
        throw "Truncated form field";
    std::memcpy(b.mutable_data() + at, &n, 4);
}

inline void AppendU32(bytes& b, u32 n) {
    u8 raw[4] = {
        static_cast<u8>(n & 0xFFu),
        static_cast<u8>((n >> 8) & 0xFFu),
        static_cast<u8>((n >> 16) & 0xFFu),
        static_cast<u8>((n >> 24) & 0xFFu),
    };
    b.append(raw, 4);
}

inline u32 MapHandler(u32 value, const std::vector<u32>& ids, const std::vector<u32>& offsets) {
    if (value != 0) {
        for (std::size_t i = 0; i < ids.size(); ++i)
            if (ids[i] == value)
                return offsets[i];
    }
    return 0xFFFFFFFFu;
}

} // namespace detail

// 将窗口组件与菜单的事件槽重新绑定到源码子程序 ID（对应原版 e.exe 4E6670 -> 4E4A20）。
inline bool BindFormEvents(std::vector<FormSource>& forms,
                           std::vector<FormHandlerDesc>& handlers,
                           const std::vector<FormTypeEvents>& types,
                           const std::vector<FormEventDesc>& builtinEvents) {
    try {
        for (auto& f : forms) {
            if (f.name.empty())
                continue;
            // 先清空该窗口下全部组件与菜单项原有的事件绑定。
            for (auto& v : f.units) {
                if (edk::ids::IsMenuItemId(v.id)) {
                    edk::form::MenuRecordSpans ms{};
                    if (!edk::form::ParseMenuRecordSpans(v.payload.data(), v.payload.size(), ms))
                        return false;
                    detail::SetU32(v.payload, ms.tailOffset + edk::form::kMenuTailHandlerOffset, 0);
                } else {
                    edk::form::UnitRecordSpans us{};
                    if (!edk::form::ParseUnitRecordSpans(v.payload.data(), v.payload.size(), us))
                        return false;
                    const std::size_t countAt = us.afterTagOffset + edk::form::kUnitAfterTagEventCountOffset;
                    const std::size_t eventsAt = us.afterTagOffset + edk::form::kUnitAfterTagEventsOffset;
                    v.payload.replace(eventsAt, static_cast<std::size_t>(us.eventCount) * 8u, nullptr, 0);
                    detail::SetU32(v.payload, countAt, 0);
                }
            }

            for (auto& handler : handlers) {
                if (handler.assembly != f.record.assemblyId)
                    continue;
                bool matched = false;
                if (const auto names = SplitEventHandlerName(handler.name)) {
                    const auto& [unitName, eventName] = *names;
                    std::size_t unitIdx = f.units.size();
                    if (text::CaseInsensitiveEqualUtf8(unitName, f.name) && !f.units.empty()) {
                        unitIdx = 0;
                    } else {
                        for (std::size_t i = 0; i < f.units.size(); ++i) {
                            if (text::CaseInsensitiveEqualUtf8(unitName, f.units[i].name)) {
                                unitIdx = i;
                                break;
                            }
                        }
                    }

                    if (unitIdx < f.units.size()) {
                        FormUnitPayload& v = f.units[unitIdx];
                        const FormEventDesc* event = nullptr;
                        for (const auto& be : builtinEvents) {
                            if (text::CaseInsensitiveEqualUtf8(eventName, be.name)) {
                                event = &be;
                                break;
                            }
                        }
                        if (!event) {
                            const u32 dt = detail::GetU32(v.payload, edk::form::kDataTypeOffset);
                            for (const auto& t : types) {
                                if (t.datatype == dt) {
                                    for (const auto& ev : t.events) {
                                        if (text::CaseInsensitiveEqualUtf8(eventName, ev.name)) {
                                            event = &ev;
                                            break;
                                        }
                                    }
                                    break;
                                }
                            }
                        }
                        if (event &&
                            (event->resultType == handler.resultType || handler.resultType == 0u) &&
                            event->parameters.size() == handler.parameters.size()) {
                            matched = true;
                            for (std::size_t j = 0; j < handler.parameters.size(); ++j) {
                                if (handler.parameters[j].type != event->parameters[j].type ||
                                    (handler.parameters[j].flags & 14u) !=
                                        (event->parameters[j].flags & 14u) ||
                                    handler.parameters[j].array) {
                                    matched = false;
                                    break;
                                }
                            }
                            if (matched) {
                                if (edk::ids::IsMenuItemId(v.id)) {
                                    if (event->index == 0) {
                                        edk::form::MenuRecordSpans ms{};
                                        if (!edk::form::ParseMenuRecordSpans(v.payload.data(),
                                                                             v.payload.size(), ms))
                                            return false;
                                        detail::SetU32(v.payload,
                                                       ms.tailOffset + edk::form::kMenuTailHandlerOffset,
                                                       handler.id);
                                        handler.flags |= 4u;
                                    }
                                } else {
                                    edk::form::UnitRecordSpans us{};
                                    if (!edk::form::ParseUnitRecordSpans(v.payload.data(),
                                                                         v.payload.size(), us))
                                        return false;
                                    const std::size_t countAt =
                                        us.afterTagOffset + edk::form::kUnitAfterTagEventCountOffset;
                                    const std::size_t eventsAt =
                                        us.afterTagOffset + edk::form::kUnitAfterTagEventsOffset;
                                    bool dup = false;
                                    for (u32 j = 0; j < us.eventCount; ++j) {
                                        if (detail::GetU32(v.payload, eventsAt + j * 8u) ==
                                                static_cast<u32>(event->index) ||
                                            detail::GetU32(v.payload, eventsAt + 4u + j * 8u) ==
                                                handler.id) {
                                            dup = true;
                                            break;
                                        }
                                    }
                                    if (!dup) {
                                        bytes pair;
                                        detail::AppendU32(pair, static_cast<u32>(event->index));
                                        detail::AppendU32(pair, handler.id);
                                        const std::size_t insertPos =
                                            eventsAt + static_cast<std::size_t>(us.eventCount) * 8u;
                                        v.payload.replace(insertPos, 0, pair.data(), pair.size());
                                        detail::SetU32(v.payload, countAt, us.eventCount + 1u);
                                        handler.flags |= 4u;
                                    }
                                }
                            }
                        }
                    }
                }
                if (!matched)
                    handler.flags &= ~4u;
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

// 将可达窗口序列化为运行期 PE 窗口资源块（对应原版 e.exe 4E84C0 / 430FA0 / 42EE90）。
inline bool SerializeForms(const std::vector<FormSource>& forms,
                           const std::vector<u32>& reachable,
                           const std::vector<u32>& ids,
                           const std::vector<u32>& nativeOffsets,
                           bytes& result,
                           std::vector<std::pair<u32, u32>>* handlerSites = nullptr,
                           std::vector<u32>* handlerUnitTypes = nullptr) {
    if (ids.size() != nativeOffsets.size())
        return false;
    try {
        std::vector<FormSource> selected;
        for (const auto& f : forms) {
            bool include = false;
            for (const u32 rid : reachable) {
                if (f.id == rid) {
                    include = true;
                    break;
                }
            }
            if (include)
                selected.push_back(f);
        }

        bytes out;
        detail::AppendU32(out, static_cast<u32>(selected.size() * 8u));
        for (const auto& f : selected)
            detail::AppendU32(out, f.id);
        for (const auto& f : selected)
            detail::AppendU32(out, f.pointerToken);

        for (auto& f : selected) {
            detail::AppendU32(out, f.record.legacyUninitializedWord0);
            detail::AppendU32(out, f.record.assemblyId);
            detail::AppendU32(out, 0u); // 编译期 PE 中裁剪窗口名称
            detail::AppendU32(out, 0u); // 编译期 PE 中裁剪窗口备注

            bytes records;
            std::vector<u32> offsets;
            offsets.reserve(f.units.size());
            const u32 recordsBase =
                static_cast<u32>(out.size() + 8u + 8u * f.units.size());

            for (auto& u : f.units) {
                const bool isMenu = edk::ids::IsMenuItemId(u.id);
                if (isMenu) {
                    edk::form::MenuRecordSpans ms{};
                    if (!edk::form::ParseMenuRecordSpans(u.payload.data(), u.payload.size(), ms))
                        return false;
                    const std::size_t hOff = ms.tailOffset + edk::form::kMenuTailHandlerOffset;
                    detail::SetU32(u.payload, hOff,
                                   detail::MapHandler(detail::GetU32(u.payload, hOff), ids, nativeOffsets));
                    // 裁剪菜单名称与备注（将 [nameOffset..bodyOffset) 替换为 "\0\0"）。
                    const u8 emptyText[2] = {0, 0};
                    u.payload.replace(ms.nameOffset, ms.bodyOffset - ms.nameOffset, emptyText, 2);
                    if (handlerSites) {
                        edk::form::MenuRecordSpans after{};
                        if (!edk::form::ParseMenuRecordSpans(u.payload.data(), u.payload.size(), after))
                            return false;
                        const std::size_t fOff = after.tailOffset + edk::form::kMenuTailHandlerOffset;
                        const u32 val = detail::GetU32(u.payload, fOff);
                        if (val != 0xFFFFFFFFu) {
                            handlerSites->emplace_back(
                                recordsBase + static_cast<u32>(records.size()) + 4u +
                                    static_cast<u32>(fOff),
                                val);
                            if (handlerUnitTypes)
                                handlerUnitTypes->push_back(0u);
                        }
                    }
                } else {
                    edk::form::UnitRecordSpans us{};
                    if (!edk::form::ParseUnitRecordSpans(u.payload.data(), u.payload.size(), us))
                        return false;
                    // 写盘前清零持久化的运行期窗口槽（runtimeWindowSlot）。
                    detail::SetU32(u.payload, us.bodyOffset + edk::form::kUnitBodyWindowSlotOffset, 0);
                    const std::size_t eventsAt = us.afterTagOffset + edk::form::kUnitAfterTagEventsOffset;
                    for (u32 e = 0; e < us.eventCount; ++e) {
                        const std::size_t hOff = eventsAt + 4u + static_cast<std::size_t>(e) * 8u;
                        detail::SetU32(u.payload, hOff,
                                       detail::MapHandler(detail::GetU32(u.payload, hOff),
                                                          ids, nativeOffsets));
                    }
                    // 裁剪组件备注（保留组件名称；将 [remarkOffset..bodyOffset) 替换为 "\0"）。
                    const u8 emptyText[1] = {0};
                    u.payload.replace(us.remarkOffset, us.bodyOffset - us.remarkOffset, emptyText, 1);
                    if (handlerSites) {
                        edk::form::UnitRecordSpans after{};
                        if (!edk::form::ParseUnitRecordSpans(u.payload.data(), u.payload.size(), after))
                            return false;
                        const u32 unitType = detail::GetU32(u.payload, edk::form::kDataTypeOffset);
                        const std::size_t afterEvents =
                            after.afterTagOffset + edk::form::kUnitAfterTagEventsOffset;
                        for (u32 e = 0; e < after.eventCount; ++e) {
                            const std::size_t fOff =
                                afterEvents + 4u + static_cast<std::size_t>(e) * 8u;
                            const u32 val = detail::GetU32(u.payload, fOff);
                            if (val != 0xFFFFFFFFu) {
                                handlerSites->emplace_back(
                                    recordsBase + static_cast<u32>(records.size()) + 4u +
                                        static_cast<u32>(fOff),
                                    val);
                                if (handlerUnitTypes)
                                    handlerUnitTypes->push_back(unitType);
                            }
                        }
                    }
                }

                offsets.push_back(static_cast<u32>(records.size()));
                detail::AppendU32(records, static_cast<u32>(u.payload.size()));
                records.append(u.payload);
            }

            detail::AppendU32(out, static_cast<u32>(f.units.size()));
            detail::AppendU32(out, static_cast<u32>(records.size() + f.units.size() * 8u));
            for (const auto& u : f.units)
                detail::AppendU32(out, u.id);
            for (const u32 off : offsets)
                detail::AppendU32(out, off);
            out.append(records);
        }

        result.swap(out);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace eobjparse::program
