#include "test_common.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <type_traits>

namespace eobjparse_test {
int g_failures = 0;
}  // namespace eobjparse_test

namespace {

static_assert(std::is_copy_constructible_v<eobjparse::archive::Archive>);
static_assert(std::is_move_constructible_v<eobjparse::archive::Archive>);

// 可选语料批量回归入口：eobjparse_tests --corpus <dir-or-file>...
void VerifyCorpusPath(const std::filesystem::path& root, std::size_t& total, std::size_t& skipped,
                      std::size_t& exact, std::size_t& idempotent, std::size_t& fails) {
    using eobjparse_test::BytesEqual;
    auto testOne = [&](const std::filesystem::path& file) {
        ++total;
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto sz = in ? in.tellg() : std::streampos(-1);
        if (sz <= 0) { if (!in) ++fails; return; }
        eobjparse::bytes raw(static_cast<std::size_t>(sz));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(raw.mutable_data()), sz);
        if (eobjparse::crypto::IsProtectedSource(raw) || eobjparse::crypto::IsProtectedModule(raw)) {
            ++skipped;
            return;
        }
        auto proj = eobjparse::LoadProjectBytes(raw);
        if (!proj) { std::cerr << "[PARSE-FAIL] " << file.string() << "\n"; ++fails; return; }
        for (const auto& h : proj->program.handlers) {
            const auto refs = eobjparse::program::DecodeHandlerReferences(h.code, proj->Charset());
            if (refs.aligned &&
                (!BytesEqual(eobjparse::program::EncodeStatementOffsets(refs.statementOffsets), h.code.statementOffsets) ||
                 !BytesEqual(eobjparse::program::EncodeBlockPairs(refs.blocks), h.code.blocks) ||
                 !BytesEqual(eobjparse::program::EncodeCallReferences(refs.calls), h.code.callReferences) ||
                 !BytesEqual(eobjparse::program::EncodeVariableReferences(refs.variables), h.code.variableReferences) ||
                 !BytesEqual(eobjparse::program::EncodeConstantReferences(refs.constants), h.code.constantReferences))) {
                ++fails;
            }
        }
        const auto rebuilt = eobjparse::WriteProjectBytes(*proj);
        if (BytesEqual(rebuilt, raw)) { ++exact; ++idempotent; return; }
        auto proj2 = eobjparse::LoadProjectBytes(rebuilt);
        if (!proj2 || !BytesEqual(eobjparse::WriteProjectBytes(*proj2), rebuilt)) {
            std::cerr << "[IDEMPOTENCE-FAIL] " << file.string() << "\n";
            ++fails;
            return;
        }
        ++idempotent;
    };
    if (std::filesystem::is_regular_file(root)) { testOne(root); return; }
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec || !it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().string();
        for (char& ch : ext) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (ext == ".e" || ext == ".ec") testOne(it->path());
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--corpus") == 0) {
        std::size_t total = 0, skipped = 0, exact = 0, idem = 0, fails = 0;
        for (int i = 2; i < argc; ++i)
            VerifyCorpusPath(argv[i], total, skipped, exact, idem, fails);
        std::cout << "Corpus: total=" << total << " skipped=" << skipped
                  << " exact=" << exact << " idempotent=" << idem << " failures=" << fails << "\n";
        return fails == 0 ? 0 : 1;
    }

    eobjparse_test::TestArchiveAndFrameFormat();
    eobjparse_test::TestCryptoAndWtle();
    eobjparse_test::TestAll17SectionsRoundTrip();
    eobjparse_test::TestStatementsRefsAndJsonSubscripts();
    eobjparse_test::TestExtendedAttributesRoundTripAndPublish();
    eobjparse_test::TestEmptyPlaceholderFlagsAndFoldedBlocks();
    eobjparse_test::TestInclusiveRecordTableCompatibility();
    eobjparse_test::TestBindFormEventsReturnTypeAndValidation();
    eobjparse_test::TestMalformedAndBoundaryInputs();
    if (eobjparse_test::g_failures == 0) {
        std::cout << "eobjparse_tests: ALL PASSED\n";
        return 0;
    }
    std::cerr << "eobjparse_tests: " << eobjparse_test::g_failures << " FAILED\n";
    return 1;
}
