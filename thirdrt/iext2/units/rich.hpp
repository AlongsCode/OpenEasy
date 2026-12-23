#pragma once
#include "controls.hpp"
#include <richedit.h>
namespace iext2 {
std::string rich_read(HWND, bool rtf, bool selection = false);
void rich_write(HWND, std::string_view, bool rtf, bool selection = false);
bool import_registered(HWND, const wchar_t *, std::string &);
std::string choose_document(HWND, std::string &content, bool &rtf);
std::string translate_rich(std::string_view, bool to_rtf);
struct CharFormatData {
    char *face;
    int points, offset, effects, color;
};
struct ParaFormatData {
    int bullet, first, indent, right, alignment;
};
CharFormatData *char_format(HWND, bool);
void set_char_format(HWND, bool, const CharFormatData *);
ParaFormatData *para_format(HWND);
void set_para_format(HWND, const ParaFormatData *);
} // namespace iext2
