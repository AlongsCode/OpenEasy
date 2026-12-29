#include "window.hpp"

namespace iext::list_view {
namespace {

std::wstring to_wide(const char* data, size_t size, UINT codepage) {
    if (!size) return {};
    const int length = MultiByteToWideChar(codepage, 0, data, static_cast<int>(size), nullptr, 0);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(codepage, 0, data, static_cast<int>(size), text.data(), length);
    return text;
}

std::string to_ansi(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string data(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()), data.data(), length, nullptr, nullptr);
    return data;
}

std::string read_file(const std::wstring& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw edk::runtime_error("无法打开数据文件");
    LARGE_INTEGER size{};
    std::string data;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 64 * 1024 * 1024) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD read{};
        if (!ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr)) read = 0;
        data.resize(read);
    }
    CloseHandle(file);
    return data;
}

void write_file(const std::wstring& path, const std::string& data) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw edk::runtime_error("无法创建数据文件");
    DWORD written{};
    const bool ok = data.empty() ||
        (WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size());
    CloseHandle(file);
    if (!ok) throw edk::runtime_error("写入数据文件失败");
}

// 支持 UTF-8（含/不含 BOM）、UTF-16LE BOM 与系统 ANSI（简体中文为 GBK）。
std::wstring decode_text(const std::string& raw) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(raw.data());
    if (raw.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        return to_wide(raw.data() + 3, raw.size() - 3, CP_UTF8);
    if (raw.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        std::wstring text((raw.size() - 2) / sizeof(wchar_t), L'\0');
        if (!text.empty()) std::memcpy(text.data(), raw.data() + 2, text.size() * sizeof(wchar_t));
        return text;
    }
    if (!raw.empty()) {
        const int utf8_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
            static_cast<int>(raw.size()), nullptr, 0);
        if (utf8_len > 0) {
            std::wstring text(static_cast<size_t>(utf8_len), L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                static_cast<int>(raw.size()), text.data(), utf8_len);
            return text;
        }
    }
    return to_wide(raw.data(), raw.size(), CP_ACP);
}

wchar_t detect_delimiter(const std::wstring& text) {
    size_t tabs = 0, commas = 0;
    for (const wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n') break;
        if (ch == L'\t') ++tabs;
        else if (ch == L',') ++commas;
    }
    return tabs > commas ? L'\t' : L',';
}

std::vector<std::vector<std::wstring>> parse(const std::wstring& text, wchar_t delimiter) {
    std::vector<std::vector<std::wstring>> rows;
    std::vector<std::wstring> row;
    std::wstring field;
    bool quoted = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t ch = text[i];
        if (quoted) {
            if (ch != L'"') {
                field.push_back(ch);
            } else if (i + 1 < text.size() && text[i + 1] == L'"') {
                field.push_back(L'"');
                ++i;
            } else {
                quoted = false;
            }
            continue;
        }
        if (ch == L'"' && field.empty()) {
            quoted = true;
        } else if (ch == delimiter) {
            row.push_back(std::exchange(field, {}));
        } else if (ch == L'\r' || ch == L'\n') {
            if (ch == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            row.push_back(std::exchange(field, {}));
            rows.push_back(std::exchange(row, {}));
        } else {
            field.push_back(ch);
        }
    }
    if (!field.empty() || !row.empty()) {
        row.push_back(std::move(field));
        rows.push_back(std::move(row));
    }
    return rows;
}

std::wstring format(const std::vector<std::vector<std::wstring>>& rows, wchar_t delimiter) {
    std::wstring out;
    for (const auto& row : rows) {
        for (size_t i = 0; i < row.size(); ++i) {
            if (i) out.push_back(delimiter);
            const auto& field = row[i];
            if (field.find_first_of(L"\",\r\n\t") == std::wstring::npos) {
                out += field;
                continue;
            }
            out.push_back(L'"');
            for (const wchar_t ch : field) {
                if (ch == L'"') out.push_back(L'"');
                out.push_back(ch);
            }
            out.push_back(L'"');
        }
        out += L"\r\n";
    }
    return out;
}

bool blank(const std::vector<std::wstring>& row) {
    return std::ranges::all_of(row, [](const std::wstring& field) { return field.empty(); });
}

} // namespace

int export_table(Control list, const std::wstring& path, int format_index, bool header) {
    const int columns = std::max(1, list.columns());
    std::vector<std::vector<std::wstring>> rows;
    if (header && list.columns() > 0) {
        std::vector<std::wstring> titles;
        titles.reserve(columns);
        for (int column = 0; column < columns; ++column) titles.push_back(list.column_caption(column));
        rows.push_back(std::move(titles));
    }
    const int count = ListView_GetItemCount(list.window);
    for (int row = 0; row < count; ++row) {
        std::vector<std::wstring> fields;
        fields.reserve(columns);
        for (int column = 0; column < columns; ++column) fields.push_back(list.caption(row, column));
        rows.push_back(std::move(fields));
    }
    write_file(path, to_ansi(format(rows, format_index == 1 ? L'\t' : L',')));
    return count;
}

int import_table(Control list, const std::wstring& path, bool first_row_title) {
    const auto text = decode_text(read_file(path));
    const auto rows = parse(text, detect_delimiter(text));
    const int columns = list.columns();
    ListView_DeleteAllItems(list.window);
    int inserted = 0;
    for (size_t index = first_row_title ? 1 : 0; index < rows.size(); ++index) {
        const auto& fields = rows[index];
        if (fields.empty() || blank(fields)) continue;
        LVITEMW main{};
        main.mask = LVIF_TEXT;
        main.iItem = inserted;
        main.pszText = const_cast<wchar_t*>(fields[0].c_str());
        if (ListView_InsertItem(list.window, &main) < 0) continue;
        for (int column = 1; column < columns && static_cast<size_t>(column) < fields.size(); ++column) {
            LVITEMW cell{};
            cell.mask = LVIF_TEXT;
            cell.pszText = const_cast<wchar_t*>(fields[static_cast<size_t>(column)].c_str());
            list.set_item(inserted, column, cell);
        }
        ++inserted;
    }
    return inserted;
}

} // namespace iext::list_view
