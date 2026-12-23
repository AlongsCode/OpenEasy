#include "edk/archive.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <type_traits>

namespace {
void check(bool condition, int line) {
    if (!condition) {
        std::cerr << "archive check failed at line " << line << '\n';
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), __LINE__)

bool equal_bytes(const edk::bytes& left, const edk::bytes& right) {
    return std::equal(left.begin(), left.end(), right.begin(), right.end());
}

void legacy_fields() {
    const edk::bytes picture{0x41, 0, 0xff};
    const edk::bytes expected{0x34, 0x12, 3, 0, 0, 0, 0x41, 0, 0xff, 0, 0, 0, 0};
    edk::bytes encoded;
    edk::archive_writer(encoded) << std::uint16_t{0x1234} << picture << edk::bytes{};
    CHECK(equal_bytes(encoded, expected));
    edk::archive_reader reader(expected);
    edk::bytes first, second{1};
    std::uint16_t version{};
    reader >> version >> first >> second;
    CHECK(version == 0x1234 && equal_bytes(first, picture) && second.empty() && reader.remaining() == 0);

    edk::bytes scalars;
    edk::archive_writer(scalars) << true << std::int16_t{-2} << char16_t{0x4e2d}
                                 << 1.0f << -0.0 << std::uint64_t{0xfedcba9876543210ULL};
    const edk::bytes golden{1, 0xfe, 0xff, 0x2d, 0x4e, 0, 0, 0x80, 0x3f,
                            0, 0, 0, 0, 0, 0, 0, 0x80, 0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe};
    CHECK(equal_bytes(scalars, golden));
    bool flag{}; std::int16_t n{}; char16_t ch{}; float f{}; double d{}; std::uint64_t u{};
    edk::archive_reader(scalars) >> flag >> n >> ch >> f >> d >> u;
    CHECK(flag && n == -2 && ch == 0x4e2d && f == 1.0f);
    CHECK(std::bit_cast<std::uint64_t>(d) == 0x8000000000000000ULL && u == 0xfedcba9876543210ULL);
}

void text_and_counts() {
    auto test = [](std::size_t size, const edk::bytes& header) {
        std::string input(size, 'a');
        if (size) input[size / 2] = '\0';
        edk::bytes encoded;
        edk::archive_writer(encoded) << input;
        CHECK(encoded.size() == size + header.size());
        CHECK(std::equal(header.begin(), header.end(), encoded.begin()));
        std::string out = "old";
        edk::archive_reader reader(encoded);
        reader >> out;
        CHECK(out == input && reader.remaining() == 0);
    };
    test(0, {0});
    test(254, {0xfe});
    test(255, {0xff, 0xff, 0});
    test(65533, {0xff, 0xfd, 0xff});
    test(65534, {0xff, 0xff, 0xff, 0xfe, 0xff, 0, 0});

    edk::bytes encoded;
    edk::archive_writer writer(encoded);
    writer.write_count(65534);
    writer.write_count(65535);
    writer.write_count(0xffffffffu);
    const edk::bytes golden{0xfe, 0xff, 0xff, 0xff, 0xff, 0xff, 0, 0,
                            0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    CHECK(equal_bytes(encoded, golden));
    edk::archive_reader r(encoded);
    CHECK(r.read_count() == 65534 && r.read_count() == 65535 && r.read_count() == 0xffffffffu);
}

void aliases_and_raw_data() {
    for (auto size : {5u, 100u, 512u}) {
        edk::bytes output(size, 0xab);
        const edk::bytes original = output;
        edk::archive_writer writer(output);
        writer << output;
        CHECK(original.size() == size);
        edk::archive_reader reader(output);
        CHECK(reader.read_raw(size).back() == 0xab);
        edk::bytes copy;
        reader >> copy;
        CHECK(equal_bytes(copy, original) && reader.remaining() == 0);
        const auto old_size = output.size();
        writer.write_raw(edk::bytes_view{output.data() + 1, 3});
        CHECK(output.size() == old_size + 3 && output.back() == 0xab);
    }
}

template<class T>
void rejected(const edk::bytes& wire, const T& original) {
    edk::archive_reader reader(wire);
    T out = original;
    try { reader >> out; CHECK(false); }
    catch (const edk::archive_error&) {}
    if constexpr (std::is_same_v<T, edk::bytes>)
        CHECK(equal_bytes(out, original));
    else
        CHECK(out == original);
    CHECK(reader.remaining() == wire.size());
}

void malformed_fields() {
    rejected({}, std::uint32_t{42});
    rejected({0xff, 0xff, 0xff, 0xff}, edk::bytes{42});
    rejected({0xff, 0xff, 0xff, 0x7f}, edk::bytes{42});
    rejected({3, 0, 0, 0, 1, 2}, edk::bytes{42});
    rejected({0xff, 0xfe, 0xff}, std::string("old"));
    rejected({0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}, std::string("old"));
    rejected({3, 'a'}, std::string("old"));
    const edk::bytes incomplete{0xff, 0xff, 0};
    edk::archive_reader reader(incomplete);
    try { (void)reader.read_count(); CHECK(false); }
    catch (const edk::archive_error&) {}
    CHECK(reader.remaining() == incomplete.size());
    static_assert(!std::is_constructible_v<edk::archive_reader, edk::bytes&&>);
}
} // namespace

int main() {
    legacy_fields();
    text_and_counts();
    aliases_and_raw_data();
    malformed_fields();
}
