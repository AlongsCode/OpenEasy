#include "html.hpp"
#include <windowsx.h>
#include <shellapi.h>
#include <filesystem>
#include <charconv>
#pragma comment(lib, "msimg32")
#pragma comment(lib, "shell32")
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
int number(std::string_view text, int otherwise) {
    int result{};
    return !text.empty() && std::from_chars(text.data(), text.data() + text.size(), result).ec == std::errc{}
               ? result
               : otherwise;
}
COLORREF color(std::string_view text, COLORREF otherwise) {
    auto s = lower(trim(text));
    static const std::map<std::string_view, COLORREF> names{
        {"black", RGB(0, 0, 0)},      {"blue", RGB(0, 0, 255)},      {"red", RGB(255, 0, 0)},
        {"green", RGB(0, 128, 0)},    {"white", RGB(255, 255, 255)}, {"navy", RGB(0, 0, 128)},
        {"yellow", RGB(255, 255, 0)}, {"gray", RGB(128, 128, 128)},  {"purple", RGB(128, 0, 128)}};
    if (auto i = names.find(s); i != names.end())
        return i->second;
    if (s.size() == 7 && s.front() == '#') {
        unsigned rgb{};
        if (std::from_chars(s.data() + 1, s.data() + 7, rgb, 16).ec == std::errc{})
            return RGB(rgb >> 16, rgb >> 8, rgb);
    }
    return otherwise;
}
std::map<std::string, std::string_view> attributes(std::string_view tag) {
    std::map<std::string, std::string_view> result;
    for (tag = trim(tag); !tag.empty(); tag = trim(tag)) {
        auto end = tag.find_first_of(" =\t\r\n");
        auto key = lower(tag.substr(0, end));
        if (end == tag.npos)
            break;
        tag = trim(tag.substr(end));
        if (tag.empty() || tag.front() != '=')
            continue;
        tag = trim(tag.substr(1));
        if (tag.empty())
            break;
        char quote = tag.front();
        if (quote == '\'' || quote == '"') {
            tag.remove_prefix(1);
            end = tag.find(quote);
        } else
            end = tag.find_first_of(" \r\n\t");
        result.emplace(std::move(key), tag.substr(0, end));
        if (end == tag.npos)
            break;
        tag.remove_prefix(end + 1);
    }
    return result;
}
void style_rules(TextStyle &style, std::string_view css) {
    while (!css.empty()) {
        auto end = css.find(';');
        auto rule = css.substr(0, end);
        auto split = rule.find(':');
        if (split != rule.npos) {
            auto key = lower(trim(rule.substr(0, split)));
            auto v = trim(rule.substr(split + 1));
            if (key == "color")
                style.color = color(v, style.color);
            else if (key == "font-weight")
                style.bold = v == "bold" || number(v, 0) >= 600;
            else if (key == "font-style")
                style.italic = v == "italic";
            else if (key == "text-decoration") {
                style.underline = v.find("underline") != v.npos;
                style.strike = v.find("line-through") != v.npos;
            } else if (key == "font-size") {
                int size = std::clamp(number(v, style.height), 1, 1000);
                style.height = std::clamp(v.ends_with('%')    ? style.height * size / 100
                                          : v.ends_with("pt") ? size * 4 / 3
                                                              : size,
                                          6, 96);
            }
        }
        if (end == css.npos)
            break;
        css.remove_prefix(end + 1);
    }
}
std::wstring entities(std::wstring text) {
    constexpr std::pair<std::wstring_view, std::wstring_view> values[] = {
        {L"&lt;", L"<"}, {L"&gt;", L">"}, {L"&quot;", L"\""}, {L"&nbsp;", L"\u00a0"}, {L"&amp;", L"&"}};
    for (auto [from, to] : values)
        for (size_t i = 0; (i = text.find(from, i)) != text.npos; i += to.size())
            text.replace(i, from.size(), to);
    return text;
}
} // namespace
void Document::parse(std::string_view html, std::string_view css) {
    parts.clear();
    std::map<std::string, std::string_view> rules;
    while (!css.empty()) {
        auto begin = css.find('{');
        if (begin == css.npos)
            break;
        auto end = css.find('}', begin + 1);
        if (end == css.npos)
            break;
        rules.emplace(lower(trim(css.substr(0, begin))), css.substr(begin + 1, end - begin - 1));
        css.remove_prefix(end + 1);
    }
    Part base;
    if (auto it = rules.find("body"); it != rules.end())
        style_rules(base.style, it->second);
    struct Context {
        std::string tag;
        Part part;
    };
    std::vector<Context> stack{{"", base}};
    auto newline = [&] {
        Part p;
        p.line_break = true;
        parts.push_back(std::move(p));
    };
    while (!html.empty()) {
        if (html.starts_with("<!--")) {
            auto end = html.find("-->");
            if (end == html.npos)
                break;
            html.remove_prefix(end + 3);
            continue;
        }
        if (html.front() != '<') {
            auto end = html.find('<');
            auto value = html.substr(0, end);
            html.remove_prefix(value.size());
            auto p = stack.back().part;
            p.text = entities(edk::os::to_wide(value));
            for (auto &c : p.text)
                if (c == L'\r' || c == L'\n' || c == L'\t')
                    c = L' ';
            if (!p.text.empty())
                parts.push_back(std::move(p));
            continue;
        }
        auto end = html.find('>');
        if (end == html.npos)
            break;
        auto token = trim(html.substr(1, end - 1));
        html.remove_prefix(end + 1);
        if (token.empty())
            continue;
        bool closing = token.front() == '/';
        if (closing)
            token = trim(token.substr(1));
        auto split = token.find_first_of(" \t\r\n/");
        auto name = lower(token.substr(0, split));
        if (closing) {
            for (size_t i = stack.size(); i > 1; --i)
                if (stack[i - 1].tag == name) {
                    stack.resize(i - 1);
                    break;
                }
            if (name == "p" || name == "tr")
                newline();
            continue;
        }
        auto a = attributes(split == token.npos ? std::string_view{} : token.substr(split));
        if (name == "br" || name == "hr") {
            newline();
            continue;
        }
        auto p = stack.back().part;
        if (name == "img" || name == "icon" || name == "pic") {
            p.icon = name == "icon" || a.contains("icon");
            auto src = a.contains("src")     ? a["src"]
                       : a.contains("index") ? a["index"]
                       : p.icon              ? a["icon"]
                                             : a["pic"];
            p.image = number(src, -1);
            if (p.image < 0)
                p.image_path = edk::os::to_wide(src);
            parts.push_back(std::move(p));
            continue;
        }
        if (name == "p" && !parts.empty() && !parts.back().line_break)
            newline();
        if (name == "b" || name == "strong")
            p.style.bold = true;
        if (name == "i" || name == "em")
            p.style.italic = true;
        if (name == "u")
            p.style.underline = true;
        if (name == "s" || name == "strike")
            p.style.strike = true;
        if (name == "small")
            p.style.height = p.style.height * 3 / 4;
        if (name == "big")
            p.style.height = p.style.height * 5 / 4;
        if (name == "a") {
            p.event = a["event"];
            p.url = a["href"];
            p.style.underline = true;
            p.style.color = RGB(0, 0, 192);
        }
        if (auto rule = rules.find(name); rule != rules.end())
            style_rules(p.style, rule->second);
        if (auto rule = rules.find("." + lower(a["class"])); rule != rules.end())
            style_rules(p.style, rule->second);
        if (a.contains("color"))
            p.style.color = color(a["color"], p.style.color);
        if (a.contains("size"))
            p.style.height = std::clamp(number(a["size"], p.style.height), 6, 96);
        style_rules(p.style, a["style"]);
        stack.push_back({std::move(name), std::move(p)});
    }
}
} // namespace iext5
