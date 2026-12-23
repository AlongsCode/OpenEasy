#pragma once

#include "native.hpp"
#include <cwctype>

namespace THIRDRT_UNIT_NAMESPACE {
namespace edit_mask {

struct MaskToken {
    wchar_t character{};
    int casing{};
    bool literal{};
    bool is_date_sep{};
    bool is_time_sep{};
};

struct MaskSpec {
    std::vector<MaskToken> tokens;
    bool save_literals{true};
    wchar_t blank{L'_'};
};

inline wchar_t locale_date_sep() {
    wchar_t buf[8]{};
    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SDATE, buf, static_cast<int>(std::size(buf))) > 0 && buf[0])
        return buf[0];
    return L'/';
}

inline wchar_t locale_time_sep() {
    wchar_t buf[8]{};
    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIME, buf, static_cast<int>(std::size(buf))) > 0 && buf[0])
        return buf[0];
    return L':';
}

inline MaskSpec parse(std::string_view pattern) {
    MaskSpec spec{};
    auto mask = edk::os::to_wide(pattern);
    int casing = 0;
    bool escaped = false;
    size_t semi = std::wstring::npos;
    for (size_t i = 0; i < mask.size(); ++i) {
        const auto ch = mask[i];
        if (escaped) {
            spec.tokens.push_back({ch, 0, true, false, false});
            escaped = false;
        } else if (ch == L'\\') {
            escaped = true;
        } else if (ch == L';') {
            semi = i;
            break;
        } else if (ch == L'<') {
            if (i + 1 < mask.size() && mask[i + 1] == L'>') {
                casing = 0;
                ++i;
            } else {
                casing = -1;
            }
        } else if (ch == L'>') {
            casing = 1;
        } else if (ch != L'!') {
            if (ch == L'/') {
                spec.tokens.push_back({locale_date_sep(), 0, true, true, false});
            } else if (ch == L':') {
                spec.tokens.push_back({locale_time_sep(), 0, true, false, true});
            } else {
                const bool control = std::wstring_view(L"AaCcLl?09#").find(ch) != std::wstring_view::npos;
                spec.tokens.push_back({ch, casing, !control, false, false});
            }
        }
    }
    if (semi != std::wstring::npos) {
        const size_t semi2 = mask.find(L';', semi + 1);
        const std::wstring_view f2 =
            semi2 == std::wstring::npos ? std::wstring_view(mask).substr(semi + 1)
                                        : std::wstring_view(mask).substr(semi + 1, semi2 - (semi + 1));
        if (f2 == L"0")
            spec.save_literals = false;
        if (semi2 != std::wstring::npos && semi2 + 1 < mask.size())
            spec.blank = mask[semi2 + 1];
    }
    return spec;
}

inline std::vector<MaskToken> tokens(std::string_view pattern) {
    return parse(pattern).tokens;
}

inline bool accepts(wchar_t token, wchar_t value) {
    switch (token) {
    case L'A': case L'a': return std::iswalnum(value) != 0;
    case L'L': case L'l': case L'?': return std::iswalpha(value) != 0;
    case L'0': case L'9': return std::iswdigit(value) != 0;
    case L'#': return std::iswdigit(value) || value == L'+' || value == L'-';
    default: return true;
    }
}

inline wchar_t apply_casing(int casing, wchar_t ch) {
    return static_cast<wchar_t>(casing > 0 ? std::towupper(ch) : casing < 0 ? std::towlower(ch) : ch);
}

inline std::wstring format(std::string_view pattern, std::wstring_view raw) {
    const auto spec = parse(pattern);
    if (spec.tokens.empty())
        return std::wstring(raw);
    std::wstring out;
    out.reserve(spec.tokens.size());
    size_t j = 0;
    for (const auto& tok : spec.tokens) {
        if (tok.literal) {
            out.push_back(tok.character);
            if (j < raw.size()) {
                const wchar_t r = raw[j];
                if (r == tok.character ||
                    (tok.is_date_sep && (r == L'/' || r == L'-')) ||
                    (tok.is_time_sep && r == L':')) {
                    ++j;
                }
            }
        } else {
            wchar_t slot = spec.blank;
            if (j < raw.size()) {
                const wchar_t r = raw[j++];
                if (r != L' ' && r != spec.blank && accepts(tok.character, r))
                    slot = apply_casing(tok.casing, r);
            }
            out.push_back(slot);
        }
    }
    return out;
}

} // namespace edit_mask

inline bool apply_edit_mask(HWND edit, std::string_view pattern, wchar_t ch) {
    if (pattern.empty())
        return false;
    if (ch != L'\b' && std::iswcntrl(ch))
        return false;
    if (GetWindowLongW(edit, GWL_STYLE) & ES_READONLY)
        return false;
    const auto spec = edit_mask::parse(pattern);
    const auto& tokens = spec.tokens;
    if (tokens.empty())
        return false;

    const int len = GetWindowTextLengthW(edit);
    std::wstring cur(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
    cur.resize(static_cast<size_t>(GetWindowTextW(edit, cur.data(), len + 1)));
    if (cur.size() != tokens.size())
        cur = edit_mask::format(pattern, cur);

    DWORD first{}, last{};
    SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&first), reinterpret_cast<LPARAM>(&last));
    first = std::min<DWORD>(first, static_cast<DWORD>(tokens.size()));
    last = std::min<DWORD>(last, static_cast<DWORD>(tokens.size()));

    auto commit = [&](DWORD caret) {
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SendMessageW(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(cur.c_str()));
        SendMessageW(edit, EM_SETSEL, caret, caret);
    };

    if (ch == L'\b') {
        if (last > first) {
            for (size_t i = first; i < last; ++i)
                if (!tokens[i].literal)
                    cur[i] = spec.blank;
            commit(first);
            return true;
        }
        size_t pos = first;
        while (pos > 0 && tokens[pos - 1].literal)
            --pos;
        if (pos > 0) {
            --pos;
            cur[pos] = spec.blank;
            commit(static_cast<DWORD>(pos));
        }
        return true;
    }

    if (last > first) {
        for (size_t i = first; i < last; ++i)
            if (!tokens[i].literal)
                cur[i] = spec.blank;
    }

    size_t pos = first;
    if (pos < tokens.size() && tokens[pos].literal &&
        (ch == tokens[pos].character ||
         (tokens[pos].is_date_sep && (ch == L'/' || ch == L'-')))) {
        ++pos;
        while (pos < tokens.size() && tokens[pos].literal)
            ++pos;
        commit(static_cast<DWORD>(pos));
        return true;
    }
    while (pos < tokens.size() && tokens[pos].literal)
        ++pos;
    if (pos >= tokens.size() || !edit_mask::accepts(tokens[pos].character, ch)) {
        MessageBeep(MB_OK);
        return true;
    }
    cur[pos] = edit_mask::apply_casing(tokens[pos].casing, ch);
    size_t next = pos + 1;
    while (next < tokens.size() && tokens[next].literal)
        ++next;
    commit(static_cast<DWORD>(next));
    return true;
}

} // namespace THIRDRT_UNIT_NAMESPACE
