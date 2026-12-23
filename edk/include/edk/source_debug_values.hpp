#pragma once

#include "source_debug_wire.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace easyc::source_debug::values {
using namespace wire;

// Addresses stay local to the adapter for the stopped process. The IDE addresses
// rows by their position in one immutable revision, never by a target pointer.
struct Slot {
    uint64_t address;
    uint32_t id, type, group, width, flags;
};
struct Row {
    Variable value;
    std::string text;
};
struct Request {
    uint32_t op = 0, node = 0;
    std::string bytes;
};
constexpr uint32_t MaxDepth = 64, Fanout = 100;

// One walker for the Win32 process reader and the Android safe point.
// Memory supplies pointer_width, read, write, read_text and replace_text.
class Tree {
    using Path = std::vector<uint32_t>;
    struct Target {
        Path path;
        uint64_t address;
    };
    std::map<uint32_t, std::vector<DebugField>> fields;
    std::set<Path> opened;
    std::vector<Target> targets;
    size_t text_left = 0;
    bool overflow = false;

    struct ArraySlice {
        uint64_t data = 0;
        uint32_t bounds[MaxDepth]{};
        uint32_t rank = 0;
    };

    template<class Memory>
    static bool array_at(Memory& mem, uint64_t ptr, uint32_t stride, ArraySlice& arr) {
        if (!stride || stride > 16 || !mem.read(ptr, &arr.rank, 4) ||
            !arr.rank || arr.rank > MaxDepth ||
            !mem.read(ptr + 4, arr.bounds, arr.rank * 4)) return false;
        uint64_t bytes = stride;
        for (uint32_t i = 0; i < arr.rank; ++i) {
            if (arr.bounds[i] > INT32_MAX) return false;
            bytes *= arr.bounds[i];
            if (bytes > INT32_MAX) return false;
        }
        arr.data = ptr + 4 + arr.rank * 4;
        return arr.data >= ptr && arr.data + bytes >= arr.data;
    }

    template<class Memory>
    void visit(Memory& mem, Slot slot, uint32_t parent, Path& path,
               const ArraySlice* slice = nullptr, uint32_t dim = 0,
               uint32_t first = 0, uint32_t end = 0) {
        if (overflow || rows.size() >= MaxVariables) { overflow = true; return; }
        const auto flags = slot.flags;
        const auto type = slot.type;
        const bool range = (flags & Range) != 0;
        path.push_back(range ? slot.id | 0x80000000u : slot.id);
        Variable v{slot.id, type, slot.group, slot.width, flags, 0, 0, 0, parent};
        std::string text;
        uint64_t ptr = 0;
        ArraySlice local;
        bool ok = slot.address != 0;
        if (ok && !slice && ((flags & (Array | Text | Binary)) ||
                             ((flags & Complex) && fields.count(type))))
            ok = mem.read(slot.address, &ptr, Memory::pointer_width);

        if (ok && (flags & Array)) {
            if (!slice && ptr) {
                ok = array_at(mem, ptr, slot.width, local);
                if (ok) slice = &local;
            }
            if (slice) {
                if (!range) end = slice->bounds[dim];
                v.lo = range ? first + 1 : end;
                v.hi = range ? end : slice->rank - dim;
                if (first < end) v.flags |= Expandable;
            }
        } else if (ok && (flags & Complex)) {
            auto it = fields.find(type);
            if (ptr && it != fields.end()) {
                v.lo = static_cast<uint32_t>(it->second.size());
                v.flags |= Expandable;
            } else if (ptr) {
                v.hi = 1; // Non-null opaque object. Do not publish its address.
            }
        } else if (ok && (flags & Text)) {
            bool truncated = false;
            if (ptr) ok = mem.read_text(ptr, text, std::min<size_t>(MaxText, text_left), truncated);
            if (truncated) v.flags |= Truncated | ReadOnly;
            if (!ok || text.size() > text_left) { text.clear(); ok = false; }
            v.size = static_cast<uint32_t>(text.size());
            text_left -= text.size();
        } else if (ok && (flags & Binary)) {
            int32_t header[2]{};
            if (ptr) ok = mem.read(ptr, header, sizeof(header)) && header[0] == 1 && header[1] >= 0;
            if (ok) {
                v.lo = static_cast<uint32_t>(header[1]);
                text.resize(std::min<size_t>({v.lo, 12u, text_left}));
                if (!text.empty() && !mem.read(ptr + 8, text.data(), text.size())) text.clear();
                v.size = static_cast<uint32_t>(text.size());
                text_left -= text.size();
            }
            v.flags |= ReadOnly;
        } else if (ok) {
            uint64_t raw = 0;
            ok = (v.width == 1 || v.width == 2 || v.width == 4 || v.width == 8) &&
                 mem.read(slot.address, &raw, v.width);
            if (ok) {
                v.lo = static_cast<uint32_t>(raw);
                v.hi = static_cast<uint32_t>(raw >> 32);
            }
        }
        if (ok) v.flags |= Readable;
        if (path.size() >= MaxDepth) v.flags &= ~Expandable;
        if ((v.flags & Expandable) && opened.count(path)) v.flags |= Expanded;
        targets.push_back({path, slot.address});
        rows.push_back({v, std::move(text)});
        auto node = static_cast<uint32_t>(rows.size());
        if ((v.flags & Expanded) && slice) {
            uint64_t stride = slot.width;
            for (auto d = dim + 1; d < slice->rank; ++d) stride *= slice->bounds[d];
            uint32_t chunk = 1;
            while ((end - first - 1) / chunk >= Fanout) chunk *= Fanout;
            for (uint32_t i = first; i < end && !overflow; i += chunk) {
                Slot item = slot;
                item.id = i + 1;
                item.flags = (flags | Element) & ~Range;
                if (chunk > 1) {
                    item.flags |= Range;
                    visit(mem, item, node, path, slice, dim, i, std::min(i + chunk, end));
                } else {
                    item.address = (dim ? slot.address : slice->data) + stride * i;
                    if (dim + 1 < slice->rank)
                        visit(mem, item, node, path, slice, dim + 1);
                    else {
                        item.flags &= ~Array;
                        visit(mem, item, node, path);
                    }
                }
            }
        } else if (v.flags & Expanded) {
            for (const auto& field : fields.at(type)) {
                if (overflow) break;
                visit(mem, {ptr + field.offset, field.id, field.type, slot.group, field.width,
                            field.flags | (flags & ReadOnly)}, node, path);
            }
        }
        path.pop_back();
    }

public:
    std::vector<Row> rows;

    void release() {
        targets.clear();
        rows.clear();
    }

    void layout(const DebugField* table, size_t count) {
        fields.clear();
        for (size_t i = 0; i < count; ++i) fields[table[i].owner].push_back(table[i]);
    }

    template<class Memory>
    void capture(Memory& mem, const std::vector<Slot>& slots) {
        // Reserve space for every fixed header even when the first text is huge.
        text_left = MaxSnapshot - sizeof(Stop) - MaxThreads * sizeof(Thread)
                    - MaxFrames * sizeof(Frame) - MaxVariables * sizeof(Variable);
        release();
        overflow = false;
        Path path;
        for (const auto& slot : slots) {
            if (overflow) break;
            visit(mem, slot, 0, path);
        }
        if (overflow && !opened.empty()) {
            opened.clear();
            capture(mem, slots);
            overflow = true;
        }
    }

    template<class Memory>
    bool apply(Memory& mem, const std::vector<Slot>& slots, const Request& req) {
        if (!req.node || req.node > targets.size()) return false;
        const size_t i = req.node - 1;
        const auto target = targets[i];
        const auto v = rows[i].value;
        if (req.op == Expand || req.op == Collapse) {
            if (!(v.flags & Expandable)) return false;
            if (req.op == Expand) {
                if (opened.size() >= MaxVariables) return false;
                opened.insert(target.path);
            } else {
                opened.erase(target.path);
            }
        } else if (req.op == Assign) {
            if (!(v.flags & Readable) || (v.flags & (ReadOnly | Array | Complex | Binary))) return false;
            // Resolve again before writing. A changed array, referent or path
            // invalidates the operation instead of redirecting it to another slot.
            capture(mem, slots);
            if (i >= targets.size() || target.address != targets[i].address || target.path != targets[i].path ||
                rows[i].value.flags != v.flags || rows[i].value.type != v.type) return false;
            if (v.flags & Text) {
                if (req.bytes.size() > MaxText || req.bytes.find('\0') != std::string::npos ||
                    !mem.replace_text(target.address, req.bytes)) return false;
            } else if (req.bytes.size() != v.width ||
                       !mem.write(target.address, req.bytes.data(), v.width)) return false;
        } else return false;
        capture(mem, slots);
        return !overflow;
    }
};
} // namespace easyc::source_debug::values
