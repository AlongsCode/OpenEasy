#include "../library.hpp"

#if defined(_WIN32)
#include <commdlg.h>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include <winspool.h>
#endif

// 命令 88「打开打印机对话框」

namespace {

constexpr std::int32_t kPrintDialogOk = 1;
constexpr std::int32_t kPrintDialogCancel = 2;

#if defined(_WIN32)

short easyPaperSizeToDmPaper(std::int32_t paperSize) noexcept {
    switch (paperSize) {
    case -1: return DMPAPER_USER;       // 256
    case 1:  return DMPAPER_A3;         // 8
    case 2:  return DMPAPER_A4;         // 9
    case 3:  return DMPAPER_A5;         // 11
    case 4:  return DMPAPER_B4;         // 12
    case 5:  return DMPAPER_B5;         // 13
    case 6:  return DMPAPER_QUARTO;     // 15
    case 7:  return DMPAPER_P16K;       // 93
    case 8:  return DMPAPER_P32K;       // 94
    case 9:  return DMPAPER_LETTER;     // 1
    case 10: return DMPAPER_LEGAL;      // 5
    case 11: return DMPAPER_EXECUTIVE;  // 7
    case 12: return DMPAPER_STATEMENT;  // 6
    case 13: return DMPAPER_TABLOID;    // 3
    case 14: return DMPAPER_NOTE;       // 18
    case 15: return DMPAPER_LEDGER;     // 4
    case 16: return DMPAPER_FOLIO;      // 14
    default: return 0;                  // 0 = default paper
    }
}

std::int32_t dmPaperToEasyPaperSize(short dmPaper) noexcept {
    switch (dmPaper) {
    case DMPAPER_USER:      return -1;
    case DMPAPER_A3:        return 1;
    case DMPAPER_A4:        return 2;
    case DMPAPER_A5:        return 3;
    case DMPAPER_B4:        return 4;
    case DMPAPER_B5:        return 5;
    case DMPAPER_QUARTO:    return 6;
    case DMPAPER_P16K:      return 7;
    case DMPAPER_P32K:      return 8;
    case DMPAPER_LETTER:    return 9;
    case DMPAPER_LEGAL:     return 10;
    case DMPAPER_EXECUTIVE: return 11;
    case DMPAPER_STATEMENT: return 12;
    case DMPAPER_TABLOID:   return 13;
    case DMPAPER_NOTE:      return 14;
    case DMPAPER_LEDGER:    return 15;
    case DMPAPER_FOLIO:     return 16;
    default:                return static_cast<std::int32_t>(dmPaper);
    }
}

std::wstring getDefaultPrinterWide() {
    DWORD needed = 0;
    ::GetDefaultPrinterW(nullptr, &needed);
    if (needed == 0) {
        return {};
    }
    std::wstring buf(needed, L'\0');
    if (!::GetDefaultPrinterW(buf.data(), &needed)) {
        return {};
    }
    buf.resize(std::wcslen(buf.c_str()));
    return buf;
}

void applyPrintInfoToDevMode(const eapi::PrintInfo* info, DEVMODEW* dm) noexcept {
    if (!info || !dm) {
        return;
    }

    if (info->Orientation == DMORIENT_LANDSCAPE || info->Orientation == DMORIENT_PORTRAIT) {
        dm->dmOrientation = static_cast<short>(info->Orientation);
        dm->dmFields |= DM_ORIENTATION;
    }

    const short dmPaper = easyPaperSizeToDmPaper(info->PaperSize);
    if (dmPaper != 0) {
        dm->dmPaperSize = dmPaper;
        dm->dmFields |= DM_PAPERSIZE;
    }

    if (info->PaperSize == -1) {
        if (info->PaperWidth > 0) {
            dm->dmPaperWidth = static_cast<short>(info->PaperWidth);
            dm->dmFields |= DM_PAPERWIDTH;
        }
        if (info->PaperLength > 0) {
            dm->dmPaperLength = static_cast<short>(info->PaperLength);
            dm->dmFields |= DM_PAPERLENGTH;
        }
    }

    if (info->Copies > 0) {
        dm->dmCopies = static_cast<short>(info->Copies);
        dm->dmFields |= DM_COPIES;
    }
}

void copyDevModeToPrintInfo(const DEVMODEW* dm, eapi::PrintInfo* info, std::int32_t fallbackCopies) noexcept {
    if (!dm || !info) {
        return;
    }
    info->Orientation = static_cast<std::int32_t>(dm->dmOrientation);
    info->PaperSize = dmPaperToEasyPaperSize(dm->dmPaperSize);
    info->PaperWidth = static_cast<std::int32_t>(dm->dmPaperWidth);
    info->PaperLength = static_cast<std::int32_t>(dm->dmPaperLength);
    info->Copies = dm->dmCopies > 0 ? static_cast<std::int32_t>(dm->dmCopies) : fallbackCopies;
}

HGLOBAL buildDevNamesForPrinter(const std::wstring& printerName) {
    if (printerName.empty()) {
        return nullptr;
    }
    static_assert(sizeof(DEVNAMES) % sizeof(wchar_t) == 0);
    constexpr wchar_t kDriver[] = L"WINSPOOL";
    const std::size_t headerChars = sizeof(DEVNAMES) / sizeof(wchar_t);
    const std::size_t driverChars = std::wcslen(kDriver) + 1u;
    const std::size_t deviceChars = printerName.size() + 1u;
    const std::size_t outputChars = 1u;
    const std::size_t totalBytes = (headerChars + driverChars + deviceChars + outputChars) * sizeof(wchar_t);

    HGLOBAL hMem = ::GlobalAlloc(GHND, totalBytes);
    if (!hMem) {
        return nullptr;
    }
    auto* dn = static_cast<DEVNAMES*>(::GlobalLock(hMem));
    if (!dn) {
        ::GlobalFree(hMem);
        return nullptr;
    }

    dn->wDriverOffset = static_cast<WORD>(headerChars);
    dn->wDeviceOffset = static_cast<WORD>(headerChars + driverChars);
    dn->wOutputOffset = static_cast<WORD>(headerChars + driverChars + deviceChars);
    dn->wDefault = 0;

    auto* chars = reinterpret_cast<wchar_t*>(dn);
    std::memcpy(chars + dn->wDriverOffset, kDriver, driverChars * sizeof(wchar_t));
    std::memcpy(chars + dn->wDeviceOffset, printerName.c_str(), deviceChars * sizeof(wchar_t));
    chars[dn->wOutputOffset] = L'\0';

    ::GlobalUnlock(hMem);
    return hMem;
}

HGLOBAL buildInitialDevMode(const std::wstring& printerName, const eapi::PrintInfo* printInfo) {
    if (printerName.empty()) {
        return nullptr;
    }
    std::wstring mutableName = printerName;
    HANDLE hPrinter = nullptr;
    if (!::OpenPrinterW(mutableName.data(), &hPrinter, nullptr) || !hPrinter) {
        return nullptr;
    }

    HGLOBAL hDevMode = nullptr;
    const LONG devModeSize = ::DocumentPropertiesW(
        nullptr, hPrinter, mutableName.data(), nullptr, nullptr, 0);
    if (devModeSize > 0) {
        hDevMode = ::GlobalAlloc(GHND, static_cast<SIZE_T>(devModeSize));
        if (hDevMode) {
            auto* dm = static_cast<DEVMODEW*>(::GlobalLock(hDevMode));
            if (dm && ::DocumentPropertiesW(
                          nullptr, hPrinter, mutableName.data(), dm, nullptr, DM_OUT_BUFFER) == IDOK) {
                applyPrintInfoToDevMode(printInfo, dm);
                ::GlobalUnlock(hDevMode);
            } else {
                if (dm) {
                    ::GlobalUnlock(hDevMode);
                }
                ::GlobalFree(hDevMode);
                hDevMode = nullptr;
            }
        }
    }

    ::ClosePrinter(hPrinter);
    return hDevMode;
}

std::int32_t openPrintSetupOrPrintDialog(
    const std::wstring& printerName, eapi::PrintInfo* printInfo, bool setupOnly) {
    PRINTDLGW pd{};
    pd.lStructSize = sizeof(PRINTDLGW);
    pd.Flags = PD_USEDEVMODECOPIESANDCOLLATE | (setupOnly ? PD_PRINTSETUP : 0u);
    pd.nCopies = (printInfo && printInfo->Copies > 0) ? static_cast<WORD>(printInfo->Copies) : 1;
    pd.hDevMode = buildInitialDevMode(printerName, printInfo);
    pd.hDevNames = buildDevNamesForPrinter(printerName);

    std::int32_t ret = kPrintDialogCancel;
    if (::PrintDlgW(&pd)) {
        ret = kPrintDialogOk;
        if (printInfo) {
            if (pd.hDevNames) {
                if (const auto* dn = static_cast<const DEVNAMES*>(::GlobalLock(pd.hDevNames))) {
                    const wchar_t* devName = reinterpret_cast<const wchar_t*>(dn) + dn->wDeviceOffset;
                    edk::set_text_field(printInfo->DeviceName, edk::os::from_wide(devName));
                    ::GlobalUnlock(pd.hDevNames);
                }
            }
            if (pd.hDevMode) {
                if (const auto* dm = static_cast<const DEVMODEW*>(::GlobalLock(pd.hDevMode))) {
                    copyDevModeToPrintInfo(dm, printInfo, static_cast<std::int32_t>(pd.nCopies));
                    ::GlobalUnlock(pd.hDevMode);
                }
            }
        }
    }

    if (pd.hDevMode) {
        ::GlobalFree(pd.hDevMode);
    }
    if (pd.hDevNames) {
        ::GlobalFree(pd.hDevNames);
    }
    if (pd.hDC) {
        ::DeleteDC(pd.hDC);
    }
    return ret;
}

std::int32_t openPrinterPropertyDialog(const std::wstring& printerName, eapi::PrintInfo* printInfo) {
    if (printerName.empty()) {
        return kPrintDialogCancel;
    }

    std::wstring mutableName = printerName;
    HANDLE hPrinter = nullptr;
    if (!::OpenPrinterW(mutableName.data(), &hPrinter, nullptr) || !hPrinter) {
        return kPrintDialogCancel;
    }

    std::int32_t ret = kPrintDialogCancel;
    const LONG devModeSize = ::DocumentPropertiesW(
        nullptr, hPrinter, mutableName.data(), nullptr, nullptr, 0);
    if (devModeSize > 0) {
        std::vector<std::uint8_t> buf(static_cast<std::size_t>(devModeSize), 0);
        auto* dm = reinterpret_cast<DEVMODEW*>(buf.data());
        if (::DocumentPropertiesW(
                nullptr, hPrinter, mutableName.data(), dm, nullptr, DM_OUT_BUFFER) == IDOK) {
            applyPrintInfoToDevMode(printInfo, dm);
            if (::DocumentPropertiesW(
                    nullptr, hPrinter, mutableName.data(), dm, dm,
                    DM_IN_BUFFER | DM_OUT_BUFFER | DM_IN_PROMPT) == IDOK) {
                ret = kPrintDialogOk;
                if (::DocumentPropertiesW(
                        nullptr, hPrinter, mutableName.data(), dm, dm,
                        DM_IN_BUFFER | DM_OUT_BUFFER) == IDOK) {
                    DWORD_PTR dwRes = 0;
                    ::SendMessageTimeoutW(
                        HWND_BROADCAST,
                        WM_DEVMODECHANGE,
                        0,
                        reinterpret_cast<LPARAM>(mutableName.c_str()),
                        SMTO_ABORTIFHUNG | SMTO_NORMAL,
                        1000,
                        &dwRes);
                }
                if (printInfo) {
                    if (!printInfo->DeviceName || printInfo->DeviceName[0] == '\0') {
                        edk::set_text_field(printInfo->DeviceName, edk::os::from_wide(printerName));
                    }
                    copyDevModeToPrintInfo(dm, printInfo, 1);
                }
            }
        }
    }

    ::ClosePrinter(hPrinter);
    return ret;
}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (!result) {
        return;
    }

#if defined(_WIN32)
    std::int32_t dlgType = 0;
    if (args && argc >= 1 && args[0].m_dtDataType != abi::sdt_null) {
        dlgType = args[0].m_int;
    }
    if (dlgType < 0 || dlgType > 2) {
        dlgType = 0;
    }

    eapi::PrintInfo* printInfo = edk::get_compound_param<eapi::PrintInfo>(args, argc, 1);

    std::wstring printerName;
    if (printInfo && printInfo->DeviceName && printInfo->DeviceName[0] != '\0') {
        printerName = edk::os::to_wide(printInfo->DeviceName);
    }
    if (printerName.empty()) {
        printerName = getDefaultPrinterWide();
    }

    switch (dlgType) {
    case 0:
        result->m_int = openPrintSetupOrPrintDialog(printerName, printInfo, true);
        break;
    case 1:
        result->m_int = openPrintSetupOrPrintDialog(printerName, printInfo, false);
        break;
    case 2:
        result->m_int = openPrinterPropertyDialog(printerName, printInfo);
        break;
    default:
        result->m_int = kPrintDialogCancel;
        break;
    }
#else
    (void)argc;
    (void)args;
    result->m_int = kPrintDialogCancel;
#endif
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "对话框类型",
        .m_szExplain = "要打开的对话框类型。可以为以下两个常量值之一：0、#接口常量.标准打印设置对话框；1、#接口常量.打印对话框；2、#接口常量.打印属性对话框。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "打印信息",
        .m_szExplain = "指定打印机初始信息。当打印对话框关闭后，该信息内容为用户在对话框中设置的数据。",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "打开打印机对话框",
    .m_szEgName = "OpenPrintSetDlg",
    .m_szExplain = "打开打印机设置对话框。返回1：点击了确定按钮；2：点击了取消按钮。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_win_only(),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 88, eapi_fnOpenPrintDlg,
    implement, command)
