#include "../library.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>

#if defined(_WIN32)
#include <objbase.h>
#include <gdiplus.h>
#endif

// 命令 32「取图片高度」

namespace {

constexpr std::uint16_t readLE16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(p[0]) |
           (static_cast<std::uint16_t>(p[1]) << 8);
}

constexpr std::uint16_t readBE16(const std::uint8_t* p) noexcept {
    return (static_cast<std::uint16_t>(p[0]) << 8) |
           static_cast<std::uint16_t>(p[1]);
}

constexpr std::uint32_t readLE32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

constexpr std::uint32_t readBE32(const std::uint8_t* p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

bool setValidDims(std::uint64_t w, std::uint64_t h, std::int32_t& outW, std::int32_t& outH) noexcept {
    constexpr auto kMax = static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)());
    if (w == 0 || h == 0 || w > kMax || h > kMax) {
        return false;
    }
    outW = static_cast<std::int32_t>(w);
    outH = static_cast<std::int32_t>(h);
    return true;
}

bool parseJpegStream(std::ifstream& ifs, std::int32_t& outW, std::int32_t& outH) {
    ifs.clear();
    ifs.seekg(2, std::ios::beg);
    if (!ifs.good()) {
        return false;
    }

    while (ifs.good()) {
        int b = ifs.get();
        while (b != std::char_traits<char>::eof() && b != 0xFF) {
            b = ifs.get();
        }
        if (b == std::char_traits<char>::eof()) {
            return false;
        }
        while (b == 0xFF) {
            b = ifs.get();
        }
        if (b == std::char_traits<char>::eof()) {
            return false;
        }

        const auto marker = static_cast<std::uint8_t>(b);
        if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) {
            continue;
        }
        if (marker == 0xD9 || marker == 0xDA) {
            return false;
        }

        std::array<std::uint8_t, 2> lenBuf{};
        if (!ifs.read(reinterpret_cast<char*>(lenBuf.data()), 2)) {
            return false;
        }
        const std::uint16_t segLen = readBE16(lenBuf.data());
        if (segLen < 2) {
            return false;
        }

        const bool isSof =
            (marker >= 0xC0 && marker <= 0xC3) ||
            (marker >= 0xC5 && marker <= 0xC7) ||
            (marker >= 0xC9 && marker <= 0xCB) ||
            (marker >= 0xCD && marker <= 0xCF);
        if (isSof) {
            if (segLen < 7) {
                return false;
            }
            std::array<std::uint8_t, 5> sof{};
            if (!ifs.read(reinterpret_cast<char*>(sof.data()), 5)) {
                return false;
            }
            const std::uint16_t h = readBE16(sof.data() + 1);
            const std::uint16_t w = readBE16(sof.data() + 3);
            return setValidDims(w, h, outW, outH);
        }

        ifs.seekg(static_cast<std::streamoff>(segLen - 2), std::ios::cur);
    }
    return false;
}

bool parseTiffStream(std::ifstream& ifs, bool littleEndian, std::uint32_t ifdOffset,
                     std::int32_t& outW, std::int32_t& outH) {
    ifs.clear();
    ifs.seekg(static_cast<std::streamoff>(ifdOffset), std::ios::beg);
    if (!ifs.good()) {
        return false;
    }

    std::array<std::uint8_t, 2> cntBuf{};
    if (!ifs.read(reinterpret_cast<char*>(cntBuf.data()), 2)) {
        return false;
    }
    const std::uint16_t numEntries = littleEndian ? readLE16(cntBuf.data()) : readBE16(cntBuf.data());
    const std::uint16_t capped = numEntries > 4096 ? 4096 : numEntries;

    std::uint64_t width = 0;
    std::uint64_t height = 0;
    for (std::uint16_t i = 0; i < capped; ++i) {
        std::array<std::uint8_t, 12> entry{};
        if (!ifs.read(reinterpret_cast<char*>(entry.data()), 12)) {
            break;
        }
        const std::uint16_t tag = littleEndian ? readLE16(entry.data()) : readBE16(entry.data());
        const std::uint16_t type = littleEndian ? readLE16(entry.data() + 2) : readBE16(entry.data() + 2);
        if (tag != 256 && tag != 257) {
            continue;
        }

        std::uint64_t val = 0;
        if (type == 1) { // BYTE
            val = entry[8];
        } else if (type == 3) { // SHORT
            val = littleEndian ? readLE16(entry.data() + 8) : readBE16(entry.data() + 8);
        } else if (type == 4) { // LONG
            val = littleEndian ? readLE32(entry.data() + 8) : readBE32(entry.data() + 8);
        } else {
            continue;
        }

        if (tag == 256) {
            width = val;
        } else if (tag == 257) {
            height = val;
        }
        if (width > 0 && height > 0) {
            return setValidDims(width, height, outW, outH);
        }
    }
    return false;
}

bool parseImageDimensionsFromFile(const std::filesystem::path& path, std::int32_t& outW, std::int32_t& outH) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }

    std::array<std::uint8_t, 64> hdr{};
    ifs.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    const auto n = static_cast<std::size_t>(ifs.gcount());
    if (n < 10) {
        return false;
    }

    // 1. PNG
    static constexpr std::uint8_t kPngSig[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
    if (n >= 24 && std::memcmp(hdr.data(), kPngSig, 8) == 0 &&
        std::memcmp(hdr.data() + 12, "IHDR", 4) == 0) {
        return setValidDims(readBE32(hdr.data() + 16), readBE32(hdr.data() + 20), outW, outH);
    }

    // 2. GIF (GIF87a / GIF89a)
    if (std::memcmp(hdr.data(), "GIF87a", 6) == 0 || std::memcmp(hdr.data(), "GIF89a", 6) == 0) {
        return setValidDims(readLE16(hdr.data() + 6), readLE16(hdr.data() + 8), outW, outH);
    }

    // 3. BMP (BITMAPCOREHEADER & BITMAPINFOHEADER+)
    if (n >= 26 && hdr[0] == 'B' && hdr[1] == 'M') {
        const std::uint32_t dibSize = readLE32(hdr.data() + 14);
        if (dibSize == 12) {
            return setValidDims(readLE16(hdr.data() + 18), readLE16(hdr.data() + 20), outW, outH);
        }
        if (dibSize >= 40) {
            const auto sw = static_cast<std::int64_t>(static_cast<std::int32_t>(readLE32(hdr.data() + 18)));
            const auto sh = static_cast<std::int64_t>(static_cast<std::int32_t>(readLE32(hdr.data() + 22)));
            const auto aw = static_cast<std::uint64_t>(sw < 0 ? -sw : sw);
            const auto ah = static_cast<std::uint64_t>(sh < 0 ? -sh : sh);
            return setValidDims(aw, ah, outW, outH);
        }
    }

    // 4. WebP (VP8 / VP8L / VP8X)
    if (n >= 30 && std::memcmp(hdr.data(), "RIFF", 4) == 0 &&
        std::memcmp(hdr.data() + 8, "WEBP", 4) == 0) {
        if (std::memcmp(hdr.data() + 12, "VP8 ", 4) == 0 &&
            hdr[23] == 0x9D && hdr[24] == 0x01 && hdr[25] == 0x2A) {
            const std::uint32_t w = readLE16(hdr.data() + 26) & 0x3FFFu;
            const std::uint32_t h = readLE16(hdr.data() + 28) & 0x3FFFu;
            return setValidDims(w, h, outW, outH);
        }
        if (std::memcmp(hdr.data() + 12, "VP8L", 4) == 0 && hdr[20] == 0x2F) {
            const std::uint32_t bits = readLE32(hdr.data() + 21);
            const std::uint32_t w = (bits & 0x3FFFu) + 1u;
            const std::uint32_t h = ((bits >> 14) & 0x3FFFu) + 1u;
            return setValidDims(w, h, outW, outH);
        }
        if (std::memcmp(hdr.data() + 12, "VP8X", 4) == 0) {
            const std::uint32_t w = (static_cast<std::uint32_t>(hdr[24]) |
                                     (static_cast<std::uint32_t>(hdr[25]) << 8) |
                                     (static_cast<std::uint32_t>(hdr[26]) << 16)) + 1u;
            const std::uint32_t h = (static_cast<std::uint32_t>(hdr[27]) |
                                     (static_cast<std::uint32_t>(hdr[28]) << 8) |
                                     (static_cast<std::uint32_t>(hdr[29]) << 16)) + 1u;
            return setValidDims(w, h, outW, outH);
        }
    }

    // 5. JPEG
    if (hdr[0] == 0xFF && hdr[1] == 0xD8) {
        return parseJpegStream(ifs, outW, outH);
    }

    // 6. TIFF (II*\0 or MM\0*)
    if (hdr[0] == 'I' && hdr[1] == 'I' && hdr[2] == 0x2A && hdr[3] == 0x00) {
        return parseTiffStream(ifs, true, readLE32(hdr.data() + 4), outW, outH);
    }
    if (hdr[0] == 'M' && hdr[1] == 'M' && hdr[2] == 0x00 && hdr[3] == 0x2A) {
        return parseTiffStream(ifs, false, readBE32(hdr.data() + 4), outW, outH);
    }

    // 7. ICO / CUR
    if (n >= 22 && readLE16(hdr.data()) == 0) {
        const std::uint16_t icoType = readLE16(hdr.data() + 2);
        const std::uint16_t count = readLE16(hdr.data() + 4);
        if ((icoType == 1 || icoType == 2) && count >= 1) {
            std::uint32_t w = hdr[6] == 0 ? 256u : hdr[6];
            std::uint32_t h = hdr[7] == 0 ? 256u : hdr[7];
            if (hdr[6] == 0 && hdr[7] == 0) {
                const std::uint32_t imgOffset = readLE32(hdr.data() + 18);
                ifs.clear();
                ifs.seekg(static_cast<std::streamoff>(imgOffset), std::ios::beg);
                std::array<std::uint8_t, 24> pngHdr{};
                if (ifs.read(reinterpret_cast<char*>(pngHdr.data()), 24) &&
                    std::memcmp(pngHdr.data(), kPngSig, 8) == 0 &&
                    std::memcmp(pngHdr.data() + 12, "IHDR", 4) == 0) {
                    w = readBE32(pngHdr.data() + 16);
                    h = readBE32(pngHdr.data() + 20);
                }
            }
            return setValidDims(w, h, outW, outH);
        }
    }

    return false;
}

#if defined(_WIN32)
bool queryImageDimensionsGdiPlus(const std::wstring& widePath, std::int32_t& outW, std::int32_t& outH) {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        return false;
    }

    bool ok = false;
    {
        Gdiplus::Image img(widePath.c_str());
        if (img.GetLastStatus() == Gdiplus::Ok) {
            ok = setValidDims(img.GetWidth(), img.GetHeight(), outW, outH);
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return ok;
}
#endif

std::int32_t fnGetImageHeight(std::string_view 图片文件名) {
    if (图片文件名.empty()) {
        return 0;
    }

    std::filesystem::path filePath;
    try {
        filePath = edk::os::to_path(图片文件名);
    } catch (...) {
        return 0;
    }

    std::int32_t width = 0;
    std::int32_t height = 0;
    if (parseImageDimensionsFromFile(filePath, width, height)) {
        return height;
    }

#if defined(_WIN32)
    std::error_code ec;
    if (std::filesystem::is_regular_file(filePath, ec) &&
        queryImageDimensionsGdiPlus(filePath.wstring(), width, height)) {
        return height;
    }
#endif

    return 0;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 32, eapi_fnGetImageHeight, fnGetImageHeight,
    (edk::command_desc{"取图片高度", "GetImageHeight",
        "取得指定图片的高度。成功返回图片高度；失败返回0。", 1,
        edk::cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android)}),
    edk::arg("图片文件名", "支持以下几种图片格式：BMP、JPG、GIF、ICO。"))
