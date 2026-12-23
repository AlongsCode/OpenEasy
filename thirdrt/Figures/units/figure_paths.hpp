#pragma once

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <span>
#include <vector>

namespace figure_paths {
using Words = std::vector<std::uint16_t>;
constexpr int edge = 8191;
constexpr std::array<int,26> operands{0,4,5,2,2,6,6,5,5,4,9,5,5,2,6,6,6,6,9,9,9,1,7,2,2,5};

inline bool decode(edk::bytes_view bytes, Words& out) {
    if (bytes.empty() || bytes.size() % 2 || bytes.size() > 65534) return false;
    Words candidate(bytes.size() / 2);
    std::memcpy(candidate.data(),bytes.data(),bytes.size());
    for (std::size_t i=0; i<candidate.size();) {
        const auto op=candidate[i++];
        if (op >= operands.size() || static_cast<std::size_t>(operands[op]) > candidate.size()-i) return false;
        i += operands[op];
    }
    out = std::move(candidate);
    return true;
}

inline Words polygon(std::initializer_list<POINT> points, bool closed = true) {
    Words out;
    POINT first{};
    bool start = true;
    for (const auto& p : points) {
        if (start) first=p;
        out.insert(out.end(),{static_cast<std::uint16_t>(start ? 3 : 4),
                              static_cast<std::uint16_t>(p.x),static_cast<std::uint16_t>(p.y)});
        start=false;
    }
    if (closed && !start) out.insert(out.end(),{4,static_cast<std::uint16_t>(first.x),static_cast<std::uint16_t>(first.y)});
    return out;
}

inline Words radial(int vertices, double inset = 1) {
    Words out;
    const auto first = static_cast<std::uint16_t>(edge/2);
    for (int i=0; i<vertices; ++i) {
        const double angle=2*std::numbers::pi*i/vertices;
        const double radius=(i%2 ? inset : 1) * edge/2;
        const auto x=static_cast<std::uint16_t>(std::lround(edge/2.0+std::sin(angle)*radius));
        const auto y=static_cast<std::uint16_t>(std::lround(edge/2.0-std::cos(angle)*radius));
        out.insert(out.end(),{static_cast<std::uint16_t>(i ? 4 : 3), x, y});
    }
    out.insert(out.end(),{4,static_cast<std::uint16_t>(first+1),0});
    return out;
}

inline Words connector(int type) {
    const LONG h=edge/2, q=edge/4;
    if (type <= 86) {
        const bool vertical=type>=84;
        const POINT start=vertical?POINT{h,0}:POINT{0,h};
        const POINT end=vertical?POINT{h,edge}:POINT{edge,h};
        auto route=polygon({start,end},false);
        const auto arrow=[&](bool at_start) {
            const POINT tip=at_start?start:end;
            const LONG d=at_start?q:-q;
            const auto head=vertical?polygon({{tip.x-q,tip.y+d},tip,{tip.x+q,tip.y+d}},false)
                                    :polygon({{tip.x+d,tip.y-q},tip,{tip.x+d,tip.y+q}},false);
            route.insert(route.end(),head.begin(),head.end());
        };
        if (type==81 || type==83 || type==84 || type==86) arrow(true);
        if (type==82 || type==83 || type==85 || type==86) arrow(false);
        return route;
    }
    const int pattern=(type-87)/4, direction=(type-87)%4;
    const LONG x=direction<2?0:edge,y=(direction%2)==0?0:edge;
    const LONG sx=x? -1:1,sy=y? -1:1;
    const bool vertical=pattern==3 || pattern==5;
    const auto p=[&](LONG u,LONG v) {return vertical?POINT{x+sx*v,y+sy*u}:POINT{x+sx*u,y+sy*v};};
    Words route;
    if (pattern<2) route=polygon({p(edge,edge),p(edge,0),p(0,0)},false);
    else if (pattern<4) route=polygon({p(0,edge),p(edge,edge),p(edge,0),p(0,0)},false);
    else route=polygon({p(edge,edge),p(h,edge),p(h,0),p(0,0)},false);
    if (pattern) {
        auto head=polygon({p(q,q),p(0,0),p(q,0)},false);
        route.insert(route.end(),head.begin(),head.end());
    }
    return route;
}

inline Words builtin(int type) {
    constexpr int n=edge, h=n/2, q=n/4;
    switch (type) {
    case 0: case 1: return {};
    case 2: return {3,0,h,5,q,0,3*q,n,n,h};
    case 4: case 32: return polygon({{q,0},{n,0},{3*q,n},{0,n}});
    case 5: case 38: return polygon({{q,0},{3*q,0},{n,n},{0,n}});
    case 6: case 31: case 48: return polygon({{h,0},{n,h},{h,n},{0,h}});
    case 7: case 30: case 37: case 53: case 58: return {8,0,0,n,n,q};
    case 8: return polygon({{q,0},{3*q,0},{n,q},{n,3*q},{3*q,n},{q,n},{0,3*q},{0,q}});
    case 9: case 16: case 49: return polygon({{h,0},{n,n},{0,n}});
    case 10: return polygon({{0,0},{n,n},{0,n}});
    case 11: case 20: case 21: case 22: case 41: return {7,0,0,n,n,0};
    case 12: return polygon({{q,0},{3*q,0},{n,h},{3*q,n},{q,n},{0,h}});
    case 13: return polygon({{q,0},{3*q,0},{3*q,q},{n,q},{n,3*q},{3*q,3*q},
                             {3*q,n},{q,n},{q,3*q},{0,3*q},{0,q},{q,q}});
    case 14: case 42: case 76: return radial(5);
    case 17: case 18: return polygon({{q,0},{n,0},{n,3*q},{3*q,n},{0,n},{0,q}});
    case 19: case 24: case 43: return polygon({{0,0},{3*q,0},{n,q},{n,n},{0,n}});
    case 23: return polygon({{h,0},{n,0},{3*q,h},{n,h},{q,n},{h,3*q},{0,3*q}});
    case 26: return polygon({{h,h},{n,h},{3*q,n},{q,n},{0,h}});
    case 39: return polygon({{0,q},{n,0},{n,n},{0,n}});
    case 40: return polygon({{0,0},{n,0},{3*q,n},{q,n}});
    case 50: return polygon({{0,0},{n,0},{h,n}});
    case 59: case 60: return radial(18,0.65);
    case 61: return radial(8,0.30);
    case 62: return radial(10,0.42);
    case 63: return radial(16,0.46);
    case 64: return polygon({{0,h},{h,0},{h,q},{n,q},{n,3*q},{h,3*q},{h,n}});
    case 65: case 72: case 74: case 75:
        return polygon({{n,h},{h,0},{h,q},{0,q},{0,3*q},{h,3*q},{h,n}});
    case 66: return polygon({{h,0},{n,h},{3*q,h},{3*q,n},{q,n},{q,h},{0,h}});
    case 67: return polygon({{h,n},{n,h},{3*q,h},{3*q,0},{q,0},{q,h},{0,h}});
    case 68: return polygon({{0,h},{q,0},{q,q},{3*q,q},{3*q,0},{n,h},{3*q,n},{3*q,3*q},{q,3*q},{q,n}});
    case 69: return polygon({{h,0},{n,q},{3*q,q},{3*q,3*q},{n,3*q},{h,n},{0,3*q},{q,3*q},{q,q},{0,q}});
    case 77: return polygon({{0,0},{n,0},{3*q,h},{n,n},{0,n},{q,h}});
    case 78: return polygon({{0,0},{n,n}},false);
    case 79: return polygon({{0,h},{n,h}},false);
    case 80: return polygon({{h,0},{h,n}},false);
    default:
        if (type >= 81 && type <= 110) return connector(type);
        return type <= 110 ? Words{1,0,0,n,n} : Words{};
    }
}

inline void emit(HDC dc, RECT bounds, std::span<const std::uint16_t> words, bool close_lines) {
    const LONG w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
    bool line_path=false;
    const auto close = [&] { if (line_path && close_lines) CloseFigure(dc); };
    for (std::size_t i=0; i<words.size();) {
        const auto op=words[i++];
        if (op >= operands.size() || static_cast<std::size_t>(operands[op]) > words.size()-i || op==0) break;
        const auto x=[&](int j) { return bounds.left+MulDiv(static_cast<std::int16_t>(words[i+j]),w,edge); };
        const auto y=[&](int j) { return bounds.top+MulDiv(static_cast<std::int16_t>(words[i+j]),h,edge); };
        switch (op) {
        case 1: close(); line_path=false; Rectangle(dc,x(0),y(1),x(2)+1,y(3)+1); break;
        case 2: case 8: case 11: case 12: case 25:
            close(); line_path=false;
            RoundRect(dc,x(0),y(1),x(2)+1,y(3)+1,
                      std::abs(x(4)-bounds.left),std::abs(y(4)-bounds.top)); break;
        case 3: case 13: close(); line_path=true; MoveToEx(dc,x(0),y(1),nullptr); break;
        case 4: case 23: case 24: line_path=true; LineTo(dc,x(0),y(1)); break;
        case 5: case 6: {
            line_path=true;
            const POINT curve[]{{x(0),y(1)},{x(2),y(3)},{x(4),y(5)}};
            PolyBezierTo(dc,curve,3);
            break;
        }
        case 7:
            close(); line_path=false;
            Ellipse(dc,x(0),y(1),x(2)+1,y(3)+1); break;
        case 9:
            close(); line_path=true; MoveToEx(dc,x(0),y(1),nullptr); LineTo(dc,x(2),y(3)); break;
        case 10: case 14: case 15: case 22:
            line_path=true; LineTo(dc,x(0),y(1)); LineTo(dc,x(2),y(3)); LineTo(dc,x(4),y(5)); break;
        case 16: case 17: case 18: case 19: case 20: {
            const int start=operands[op]>6?4:2;
            line_path=true;
            if (op==19) Pie(dc,x(0),y(1),x(2),y(3),x(start),y(start+1),x(start+2),y(start+3));
            else if (op==20) Chord(dc,x(0),y(1),x(2),y(3),x(start),y(start+1),x(start+2),y(start+3));
            else ArcTo(dc,x(0),y(1),x(2),y(3),x(start),y(start+1),x(start+2),y(start+3));
            break;
        }
        case 21: close(); line_path=false; break;
        }
        i += operands[op];
    }
    close();
}
} // namespace figure_paths
