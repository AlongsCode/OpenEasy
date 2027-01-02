#pragma once

#include "eobjparse/eobjparse.hpp"

#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

namespace eobjparse_test {

extern int g_failures;

inline bool BytesEqual(const eobjparse::bytes& a, const eobjparse::bytes& b) noexcept {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

inline std::string ToHex(std::span<const eobjparse::u8> data) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (auto b : data) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 15]);
    }
    return out;
}

inline std::span<const eobjparse::u8> AsBytes(std::string_view sv) {
    return {reinterpret_cast<const eobjparse::u8*>(sv.data()), sv.size()};
}

inline eobjparse::bytes MakeCallStmt(eobjparse::u8 tag, eobjparse::u32 cmd, eobjparse::u16 lib,
                                     eobjparse::u16 flags, std::string_view firstText,
                                     std::string_view secondText, const eobjparse::bytes& target,
                                     const eobjparse::bytes& args) {
    using namespace eobjparse;
    using namespace eobjparse::program;
    ByteWriter w;
    w.U8(tag);
    w.U32(cmd);
    w.U16(lib);
    w.U16(flags);
    w.U32(static_cast<u32>(firstText.size()));
    if (!firstText.empty()) w.Raw(firstText.data(), firstText.size());
    w.U32(static_cast<u32>(secondText.size()));
    if (!secondText.empty()) w.Raw(secondText.data(), secondText.size());
    w.Raw(target);
    w.Raw(args);
    w.U8(TokenByte(Token::ArgumentsEnd));
    return std::move(w.buffer);
}

void TestArchiveAndFrameFormat();
void TestCryptoAndWtle();
void TestAll17SectionsRoundTrip();
void TestStatementsRefsAndJsonSubscripts();
void TestExtendedAttributesRoundTripAndPublish();
void TestEmptyPlaceholderFlagsAndFoldedBlocks();
void TestInclusiveRecordTableCompatibility();
void TestBindFormEventsReturnTypeAndValidation();
void TestMalformedAndBoundaryInputs();

}  // namespace eobjparse_test

#define CHECK(expr)                                                                         \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " << #expr        \
                      << "\n";                                                              \
            ++::eobjparse_test::g_failures;                                                 \
        }                                                                                   \
    } while (false)
