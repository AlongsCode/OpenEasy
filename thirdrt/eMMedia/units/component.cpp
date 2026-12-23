#include "component.hpp"
#include <filesystem>

namespace support_components {
void execute(int command, Result* result, int argc, Result* args) noexcept {
    Result ignored{};
    if (!result) result = &ignored;
    *result = {};
    try {
        const Arg a{args, argc};
        if (const auto unit = a.unit<Component>()) unit->run(command, *result, a);
    } catch (const std::exception&) {
        *result = {};
    }
}

void return_text(Result& r, std::string_view s) { r.m_pText = edk::host::clone_text(s); }
void return_text(Result& r, std::wstring_view s) { return_text(r, edk::os::from_wide(s)); }

HWND argument_window(const Arg& a, int i) {
    return reinterpret_cast<HWND>(static_cast<UINT_PTR>(static_cast<std::uint32_t>(a.integer(i))));
}

WAVEFORMATEX pcm_format(int channels, int rate, int bits) {
    const auto align = static_cast<WORD>(channels * bits / 8);
    return {WAVE_FORMAT_PCM, static_cast<WORD>(channels), static_cast<DWORD>(rate),
            static_cast<DWORD>(rate * align), align, static_cast<WORD>(bits), 0};
}

bool write_wave(std::wstring_view path, const WAVEFORMATEX& format, std::span<const BYTE> bytes,
                bool replace, std::optional<DWORD> frames) {
    if (path.empty() || bytes.size() > 0xFFFFFFFFull - 131072) return false;
    const auto size = static_cast<DWORD>(bytes.size());
    const DWORD formatSize = format.wFormatTag == WAVE_FORMAT_PCM ? 16 : sizeof(WAVEFORMATEX) + format.cbSize;
    const DWORD padded = size + (size & 1);
    const bool fact = format.wFormatTag != WAVE_FORMAT_PCM && frames.has_value();
    const DWORD headerSize = 4 + 8 + formatSize + (formatSize & 1) + (fact ? 12 : 0) + 8 + padded;
    const auto name = std::filesystem::absolute(std::filesystem::path(path));
    wchar_t temporary[MAX_PATH]{};
    if (!GetTempFileNameW(name.parent_path().c_str(), L"emm", 0, temporary)) return false;
    const auto file = CreateFileW(temporary, GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DeleteFileW(temporary);
        return false;
    }
    auto write = [file](const void* buf, DWORD length) {
        DWORD written{};
        return WriteFile(file, buf, length, &written, nullptr) && written == length;
    };
    const char zero = 0;
    const DWORD sampleCount = frames.value_or(0);
    const DWORD factLength = sizeof(sampleCount);
    const bool ok = write("RIFF", 4) && write(&headerSize, 4) && write("WAVEfmt ", 8) &&
        write(&formatSize, 4) && write(&format, formatSize) && (!(formatSize & 1) || write(&zero, 1)) &&
        (!fact || (write("fact", 4) && write(&factLength, 4) && write(&sampleCount, 4))) &&
        write("data", 4) && write(&size, 4) && (!size || write(bytes.data(), size)) &&
        (!(size & 1) || write(&zero, 1));
    CloseHandle(file);
    if (ok && MoveFileExW(temporary, name.c_str(),
                          MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0))) return true;
    DeleteFileW(temporary);
    return false;
}
}
