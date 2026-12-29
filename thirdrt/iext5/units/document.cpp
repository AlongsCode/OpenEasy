#include "html.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cwctype>

namespace iext5 {
namespace {

std::string_view trim(std::string_view text) {
    auto first = text.find_first_not_of(" \r\n\t");
    return first == text.npos ? std::string_view{}
                              : text.substr(first, text.find_last_not_of(" \r\n\t") - first + 1);
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char &c : out)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    return out;
}

std::string_view unquote(std::string_view text) {
    text = trim(text);
    if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') ||
                             (text.front() == '\'' && text.back() == '\''))) {
        text.remove_prefix(1);
        text.remove_suffix(1);
    }
    return trim(text);
}

int parse_int(std::string_view text, int otherwise) {
    text = trim(text);
    if (text.empty())
        return otherwise;
    int result{};
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), result);
    return ec == std::errc{} ? result : otherwise;
}

double parse_double(std::string_view text, double otherwise, std::string_view *unit_out = nullptr) {
    text = trim(text);
    if (text.empty())
        return otherwise;
    double result{};
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), result);
    if (ec != std::errc{})
        return otherwise;
    if (unit_out)
        *unit_out = trim(std::string_view(ptr, text.data() + text.size() - ptr));
    return result;
}

int logical_dpi() {
    if (HDC dc = GetDC(nullptr)) {
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
        if (dpi > 0)
            return dpi;
    }
    return 96;
}

int parse_font_size(std::string_view v, int base_px, int dpi) {
    std::string_view unit_sv;
    double val = parse_double(v, -1.0, &unit_sv);
    if (val <= 0.0)
        return base_px;
    auto unit = lower(unit_sv);
    int px = base_px;
    if (unit == "%")
        px = int(std::lround(base_px * val / 100.0));
    else if (unit == "pt")
        px = int(std::ceil(val * dpi / 72.0));
    else if (unit == "pc")
        px = int(std::ceil(val * 12.0 * dpi / 72.0));
    else if (unit == "in")
        px = int(std::lround(val * dpi));
    else if (unit == "cm")
        px = int(std::lround(val * dpi / 2.54));
    else if (unit == "mm")
        px = int(std::lround(val * dpi / 25.4));
    else if (unit == "em")
        px = int(std::lround(val * base_px));
    else if (unit == "ex")
        px = int(std::lround(val * base_px * 0.5));
    else
        px = int(std::lround(val));
    return std::clamp(px, 6, 144);
}

int parse_size_or_percent(std::string_view v, int otherwise) {
    v = trim(v);
    if (v.empty())
        return otherwise;
    if (v.back() == '%') {
        int pct = parse_int(v.substr(0, v.size() - 1), -1);
        return pct > 0 ? -pct : otherwise;
    }
    int px = parse_int(v, -1);
    return px >= 0 ? px : otherwise;
}

COLORREF parse_color(std::string_view text, COLORREF otherwise) {
    auto s = lower(unquote(text));
    if (s.empty())
        return otherwise;
    if (s == "transparent" || s == "none")
        return CLR_NONE;
    static const std::unordered_map<std::string_view, COLORREF> names{
        {"aliceblue", RGB(0xF0, 0xF8, 0xFF)},     {"antiquewhite", RGB(0xFA, 0xEB, 0xD7)},
        {"aqua", RGB(0x00, 0xFF, 0xFF)},          {"aquamarine", RGB(0x7F, 0xFF, 0xD4)},
        {"azure", RGB(0xF0, 0xFF, 0xFF)},         {"beige", RGB(0xF5, 0xF5, 0xDC)},
        {"bisque", RGB(0xFF, 0xE4, 0xC4)},        {"black", RGB(0x00, 0x00, 0x00)},
        {"blanchedalmond", RGB(0xFF, 0xEB, 0xCD)},{"blue", RGB(0x00, 0x00, 0xFF)},
        {"blueviolet", RGB(0x8A, 0x2B, 0xE2)},    {"brown", RGB(0xA5, 0x2A, 0x2A)},
        {"burlywood", RGB(0xDE, 0xB8, 0x87)},     {"cadetblue", RGB(0x5F, 0x9E, 0xA0)},
        {"chartreuse", RGB(0x7F, 0xFF, 0x00)},    {"chocolate", RGB(0xD2, 0x69, 0x1E)},
        {"coral", RGB(0xFF, 0x7F, 0x50)},         {"cornflowerblue", RGB(0x64, 0x95, 0xED)},
        {"cornsilk", RGB(0xFF, 0xF8, 0xDC)},      {"crimson", RGB(0xDC, 0x14, 0x3C)},
        {"cyan", RGB(0x00, 0xFF, 0xFF)},          {"darkblue", RGB(0x00, 0x00, 0x8B)},
        {"darkcyan", RGB(0x00, 0x8B, 0x8B)},      {"darkgoldenrod", RGB(0xB8, 0x86, 0x0B)},
        {"darkgray", RGB(0xA9, 0xA9, 0xA9)},      {"darkgrey", RGB(0xA9, 0xA9, 0xA9)},
        {"darkgreen", RGB(0x00, 0x64, 0x00)},     {"darkkhaki", RGB(0xBD, 0xB7, 0x6B)},
        {"darkmagenta", RGB(0x8B, 0x00, 0x8B)},   {"darkolivegreen", RGB(0x55, 0x6B, 0x2F)},
        {"darkorange", RGB(0xFF, 0x8C, 0x00)},    {"darkorchid", RGB(0x99, 0x32, 0xCC)},
        {"darkred", RGB(0x8B, 0x00, 0x00)},       {"darksalmon", RGB(0xE9, 0x96, 0x7A)},
        {"darkseagreen", RGB(0x8F, 0xBC, 0x8F)},  {"darkslateblue", RGB(0x48, 0x3D, 0x8B)},
        {"darkslategray", RGB(0x2F, 0x4F, 0x4F)}, {"darkturquoise", RGB(0x00, 0xCE, 0xD1)},
        {"darkviolet", RGB(0x94, 0x00, 0xD3)},    {"deeppink", RGB(0xFF, 0x14, 0x93)},
        {"deepskyblue", RGB(0x00, 0xBF, 0xFF)},   {"dimgray", RGB(0x69, 0x69, 0x69)},
        {"dodgerblue", RGB(0x1E, 0x90, 0xFF)},    {"firebrick", RGB(0xB2, 0x22, 0x22)},
        {"floralwhite", RGB(0xFF, 0xFA, 0xF0)},   {"forestgreen", RGB(0x22, 0x8B, 0x22)},
        {"fuchsia", RGB(0xFF, 0x00, 0xFF)},       {"gainsboro", RGB(0xDC, 0xDC, 0xDC)},
        {"ghostwhite", RGB(0xF8, 0xF8, 0xFF)},    {"gold", RGB(0xFF, 0xD7, 0x00)},
        {"goldenrod", RGB(0xDA, 0xA5, 0x20)},     {"gray", RGB(0x80, 0x80, 0x80)},
        {"grey", RGB(0x80, 0x80, 0x80)},          {"green", RGB(0x00, 0x80, 0x00)},
        {"greenyellow", RGB(0xAD, 0xFF, 0x2F)},   {"honeydew", RGB(0xF0, 0xFF, 0xF0)},
        {"hotpink", RGB(0xFF, 0x69, 0xB4)},       {"indianred", RGB(0xCD, 0x5C, 0x5C)},
        {"indigo", RGB(0x4B, 0x00, 0x82)},        {"ivory", RGB(0xFF, 0xFF, 0xF0)},
        {"khaki", RGB(0xF0, 0xE6, 0x8C)},         {"lavender", RGB(0xE6, 0xE6, 0xFA)},
        {"lavenderblush", RGB(0xFF, 0xF0, 0xF5)}, {"lawngreen", RGB(0x7C, 0xFC, 0x00)},
        {"lemonchiffon", RGB(0xFF, 0xFA, 0xCD)},  {"lightblue", RGB(0xAD, 0xD8, 0xE6)},
        {"lightcoral", RGB(0xF0, 0x80, 0x80)},    {"lightcyan", RGB(0xE0, 0xFF, 0xFF)},
        {"lightgoldenrodyellow", RGB(0xFA, 0xFA, 0xD2)},
        {"lightgreen", RGB(0x90, 0xEE, 0x90)},    {"lightgray", RGB(0xD3, 0xD3, 0xD3)},
        {"lightgrey", RGB(0xD3, 0xD3, 0xD3)},     {"lightpink", RGB(0xFF, 0xB6, 0xC1)},
        {"lightsalmon", RGB(0xFF, 0xA0, 0x7A)},   {"lightseagreen", RGB(0x20, 0xB2, 0xAA)},
        {"lightskyblue", RGB(0x87, 0xCE, 0xFA)},  {"lightslategray", RGB(0x77, 0x88, 0x99)},
        {"lightsteelblue", RGB(0xB0, 0xC4, 0xDE)},{"lightyellow", RGB(0xFF, 0xFF, 0xE0)},
        {"lime", RGB(0x00, 0xFF, 0x00)},          {"limegreen", RGB(0x32, 0xCD, 0x32)},
        {"linen", RGB(0xFA, 0xF0, 0xE6)},         {"magenta", RGB(0xFF, 0x00, 0xFF)},
        {"maroon", RGB(0x80, 0x00, 0x00)},        {"mediumaquamarine", RGB(0x66, 0xCD, 0xAA)},
        {"mediumblue", RGB(0x00, 0x00, 0xCD)},    {"mediumorchid", RGB(0xBA, 0x55, 0xD3)},
        {"mediumpurple", RGB(0x93, 0x70, 0xDB)},  {"mediumseagreen", RGB(0x3C, 0xB3, 0x71)},
        {"mediumslateblue", RGB(0x7B, 0x68, 0xEE)},{"mediumspringgreen", RGB(0x00, 0xFA, 0x9A)},
        {"mediumturquoise", RGB(0x48, 0xD1, 0xCC)},{"mediumvioletred", RGB(0xC7, 0x15, 0x85)},
        {"midnightblue", RGB(0x19, 0x19, 0x70)},  {"mintcream", RGB(0xF5, 0xFF, 0xFA)},
        {"mistyrose", RGB(0xFF, 0xE4, 0xE1)},     {"moccasin", RGB(0xFF, 0xE4, 0xB5)},
        {"navajowhite", RGB(0xFF, 0xDE, 0xAD)},   {"navy", RGB(0x00, 0x00, 0x80)},
        {"oldlace", RGB(0xFD, 0xF5, 0xE6)},       {"olive", RGB(0x80, 0x80, 0x00)},
        {"olivedrab", RGB(0x6B, 0x8E, 0x23)},     {"orange", RGB(0xFF, 0xA5, 0x00)},
        {"orangered", RGB(0xFF, 0x45, 0x00)},     {"orchid", RGB(0xDA, 0x70, 0xD6)},
        {"palegoldenrod", RGB(0xEE, 0xE8, 0xAA)}, {"palegreen", RGB(0x98, 0xFB, 0x98)},
        {"paleturquoise", RGB(0xAF, 0xEE, 0xEE)}, {"palevioletred", RGB(0xDB, 0x70, 0x93)},
        {"papayawhip", RGB(0xFF, 0xEF, 0xD5)},    {"peachpuff", RGB(0xFF, 0xDA, 0xB9)},
        {"peru", RGB(0xCD, 0x85, 0x3F)},          {"pink", RGB(0xFF, 0xC0, 0xCB)},
        {"plum", RGB(0xDD, 0xA0, 0xDD)},          {"powderblue", RGB(0xB0, 0xE0, 0xE6)},
        {"purple", RGB(0x80, 0x00, 0x80)},        {"red", RGB(0xFF, 0x00, 0x00)},
        {"rosybrown", RGB(0xBC, 0x8F, 0x8F)},     {"royalblue", RGB(0x41, 0x69, 0xE1)},
        {"saddlebrown", RGB(0x8B, 0x45, 0x13)},   {"salmon", RGB(0xFA, 0x80, 0x72)},
        {"sandybrown", RGB(0xF4, 0xA4, 0x60)},    {"seagreen", RGB(0x2E, 0x8B, 0x57)},
        {"seashell", RGB(0xFF, 0xF5, 0xEE)},      {"sienna", RGB(0xA0, 0x52, 0x2D)},
        {"silver", RGB(0xC0, 0xC0, 0xC0)},        {"skyblue", RGB(0x87, 0xCE, 0xEB)},
        {"slateblue", RGB(0x6A, 0x5A, 0xCD)},     {"slategray", RGB(0x70, 0x80, 0x90)},
        {"snow", RGB(0xFF, 0xFA, 0xFA)},          {"springgreen", RGB(0x00, 0xFF, 0x7F)},
        {"steelblue", RGB(0x46, 0x82, 0xB4)},     {"tan", RGB(0xD2, 0xB4, 0x8C)},
        {"teal", RGB(0x00, 0x80, 0x80)},          {"thistle", RGB(0xD8, 0xBF, 0xD8)},
        {"tomato", RGB(0xFF, 0x63, 0x47)},        {"turquoise", RGB(0x40, 0xE0, 0xD0)},
        {"violet", RGB(0xEE, 0x82, 0xEE)},        {"wheat", RGB(0xF5, 0xDE, 0xB3)},
        {"white", RGB(0xFF, 0xFF, 0xFF)},         {"whitesmoke", RGB(0xF5, 0xF5, 0xF5)},
        {"yellow", RGB(0xFF, 0xFF, 0x00)},        {"yellowgreen", RGB(0x9A, 0xCD, 0x32)},
    };
    if (auto i = names.find(s); i != names.end())
        return i->second;

    static const std::unordered_map<std::string_view, int> sys_names{
        {"activeborder", COLOR_ACTIVEBORDER},       {"activecaption", COLOR_ACTIVECAPTION},
        {"appworkspace", COLOR_APPWORKSPACE},       {"background", COLOR_BACKGROUND},
        {"buttonface", COLOR_BTNFACE},              {"buttonhighlight", COLOR_BTNHIGHLIGHT},
        {"buttonshadow", COLOR_BTNSHADOW},          {"buttontext", COLOR_BTNTEXT},
        {"captiontext", COLOR_CAPTIONTEXT},         {"graytext", COLOR_GRAYTEXT},
        {"highlight", COLOR_HIGHLIGHT},             {"highlighttext", COLOR_HIGHLIGHTTEXT},
        {"inactiveborder", COLOR_INACTIVEBORDER},   {"inactivecaption", COLOR_INACTIVECAPTION},
        {"inactivecaptiontext", COLOR_INACTIVECAPTIONTEXT},
        {"infobackground", COLOR_INFOBK},           {"infotext", COLOR_INFOTEXT},
        {"menu", COLOR_MENU},                       {"menutext", COLOR_MENUTEXT},
        {"scrollbar", COLOR_SCROLLBAR},             {"threeddarkshadow", COLOR_3DDKSHADOW},
        {"threedface", COLOR_3DFACE},               {"threedhighlight", COLOR_3DHIGHLIGHT},
        {"threedlightshadow", COLOR_3DLIGHT},       {"threedshadow", COLOR_3DSHADOW},
        {"window", COLOR_WINDOW},                   {"windowframe", COLOR_WINDOWFRAME},
        {"windowtext", COLOR_WINDOWTEXT},
    };
    if (auto i = sys_names.find(s); i != sys_names.end())
        return GetSysColor(i->second);

    if (s.front() == '#') {
        if (s.size() == 7) {
            unsigned rgb{};
            if (std::from_chars(s.data() + 1, s.data() + 7, rgb, 16).ec == std::errc{})
                return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
        } else if (s.size() == 4) {
            unsigned rgb{};
            if (std::from_chars(s.data() + 1, s.data() + 4, rgb, 16).ec == std::errc{}) {
                int r = (rgb >> 8) & 0xF, g = (rgb >> 4) & 0xF, b = rgb & 0xF;
                return RGB(r * 17, g * 17, b * 17);
            }
        }
    }
    // 易语言支持十进制 COLORREF 值（如 color=255 表示红色）。
    unsigned dec{};
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), dec, 10);
    if (ec == std::errc{} && ptr == s.data() + s.size())
        return COLORREF(dec & 0x00FFFFFFu);
    return otherwise;
}

std::optional<HAlign> parse_halign(std::string_view v) {
    auto s = lower(unquote(v));
    if (s == "left")
        return HAlign::Left;
    if (s == "center")
        return HAlign::Center;
    if (s == "right")
        return HAlign::Right;
    return std::nullopt;
}

std::optional<VAlign> parse_valign(std::string_view v) {
    auto s = lower(unquote(v));
    if (s == "top")
        return VAlign::Top;
    if (s == "middle" || s == "vcenter")
        return VAlign::Middle;
    if (s == "bottom")
        return VAlign::Bottom;
    if (s == "baseline")
        return VAlign::Baseline;
    return std::nullopt;
}

ImageEffects parse_image_effects(std::string_view v) {
    ImageEffects fx{};
    for (char ch : lower(unquote(v))) {
        if (ch == 'd')
            fx.darken = true;
        else if (ch == 'l')
            fx.lighten = true;
        else if (ch == 'g')
            fx.grayscale = true;
        else if (ch == 's')
            fx.shadow = true;
    }
    return fx;
}

// 解析标签属性，支持无值属性（如 hotstyle、mask）。
std::map<std::string, std::string_view> parse_attributes(std::string_view tag) {
    std::map<std::string, std::string_view> result;
    for (tag = trim(tag); !tag.empty(); tag = trim(tag)) {
        if (tag.front() == '/') {
            tag.remove_prefix(1);
            continue;
        }
        auto end = tag.find_first_of(" =\t\r\n/");
        auto key = lower(tag.substr(0, end));
        if (key.empty())
            break;
        if (end == tag.npos) {
            result.emplace(std::move(key), std::string_view{});
            break;
        }
        tag = trim(tag.substr(end));
        if (tag.empty() || tag.front() != '=') {
            result.emplace(std::move(key), std::string_view{});
            continue;
        }
        tag = trim(tag.substr(1));
        if (tag.empty()) {
            result.emplace(std::move(key), std::string_view{});
            break;
        }
        char quote = tag.front();
        if (quote == '\'' || quote == '"') {
            tag.remove_prefix(1);
            end = tag.find(quote);
            result.emplace(std::move(key), tag.substr(0, end));
            if (end == tag.npos)
                break;
            tag.remove_prefix(end + 1);
        } else {
            end = tag.find_first_of(" \r\n\t");
            auto val = tag.substr(0, end);
            if (!val.empty() && val.back() == '/')
                val.remove_suffix(1);
            result.emplace(std::move(key), val);
            if (end == tag.npos)
                break;
            tag.remove_prefix(end + 1);
        }
    }
    return result;
}

void apply_font_weight(TextStyle &style, std::string_view v) {
    auto s = lower(unquote(v));
    if (s == "bold" || s == "bolder")
        style.weight = FW_BOLD;
    else if (s == "normal")
        style.weight = FW_NORMAL;
    else if (s == "lighter")
        style.weight = FW_LIGHT;
    else if (int w = parse_int(s, -1); w >= 100 && w <= 1000)
        style.weight = w;
}

void apply_font_style_flags(TextStyle &style, std::string_view v) {
    bool set = true;
    for (char ch : lower(unquote(v))) {
        if (ch == '+')
            set = true;
        else if (ch == '-')
            set = false;
        else if (ch == 'b')
            style.weight = set ? FW_BOLD : FW_NORMAL;
        else if (ch == 'i')
            style.italic = set;
        else if (ch == 'u')
            style.underline = set;
        else if (ch == 's')
            style.strike = set;
        else if (ch == 'o')
            style.overline = set;
    }
}

void style_rules(TextStyle &style, std::string_view css, int dpi) {
    while (!css.empty()) {
        auto end = css.find(';');
        auto rule = css.substr(0, end);
        auto split = rule.find(':');
        if (split != rule.npos) {
            auto key = lower(trim(rule.substr(0, split)));
            auto v = trim(rule.substr(split + 1));
            if (key == "color")
                style.color = parse_color(v, style.color);
            else if (key == "background-color" || key == "background")
                style.bg_color = parse_color(v, style.bg_color);
            else if (key == "font-family") {
                auto first = v.substr(0, v.find(','));
                auto face = unquote(first);
                if (!face.empty())
                    style.face = edk::os::to_wide(face);
            } else if (key == "font-weight")
                apply_font_weight(style, v);
            else if (key == "font-style") {
                auto sv = lower(unquote(v));
                style.italic = (sv == "italic" || sv == "oblique");
            } else if (key == "text-decoration") {
                auto sv = lower(v);
                if (sv.find("none") != sv.npos) {
                    style.underline = style.strike = style.overline = false;
                } else {
                    style.underline = sv.find("underline") != sv.npos;
                    style.strike = sv.find("line-through") != sv.npos;
                    style.overline = sv.find("overline") != sv.npos;
                }
            } else if (key == "font-size")
                style.height = parse_font_size(v, style.height, dpi);
            else if (key == "text-align") {
                if (auto a = parse_halign(v))
                    style.align = *a;
            } else if (key == "vertical-align") {
                if (auto va = parse_valign(v))
                    style.valign = *va;
            } else if (key == "text-transform") {
                auto sv = lower(unquote(v));
                if (sv == "uppercase")
                    style.transform = 1;
                else if (sv == "lowercase")
                    style.transform = 2;
                else if (sv == "capitalize")
                    style.transform = 3;
                else
                    style.transform = 0;
            }
        }
        if (end == css.npos)
            break;
        css.remove_prefix(end + 1);
    }
}

std::wstring decode_entities(const std::wstring &in) {
    std::wstring out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        if (in[i] == L'&') {
            auto semi = in.find(L';', i + 1);
            if (semi != in.npos && semi - i <= 10) {
                auto ent = std::wstring_view(in).substr(i + 1, semi - i - 1);
                if (ent == L"lt") {
                    out.push_back(L'<');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"gt") {
                    out.push_back(L'>');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"amp") {
                    out.push_back(L'&');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"quot") {
                    out.push_back(L'"');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"apos") {
                    out.push_back(L'\'');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"nbsp") {
                    out.push_back(L'\u00a0');
                    i = semi + 1;
                    continue;
                }
                if (ent == L"ensp") {
                    out.push_back(L' ');
                    i = semi + 1;
                    continue;
                }
                if (ent.size() >= 2 && ent[0] == L'#') {
                    unsigned code{};
                    bool ok = false;
                    if (ent.size() >= 3 && (ent[1] == L'x' || ent[1] == L'X')) {
                        ok = true;
                        for (size_t k = 2; k < ent.size(); ++k) {
                            wchar_t c = ent[k];
                            if (c >= L'0' && c <= L'9')
                                code = code * 16 + (c - L'0');
                            else if (c >= L'a' && c <= L'f')
                                code = code * 16 + 10 + (c - L'a');
                            else if (c >= L'A' && c <= L'F')
                                code = code * 16 + 10 + (c - L'A');
                            else {
                                ok = false;
                                break;
                            }
                        }
                    } else {
                        ok = true;
                        for (size_t k = 1; k < ent.size(); ++k) {
                            if (ent[k] >= L'0' && ent[k] <= L'9')
                                code = code * 10 + (ent[k] - L'0');
                            else {
                                ok = false;
                                break;
                            }
                        }
                    }
                    if (ok && code > 0 && code <= 0xFFFF) {
                        out.push_back(wchar_t(code));
                        i = semi + 1;
                        continue;
                    }
                }
            }
        }
        out.push_back(in[i++]);
    }
    return out;
}

void apply_text_transform(std::wstring &s, int transform) {
    if (transform == 1) {
        for (auto &c : s)
            c = std::towupper(c);
    } else if (transform == 2) {
        for (auto &c : s)
            c = std::towlower(c);
    } else if (transform == 3) {
        bool word_start = true;
        for (auto &c : s) {
            if (std::iswspace(c))
                word_start = true;
            else if (word_start) {
                c = std::towupper(c);
                word_start = false;
            }
        }
    }
}

struct ParserContext {
    std::map<std::string, std::string_view> rules;
    std::vector<LinkInfo> &links;
    int dpi{96};
    int default_line_height{14};

    struct Frame {
        std::string tag;
        TextStyle style;
        TextStyle hover_style;
        bool has_hover_style{};
        int link_id{};
    };

    void parse_css(std::string_view css) {
        while (!css.empty()) {
            auto begin = css.find('{');
            if (begin == css.npos)
                break;
            auto end = css.find('}', begin + 1);
            if (end == css.npos)
                break;
            auto sel = lower(trim(css.substr(0, begin)));
            // 去掉选择器中冒号周围的空白，例如 "a : link" -> "a:link"
            std::string normalized;
            normalized.reserve(sel.size());
            for (char ch : sel) {
                if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n')
                    normalized.push_back(ch);
            }
            if (!normalized.empty())
                rules[normalized] = css.substr(begin + 1, end - begin - 1);
            css.remove_prefix(end + 1);
        }
    }

    void apply_tag_css(TextStyle &st, const std::string &name) const {
        if (auto it = rules.find(name); it != rules.end())
            style_rules(st, it->second, dpi);
    }

    // 窥视下一个标签名（不消耗 html）
    static bool peek_tag(std::string_view html, std::string &name, bool &closing) {
        auto s = trim(html);
        if (s.empty() || s.front() != '<')
            return false;
        auto end = s.find('>');
        if (end == s.npos)
            return false;
        auto tok = trim(s.substr(1, end - 1));
        if (tok.empty())
            return false;
        closing = tok.front() == '/';
        if (closing)
            tok = trim(tok.substr(1));
        auto split = tok.find_first_of(" \t\r\n/=");
        name = lower(tok.substr(0, split));
        return true;
    }

    std::shared_ptr<Table> parse_table(std::string_view &html, const std::map<std::string, std::string_view> &ta,
                                       const Frame &parent_frame, int depth) {
        auto table = std::make_shared<Table>();
        table->border = std::max(0, parse_int(ta.contains("border") ? ta.at("border") : "", 0));
        if (ta.contains("bordercolor"))
            table->border_color = parse_color(ta.at("bordercolor"), table->border_color);
        else if (ta.contains("bordercolordark"))
            table->border_color = parse_color(ta.at("bordercolordark"), table->border_color);
        if (ta.contains("bgcolor"))
            table->bg_color = parse_color(ta.at("bgcolor"), CLR_NONE);
        table->cellpadding =
            std::max(0, parse_int(ta.contains("cellpadding") ? ta.at("cellpadding") : "", table->border > 0 ? 3 : 2));
        table->cellspacing =
            std::max(0, parse_int(ta.contains("cellspacing") ? ta.at("cellspacing") : "", 0));
        if (ta.contains("align"))
            if (auto a = parse_halign(ta.at("align")))
                table->align = *a;
        if (ta.contains("valign"))
            if (auto va = parse_valign(ta.at("valign")))
                table->valign = *va;
        if (ta.contains("width"))
            table->width = parse_size_or_percent(ta.at("width"), 0);

        TableRow *current_row{};
        while (!html.empty()) {
            auto lt = html.find('<');
            if (lt == html.npos) {
                html = {};
                break;
            }
            html.remove_prefix(lt);
            if (html.starts_with("<!--")) {
                auto cend = html.find("-->");
                if (cend == html.npos) {
                    html = {};
                    break;
                }
                html.remove_prefix(cend + 3);
                continue;
            }
            auto gt = html.find('>');
            if (gt == html.npos) {
                html = {};
                break;
            }
            auto token = trim(html.substr(1, gt - 1));
            html.remove_prefix(gt + 1);
            if (token.empty())
                continue;
            bool closing = token.front() == '/';
            if (closing)
                token = trim(token.substr(1));
            auto split = token.find_first_of(" \t\r\n/");
            auto name = lower(token.substr(0, split));
            if (closing) {
                if (name == "table")
                    break;
                if (name == "tr")
                    current_row = nullptr;
                continue;
            }
            auto attrs = parse_attributes(split == token.npos ? std::string_view{} : token.substr(split));
            if (name == "tr") {
                table->rows.emplace_back();
                current_row = &table->rows.back();
                if (attrs.contains("align"))
                    current_row->align = parse_halign(attrs["align"]);
                if (attrs.contains("valign"))
                    current_row->valign = parse_valign(attrs["valign"]);
                if (attrs.contains("bgcolor"))
                    current_row->bg_color = parse_color(attrs["bgcolor"], CLR_NONE);
                if (attrs.contains("bordercolor"))
                    current_row->border_color = parse_color(attrs["bordercolor"], CLR_NONE);
                continue;
            }
            if (name == "td" || name == "th") {
                if (!current_row) {
                    table->rows.emplace_back();
                    current_row = &table->rows.back();
                }
                current_row->cells.emplace_back();
                auto &cell = current_row->cells.back();
                cell.colspan = std::max(1, parse_int(attrs.contains("colspan") ? attrs["colspan"] : "", 1));
                cell.rowspan = std::max(1, parse_int(attrs.contains("rowspan") ? attrs["rowspan"] : "", 1));
                if (attrs.contains("align"))
                    cell.align = parse_halign(attrs["align"]);
                else if (name == "th")
                    cell.align = HAlign::Center;
                if (attrs.contains("valign"))
                    cell.valign = parse_valign(attrs["valign"]);
                if (attrs.contains("bgcolor"))
                    cell.bg_color = parse_color(attrs["bgcolor"], CLR_NONE);
                if (attrs.contains("border"))
                    cell.border = std::max(0, parse_int(attrs["border"], table->border));
                if (attrs.contains("bordercolor"))
                    cell.border_color = parse_color(attrs["bordercolor"], CLR_NONE);
                if (attrs.contains("cellpadding"))
                    cell.padding = std::max(0, parse_int(attrs["cellpadding"], table->cellpadding));
                if (attrs.contains("width"))
                    cell.width = parse_size_or_percent(attrs["width"], 0);
                if (attrs.contains("height"))
                    cell.height = std::max(0, parse_int(attrs["height"], 0));

                Frame cell_frame = parent_frame;
                cell_frame.tag.clear();
                cell_frame.style.align = cell.align.value_or(current_row->align.value_or(HAlign::Left));
                if (name == "th")
                    cell_frame.style.weight = FW_BOLD;
                cell.content.default_line_height = default_line_height;
                parse_block(html, cell.content.parts, cell_frame, true, depth + 1);
            }
        }
        return table;
    }

    void parse_block(std::string_view &html, std::vector<Part> &out, const Frame &base_frame, bool in_cell,
                     int depth) {
        if (depth > 16)
            return;
        std::vector<Frame> stack{base_frame};
        auto emit_break = [&](int repeat = 1) {
            Part p;
            p.kind = Part::Kind::LineBreak;
            p.style = stack.back().style;
            p.repeat = std::max(1, repeat);
            out.push_back(std::move(p));
        };

        while (!html.empty()) {
            if (html.starts_with("<!--")) {
                auto end = html.find("-->");
                if (end == html.npos) {
                    html = {};
                    break;
                }
                html.remove_prefix(end + 3);
                continue;
            }
            if (html.front() != '<') {
                auto end = html.find('<');
                auto value = html.substr(0, end);
                html.remove_prefix(value.size());
                auto wide = decode_entities(edk::os::to_wide(value));
                // 按 \r\n / \n 拆分为显式换行（SimpleHTML 中换行符直接换行）。
                size_t start = 0;
                while (start <= wide.size()) {
                    auto nl = wide.find(L'\n', start);
                    auto seg = (nl == wide.npos) ? wide.substr(start) : wide.substr(start, nl - start);
                    if (!seg.empty() && seg.back() == L'\r')
                        seg.pop_back();
                    if (!seg.empty()) {
                        for (auto &c : seg)
                            if (c == L'\r')
                                c = L' ';
                        // 拆开 \t 为制表位
                        size_t tpos = 0;
                        while (tpos < seg.size()) {
                            auto tab = seg.find(L'\t', tpos);
                            auto chunk = (tab == seg.npos) ? seg.substr(tpos) : seg.substr(tpos, tab - tpos);
                            if (!chunk.empty()) {
                                Part p;
                                p.kind = Part::Kind::Text;
                                p.style = stack.back().style;
                                p.hover_style = stack.back().hover_style;
                                p.has_hover_style = stack.back().has_hover_style;
                                p.link_id = stack.back().link_id;
                                apply_text_transform(chunk, p.style.transform);
                                p.text = std::move(chunk);
                                out.push_back(std::move(p));
                            }
                            if (tab == seg.npos)
                                break;
                            Part tp;
                            tp.kind = Part::Kind::Tab;
                            tp.style = stack.back().style;
                            tp.repeat = 1;
                            out.push_back(std::move(tp));
                            tpos = tab + 1;
                        }
                    }
                    if (nl == wide.npos)
                        break;
                    emit_break(1);
                    start = nl + 1;
                }
                continue;
            }

            // 如果在单元格内遇到结束或兄弟单元格/行/表标签，先交还外层表解析器处理。
            if (in_cell) {
                std::string next_name;
                bool next_closing{};
                if (peek_tag(html, next_name, next_closing)) {
                    if (next_closing && (next_name == "td" || next_name == "th")) {
                        auto gt = html.find('>');
                        if (gt != html.npos)
                            html.remove_prefix(gt + 1);
                        return;
                    }
                    if ((next_closing && (next_name == "tr" || next_name == "table")) ||
                        (!next_closing && (next_name == "td" || next_name == "th" || next_name == "tr"))) {
                        return;
                    }
                }
            }

            auto end = html.find('>');
            if (end == html.npos) {
                html = {};
                break;
            }
            auto raw_token = trim(html.substr(1, end - 1));
            html.remove_prefix(end + 1);
            if (raw_token.empty())
                continue;

            bool closing = raw_token.front() == '/';
            auto token = closing ? trim(raw_token.substr(1)) : raw_token;
            auto split = token.find_first_of(" \t\r\n/=");
            auto name = lower(token.substr(0, split));

            if (closing) {
                for (size_t i = stack.size(); i > 1; --i) {
                    if (stack[i - 1].tag == name) {
                        stack.resize(i - 1);
                        break;
                    }
                }
                if (name == "p" || name == "div" || name == "pre" ||
                    (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6')) {
                    if (!out.empty() && out.back().kind != Part::Kind::LineBreak)
                        emit_break(1);
                }
                continue;
            }

            // 处理 <br="2"> / <t="2"> 这类标签名后紧跟 = 的简写。
            std::string_view inline_val;
            std::string_view attr_slice;
            if (split != token.npos) {
                if (token[split] == '=') {
                    inline_val = unquote(token.substr(split + 1));
                } else {
                    attr_slice = token.substr(split);
                }
            }
            auto a = parse_attributes(attr_slice);

            if (name == "br") {
                int count = std::clamp(parse_int(inline_val, 1), 1, 32);
                emit_break(count);
                continue;
            }
            if (name == "t") {
                Part p;
                p.kind = Part::Kind::Tab;
                p.style = stack.back().style;
                p.repeat = std::clamp(parse_int(inline_val, 1), 1, 16);
                out.push_back(std::move(p));
                continue;
            }
            if (name == "hr") {
                Part p;
                p.kind = Part::Kind::Hr;
                p.style = stack.back().style;
                p.hr_color = a.contains("color") ? parse_color(a["color"], RGB(128, 128, 128)) : RGB(128, 128, 128);
                p.hr_size = std::clamp(parse_int(a.contains("size") ? a["size"] : "", 1), 1, 32);
                p.hr_width = a.contains("width") ? parse_size_or_percent(a["width"], -100) : -100;
                if (a.contains("align"))
                    if (auto ha = parse_halign(a["align"]))
                        p.style.align = *ha;
                out.push_back(std::move(p));
                continue;
            }
            if (name == "table") {
                auto tbl = parse_table(html, a, stack.back(), depth + 1);
                Part p;
                p.kind = Part::Kind::Table;
                p.style = stack.back().style;
                p.style.align = tbl->align;
                p.table = std::move(tbl);
                out.push_back(std::move(p));
                continue;
            }
            if (name == "image" || name == "ilst" || name == "img" || name == "icon" || name == "pic" ||
                name == "bmp") {
                Part p;
                p.kind = Part::Kind::Image;
                p.style = stack.back().style;
                p.hover_style = stack.back().hover_style;
                p.has_hover_style = stack.back().has_hover_style;
                p.link_id = stack.back().link_id;
                p.icon = (name == "icon") || a.contains("icon");
                std::string_view src;
                if (a.contains("index"))
                    src = a["index"];
                else if (a.contains("src"))
                    src = a["src"];
                else if (a.contains("file"))
                    src = a["file"];
                else if (p.icon && a.contains("icon"))
                    src = a["icon"];
                else if (a.contains("pic"))
                    src = a["pic"];
                src = unquote(src);
                p.image = parse_int(src, -1);
                if (p.image < 0 && !src.empty())
                    p.image_path = edk::os::to_wide(src);
                if (a.contains("cx"))
                    p.width = parse_size_or_percent(a["cx"], 0);
                if (a.contains("cy"))
                    p.height = parse_size_or_percent(a["cy"], 0);
                if (a.contains("width"))
                    p.width = parse_size_or_percent(a["width"], p.width);
                if (a.contains("height"))
                    p.height = parse_size_or_percent(a["height"], p.height);
                if (a.contains("mask"))
                    p.mask_color = a["mask"].empty() ? RGB(255, 0, 255) : parse_color(a["mask"], RGB(255, 0, 255));
                if (a.contains("style"))
                    p.effects = parse_image_effects(a["style"]);
                if (a.contains("hotstyle")) {
                    p.has_hot_effects = true;
                    p.hot_effects = parse_image_effects(a["hotstyle"]);
                }
                out.push_back(std::move(p));
                continue;
            }

            if ((name == "p" || name == "div" || name == "pre" ||
                 (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6')) &&
                !out.empty() && out.back().kind != Part::Kind::LineBreak) {
                emit_break(1);
            }

            // 若遇到嵌套 <a>（如例程中笔误 "<a><image ...><a>"），先关闭前一个 <a>。
            if (name == "a") {
                for (size_t i = stack.size(); i > 1; --i) {
                    if (stack[i - 1].tag == "a") {
                        stack.resize(i - 1);
                        break;
                    }
                }
            }

            Frame f = stack.back();
            f.tag = name;
            if (name == "b" || name == "strong")
                f.style.weight = FW_BOLD;
            else if (name == "i" || name == "em")
                f.style.italic = true;
            else if (name == "u")
                f.style.underline = true;
            else if (name == "s" || name == "strike")
                f.style.strike = true;
            else if (name == "sub")
                f.style.valign = VAlign::Sub;
            else if (name == "sup")
                f.style.valign = VAlign::Sup;
            else if (name == "left")
                f.style.align = HAlign::Left;
            else if (name == "center")
                f.style.align = HAlign::Center;
            else if (name == "right")
                f.style.align = HAlign::Right;
            else if (name == "top")
                f.style.valign = VAlign::Top;
            else if (name == "middle" || name == "vcenter")
                f.style.valign = VAlign::Middle;
            else if (name == "bottom")
                f.style.valign = VAlign::Bottom;
            else if (name == "baseline")
                f.style.valign = VAlign::Baseline;

            apply_tag_css(f.style, name);

            if (name == "a") {
                std::string event_val =
                    a.contains("event") ? std::string(unquote(a["event"]))
                                        : (a.contains("msg") ? std::string(unquote(a["msg"])) : std::string{});
                std::string href_val = a.contains("href") ? std::string(unquote(a["href"])) : std::string{};
                int id = int(links.size()) + 1;
                links.push_back(LinkInfo{id, std::move(event_val), std::move(href_val), true});
                f.link_id = id;
                const bool has_target = !links.back().url.empty() || !links.back().event.empty();
                if (has_target) {
                    f.style.color = RGB(0, 0, 255);
                    f.style.underline = false;
                    apply_tag_css(f.style, "a:link");
                    f.hover_style = f.style;
                    f.hover_style.underline = true;
                    apply_tag_css(f.hover_style, "a:hover");
                    f.has_hover_style = true;
                }
            }

            if (a.contains("class")) {
                auto cls = "." + lower(unquote(a["class"]));
                apply_tag_css(f.style, cls);
            }
            if (name == "font") {
                if (a.contains("color"))
                    f.style.color = parse_color(a["color"], f.style.color);
                if (a.contains("face")) {
                    auto face = unquote(a["face"]);
                    if (!face.empty())
                        f.style.face = edk::os::to_wide(face);
                }
                if (a.contains("size"))
                    f.style.height = parse_font_size(unquote(a["size"]), f.style.height, dpi);
                if (a.contains("style"))
                    apply_font_style_flags(f.style, a["style"]);
                if (a.contains("bkgnd"))
                    f.style.bg_color = parse_color(a["bkgnd"], f.style.bg_color);
                if (a.contains("weight"))
                    apply_font_weight(f.style, a["weight"]);
            } else {
                if (a.contains("color"))
                    f.style.color = parse_color(a["color"], f.style.color);
                if (a.contains("size"))
                    f.style.height = parse_font_size(unquote(a["size"]), f.style.height, dpi);
                if (a.contains("align"))
                    if (auto ha = parse_halign(a["align"]))
                        f.style.align = *ha;
                if (a.contains("valign"))
                    if (auto va = parse_valign(a["valign"]))
                        f.style.valign = *va;
                if (a.contains("style"))
                    style_rules(f.style, unquote(a["style"]), dpi);
            }
            stack.push_back(std::move(f));
        }
    }
};

constexpr std::string_view default_css =
    "body {font-size: 10pt; color:black; font-family:Verdana}"
    "p {font-size: 10pt; color:black; font-family:Verdana; font-weight:bold}"
    "h1 {font-size: 14pt; color:black; font-family:Verdana; font-weight:bold}"
    "h2 {font-size: 13pt; color:#ff9900; font-family:Verdana; font-weight:bold}"
    "h3 {font-size: 12pt; color:#ff9900; font-family:Arial; font-weight:bold}"
    "h4 {font-size: 10pt; color:black; font-family:Verdana; font-weight:bold}"
    "h5 {font-size: 9pt; color:#ff9900; font-family:Verdana; font-weight:bold}"
    "h6 {font-size: 65%; color:#626262; font-family:Verdana; font-weight:normal}"
    "pre {font-size: 9pt; font-family:\"Courier\"; background-color:#fbedbb}"
    "code {color:#990000; font-family:Arial}"
    "a:link {text-decoration:none; color:blue}"
    "a:hover {text-decoration:underline; color:blue}"
    "sub {font-size:65%; vertical-align:bottom}"
    "sup {font-size:65%; vertical-align:top}"
    "big {font-size:125%}"
    "small {font-size:75%}";

} // namespace

void Document::parse(std::string_view html, std::string_view css) {
    parts.clear();
    links.clear();
    hit_regions.clear();

    ParserContext ctx{{}, links, logical_dpi(), 14};
    ctx.parse_css(default_css);
    if (!css.empty())
        ctx.parse_css(css);

    ParserContext::Frame base{};
    ctx.apply_tag_css(base.style, "body");
    default_line_height = std::max(base.style.height, 12);
    ctx.default_line_height = default_line_height;

    std::string_view cursor = html;
    ctx.parse_block(cursor, parts, base, false, 0);
}

int Document::hit_link_id(POINT pt) const {
    for (auto it = hit_regions.rbegin(); it != hit_regions.rend(); ++it) {
        if (PtInRect(&it->rect, pt))
            return it->link_id;
    }
    return 0;
}

const LinkInfo *Document::link_by_id(int id) const {
    if (id <= 0 || size_t(id) > links.size())
        return nullptr;
    return &links[size_t(id - 1)];
}

const LinkInfo *Document::link_at(POINT pt) const {
    return link_by_id(hit_link_id(pt));
}

} // namespace iext5
