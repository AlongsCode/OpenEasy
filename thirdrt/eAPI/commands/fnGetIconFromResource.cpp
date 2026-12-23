#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

#if defined(_WIN32)
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <shellapi.h>
#include <string>
#include <vector>
#endif

// 命令 33「提取资源文件图标」

namespace {

#if defined(_WIN32)

#pragma pack(push, 2)
struct GrpIconDirEntry {
    BYTE  bWidth;
    BYTE  bHeight;
    BYTE  bColorCount;
    BYTE  bReserved;
    WORD  wPlanes;
    WORD  wBitCount;
    DWORD dwBytesInRes;
    WORD  nID;
};

struct GrpIconDir {
    WORD idReserved;
    WORD idType;
    WORD idCount;
};

struct FileIconDirEntry {
    BYTE  bWidth;
    BYTE  bHeight;
    BYTE  bColorCount;
    BYTE  bReserved;
    WORD  wPlanes;
    WORD  wBitCount;
    DWORD dwBytesInRes;
    DWORD dwImageOffset;
};

struct FileIconDir {
    WORD idReserved;
    WORD idType;
    WORD idCount;
};
#pragma pack(pop)

struct ResNameEntry {
    bool isInt = false;
    WORD intId = 0;
    std::wstring strId;

    LPCWSTR asLpcwstr() const noexcept {
        return isInt ? MAKEINTRESOURCEW(intId) : strId.c_str();
    }
};

std::wstring lowerExt(const std::filesystem::path& p) {
    std::wstring ext = p.extension().wstring();
    for (wchar_t& ch : ext) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return ext;
}

BOOL CALLBACK enumIconGroupProc(HMODULE, LPCWSTR, LPWSTR lpName, LONG_PTR lParam) {
    auto* list = reinterpret_cast<std::vector<ResNameEntry>*>(lParam);
    ResNameEntry entry{};
    if (IS_INTRESOURCE(lpName)) {
        entry.isInt = true;
        entry.intId = static_cast<WORD>(reinterpret_cast<std::uintptr_t>(lpName));
    } else {
        entry.isInt = false;
        entry.strId = lpName;
    }
    list->push_back(std::move(entry));
    return TRUE;
}

bool writeIconGroupFromModuleToIco(HMODULE hMod, const ResNameEntry& group, const std::filesystem::path& savePath) {
    // Use explicit wide resource type IDs (RT_ICON=3, RT_GROUP_ICON=14) so W-APIs work even without -DUNICODE.
    constexpr WORD kRtIconId = 3;
    constexpr WORD kRtGroupIconId = 14;
    HRSRC hRes = ::FindResourceW(hMod, group.asLpcwstr(), MAKEINTRESOURCEW(kRtGroupIconId));
    if (!hRes) {
        return false;
    }
    const DWORD grpSize = ::SizeofResource(hMod, hRes);
    if (grpSize < sizeof(GrpIconDir)) {
        return false;
    }
    HGLOBAL hMem = ::LoadResource(hMod, hRes);
    if (!hMem) {
        return false;
    }
    const auto* rawGrp = static_cast<const std::uint8_t*>(::LockResource(hMem));
    if (!rawGrp) {
        return false;
    }

    GrpIconDir dir{};
    std::memcpy(&dir, rawGrp, sizeof(dir));
    if (dir.idCount == 0) {
        return false;
    }
    const std::size_t maxEntries = (grpSize - sizeof(GrpIconDir)) / sizeof(GrpIconDirEntry);
    const std::size_t entryCount = (std::min)(static_cast<std::size_t>(dir.idCount), maxEntries);
    if (entryCount == 0) {
        return false;
    }

    struct BlobEntry {
        GrpIconDirEntry meta{};
        const std::uint8_t* data = nullptr;
        DWORD size = 0;
    };

    std::vector<BlobEntry> blobs;
    blobs.reserve(entryCount);
    for (std::size_t i = 0; i < entryCount; ++i) {
        GrpIconDirEntry ge{};
        std::memcpy(&ge, rawGrp + sizeof(GrpIconDir) + i * sizeof(GrpIconDirEntry), sizeof(ge));

        HRSRC hIconRes = ::FindResourceW(hMod, MAKEINTRESOURCEW(ge.nID), MAKEINTRESOURCEW(kRtIconId));
        if (!hIconRes) {
            continue;
        }
        const DWORD iconSize = ::SizeofResource(hMod, hIconRes);
        HGLOBAL hIconMem = ::LoadResource(hMod, hIconRes);
        if (!hIconMem || iconSize == 0) {
            continue;
        }
        const auto* iconData = static_cast<const std::uint8_t*>(::LockResource(hIconMem));
        if (!iconData) {
            continue;
        }
        blobs.push_back(BlobEntry{ ge, iconData, iconSize });
    }
    if (blobs.empty()) {
        return false;
    }

    std::ofstream ofs(savePath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }

    FileIconDir outDir{};
    outDir.idReserved = 0;
    outDir.idType = 1;
    outDir.idCount = static_cast<WORD>(blobs.size());
    ofs.write(reinterpret_cast<const char*>(&outDir), sizeof(outDir));

    DWORD offset = static_cast<DWORD>(sizeof(FileIconDir) + blobs.size() * sizeof(FileIconDirEntry));
    for (const auto& b : blobs) {
        FileIconDirEntry fe{};
        fe.bWidth = b.meta.bWidth;
        fe.bHeight = b.meta.bHeight;
        fe.bColorCount = b.meta.bColorCount;
        fe.bReserved = 0;
        fe.wPlanes = b.meta.wPlanes;
        fe.wBitCount = b.meta.wBitCount;
        fe.dwBytesInRes = b.size;
        fe.dwImageOffset = offset;
        ofs.write(reinterpret_cast<const char*>(&fe), sizeof(fe));
        offset += b.size;
    }
    for (const auto& b : blobs) {
        ofs.write(reinterpret_cast<const char*>(b.data), static_cast<std::streamsize>(b.size));
    }
    return ofs.good();
}

bool renderIconToDib24(HICON hIcon, BITMAPINFOHEADER& outBih, std::vector<std::uint8_t>& outPixels) {
    if (!hIcon) {
        return false;
    }

    int width = 32;
    int height = 32;
    ICONINFO ii{};
    if (::GetIconInfo(hIcon, &ii)) {
        BITMAP bm{};
        if (ii.hbmColor && ::GetObjectW(ii.hbmColor, sizeof(bm), &bm) > 0) {
            width = bm.bmWidth;
            height = bm.bmHeight;
        } else if (ii.hbmMask && ::GetObjectW(ii.hbmMask, sizeof(bm), &bm) > 0) {
            width = bm.bmWidth;
            height = bm.bmHeight / 2;
        }
        if (ii.hbmColor) {
            ::DeleteObject(ii.hbmColor);
        }
        if (ii.hbmMask) {
            ::DeleteObject(ii.hbmMask);
        }
    }
    if (width <= 0 || height <= 0) {
        width = 32;
        height = 32;
    }

    const DWORD rowStride = static_cast<DWORD>(((width * 3 + 3) & ~3));
    const DWORD imageSize = rowStride * static_cast<DWORD>(height);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;
    bmi.bmiHeader.biSizeImage = imageSize;

    HDC screenDc = ::GetDC(nullptr);
    if (!screenDc) {
        return false;
    }
    HDC memDc = ::CreateCompatibleDC(screenDc);
    void* dibBits = nullptr;
    HBITMAP hDib = ::CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
    ::ReleaseDC(nullptr, screenDc);

    if (!memDc || !hDib || !dibBits) {
        if (hDib) {
            ::DeleteObject(hDib);
        }
        if (memDc) {
            ::DeleteDC(memDc);
        }
        return false;
    }

    HGDIOBJ oldObj = ::SelectObject(memDc, hDib);
    std::memset(dibBits, 0xFF, imageSize);
    ::DrawIconEx(memDc, 0, 0, hIcon, width, height, 0, nullptr, DI_NORMAL);
    ::GdiFlush();

    outBih = bmi.bmiHeader;
    outPixels.resize(imageSize);
    std::memcpy(outPixels.data(), dibBits, imageSize);

    ::SelectObject(memDc, oldObj);
    ::DeleteObject(hDib);
    ::DeleteDC(memDc);
    return true;
}

bool writeIconToBmpFile(HICON hIcon, const std::filesystem::path& savePath) {
    BITMAPINFOHEADER bih{};
    std::vector<std::uint8_t> pixels;
    if (!renderIconToDib24(hIcon, bih, pixels)) {
        return false;
    }

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42; // "BM"
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + static_cast<DWORD>(pixels.size());

    std::ofstream ofs(savePath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
    ofs.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
    ofs.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    return ofs.good();
}

bool writeIconToIcoFallback(HICON hIcon, const std::filesystem::path& savePath) {
    BITMAPINFOHEADER bih{};
    std::vector<std::uint8_t> pixels;
    if (!renderIconToDib24(hIcon, bih, pixels)) {
        return false;
    }

    const int width = bih.biWidth;
    const int height = bih.biHeight;
    const DWORD maskStride = static_cast<DWORD>(((width + 31) / 32) * 4);
    const DWORD maskSize = maskStride * static_cast<DWORD>(height);

    BITMAPINFOHEADER icoBih = bih;
    icoBih.biHeight = height * 2;
    icoBih.biSizeImage = static_cast<DWORD>(pixels.size()) + maskSize;

    FileIconDir dir{};
    dir.idReserved = 0;
    dir.idType = 1;
    dir.idCount = 1;

    FileIconDirEntry entry{};
    entry.bWidth = width >= 256 ? 0 : static_cast<BYTE>(width);
    entry.bHeight = height >= 256 ? 0 : static_cast<BYTE>(height);
    entry.bColorCount = 0;
    entry.bReserved = 0;
    entry.wPlanes = 1;
    entry.wBitCount = 24;
    entry.dwBytesInRes = sizeof(BITMAPINFOHEADER) + static_cast<DWORD>(pixels.size()) + maskSize;
    entry.dwImageOffset = sizeof(FileIconDir) + sizeof(FileIconDirEntry);

    std::vector<std::uint8_t> zeroMask(maskSize, 0);
    std::ofstream ofs(savePath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(&dir), sizeof(dir));
    ofs.write(reinterpret_cast<const char*>(&entry), sizeof(entry));
    ofs.write(reinterpret_cast<const char*>(&icoBih), sizeof(icoBih));
    ofs.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    ofs.write(reinterpret_cast<const char*>(zeroMask.data()), static_cast<std::streamsize>(zeroMask.size()));
    return ofs.good();
}

bool copyIconToClipboard(HICON hIcon) {
    BITMAPINFOHEADER bih{};
    std::vector<std::uint8_t> pixels;
    if (!renderIconToDib24(hIcon, bih, pixels)) {
        return false;
    }

    const SIZE_T totalSize = sizeof(BITMAPINFOHEADER) + pixels.size();
    HGLOBAL hMem = ::GlobalAlloc(GMEM_MOVEABLE, totalSize);
    if (!hMem) {
        return false;
    }
    void* dst = ::GlobalLock(hMem);
    if (!dst) {
        ::GlobalFree(hMem);
        return false;
    }
    std::memcpy(dst, &bih, sizeof(bih));
    std::memcpy(static_cast<std::uint8_t*>(dst) + sizeof(bih), pixels.data(), pixels.size());
    ::GlobalUnlock(hMem);

    if (!::OpenClipboard(nullptr)) {
        ::GlobalFree(hMem);
        return false;
    }
    if (!::EmptyClipboard() || !::SetClipboardData(CF_DIB, hMem)) {
        ::CloseClipboard();
        ::GlobalFree(hMem);
        return false;
    }
    ::CloseClipboard();
    return true;
}

HICON extractSingleHicon(const std::filesystem::path& srcPath, bool isIco, std::size_t zeroBasedIndex) {
    HICON hLarge = nullptr;
    HICON hSmall = nullptr;
    if (::ExtractIconExW(srcPath.c_str(), static_cast<int>(zeroBasedIndex), &hLarge, &hSmall, 1) > 0) {
        if (hLarge) {
            if (hSmall) {
                ::DestroyIcon(hSmall);
            }
            return hLarge;
        }
        return hSmall;
    }
    if (isIco) {
        return static_cast<HICON>(::LoadImageW(
            nullptr, srcPath.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE));
    }
    return nullptr;
}

#endif

std::int32_t fnGetIconFromResource(
    std::string_view 资源文件名,
    std::optional<std::int32_t> 提取到,
    std::optional<std::string_view> 保存文件名,
    std::optional<std::int32_t> 图标序号) {
#if defined(_WIN32)
    if (资源文件名.empty()) {
        return 0;
    }

    std::filesystem::path srcPath;
    try {
        srcPath = edk::os::to_path(资源文件名);
    } catch (...) {
        return 0;
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(srcPath, ec)) {
        return 0;
    }

    const std::wstring ext = lowerExt(srcPath);
    const bool isIco = (ext == L".ico");
    const bool isResContainer = (ext == L".exe" || ext == L".dll" || ext == L".icl");
    if (!isIco && !isResContainer) {
        return 0;
    }

    std::vector<ResNameEntry> groups;
    HMODULE hMod = nullptr;
    std::size_t totalCount = 0;

    if (isIco) {
        totalCount = 1;
    } else {
        hMod = ::LoadLibraryExW(
            srcPath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (hMod) {
            constexpr WORD kRtGroupIconId = 14;
            ::EnumResourceNamesW(
                hMod, MAKEINTRESOURCEW(kRtGroupIconId), enumIconGroupProc, reinterpret_cast<LONG_PTR>(&groups));
            totalCount = groups.size();
        }
        if (totalCount == 0) {
            const UINT extracted = ::ExtractIconExW(srcPath.c_str(), -1, nullptr, nullptr, 0);
            if (extracted != (std::numeric_limits<UINT>::max)()) {
                totalCount = extracted;
            }
        }
    }

    if (totalCount == 0) {
        if (hMod) {
            ::FreeLibrary(hMod);
        }
        return 0;
    }

    const std::int32_t rawIndex = 图标序号.value_or(1);
    const std::size_t zeroBased = (rawIndex <= 1) ? 0u : static_cast<std::size_t>(rawIndex - 1);
    if (zeroBased >= totalCount) {
        if (hMod) {
            ::FreeLibrary(hMod);
        }
        return 0;
    }

    const bool toClipboard = (提取到.value_or(0) != 0);
    const std::string_view saveUtf8 = 保存文件名.value_or(std::string_view{});
    const bool toFile = !saveUtf8.empty();

    HICON hIcon = nullptr;
    auto ensureHicon = [&]() -> HICON {
        if (!hIcon) {
            hIcon = extractSingleHicon(srcPath, isIco, zeroBased);
        }
        return hIcon;
    };

    if (toClipboard) {
        if (HICON icon = ensureHicon()) {
            copyIconToClipboard(icon);
        }
    }

    if (toFile) {
        try {
            const std::filesystem::path savePath = edk::os::to_path(saveUtf8);
            const std::wstring saveExt = lowerExt(savePath);
            if (saveExt == L".ico") {
                bool written = false;
                if (isIco) {
                    std::error_code copyEc;
                    written = std::filesystem::copy_file(
                        srcPath, savePath, std::filesystem::copy_options::overwrite_existing, copyEc);
                } else if (hMod && zeroBased < groups.size()) {
                    written = writeIconGroupFromModuleToIco(hMod, groups[zeroBased], savePath);
                }
                if (!written) {
                    if (HICON icon = ensureHicon()) {
                        writeIconToIcoFallback(icon, savePath);
                    }
                }
            } else if (saveExt == L".bmp") {
                if (HICON icon = ensureHicon()) {
                    writeIconToBmpFile(icon, savePath);
                }
            }
        } catch (...) {
        }
    }

    if (hIcon) {
        ::DestroyIcon(hIcon);
    }
    if (hMod) {
        ::FreeLibrary(hMod);
    }
    return static_cast<std::int32_t>(totalCount);

#else
    (void)资源文件名;
    (void)提取到;
    (void)保存文件名;
    (void)图标序号;
    return 0;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 33, eapi_fnGetIconFromResource, fnGetIconFromResource,
    (edk::command_desc{"提取资源文件图标", "GetIconFromResource",
        "从指定的资源文件中提取图标，并保存为ICO、BMP文件或复制到剪贴板。成功返回图标数量；失败返回0。", 1,
        edk::cmd_state_win_only()}),
    edk::arg("资源文件名", "要提取图标的资源文件名。扩展名为EXE、DLL、ICL、ICO。"),
    edk::arg("提取到", "要提取图标到何处，可以为以下常量值之一：0、#接口常量.到文件； 1、#接口常量.到剪贴板。"),
    edk::arg("保存文件名", "提取的图标要保存的文件名。扩展名为ICO、BMP。"),
    edk::arg("图标序号", "当资源文件中包含多个图标时，表示要提取图标的序号。"))
