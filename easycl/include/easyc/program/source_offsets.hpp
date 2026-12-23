#pragma once
#include "easyc/types.hpp"
#include <map>
#include <optional>
#include <vector>

namespace easyc::program {

// Each rewrite records just the boundaries where the byte displacement changes.
// A run maps its output start to the previous pass's input start. A synthetic
// prefix before the first run has no source line. Never alter the encoded offsets
// themselves: statement decoding and saved references need the new positions.
struct SourceOffsets {
    using Runs = std::map<u32, u32>;
    std::vector<Runs> passes;

    [[nodiscard]] std::optional<u32> original(u32 offset) const {
        for (auto pass = passes.rbegin(); pass != passes.rend(); ++pass) {
            auto run = pass->upper_bound(offset);
            if (run == pass->begin()) return std::nullopt;
            --run;
            offset = run->second + (offset - run->first);
        }
        return offset;
    }
};

// Only handlers that exist in the user's project have a debugger location.
struct SourceIndex {
    std::map<u32, SourceOffsets> handlers;
    SourceOffsets* find(u32 handler) {
        auto it = handlers.find(handler);
        return it == handlers.end() ? nullptr : &it->second;
    }
    const SourceOffsets* find(u32 handler) const {
        auto it = handlers.find(handler);
        return it == handlers.end() ? nullptr : &it->second;
    }
};

} // namespace easyc::program
