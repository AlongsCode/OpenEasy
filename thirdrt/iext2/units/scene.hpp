#pragma once
#include "arguments.hpp"
#include "image.hpp"
#include <map>
namespace iext2 {
struct Frame {
    std::shared_ptr<Image> image;
    int index{}, key{-1}, delay{};
};
struct Motion {
    int step{}, interval{}, remaining{}, collision{}, border{};
    bool destroy{};
    ULONGLONG next{}, until{};
};
struct Sprite {
    int id{}, type{}, layer{}, color{}, alpha{}, light{}, trend{0xffffff}, depth{}, flip{}, angle{}, frame{},
        loops{}, delay{}, repeat_delay{};
    int zoom_x{1000}, zoom_y{1000}, iterations{}, frame_delay{};
    bool visible{true}, follow{}, collide{}, destroy_after{};
    double x{}, y{};
    ULONGLONG deadline{}, next_frame{};
    std::string text, extra;
    edk::bytes font, destroy_sound, collision_sound;
    std::vector<Frame> frames;
    Motion movement, rotation;
    std::vector<POINT> route;
    size_t waypoint{};
    int route_repeats{};
    mutable std::shared_ptr<Image> caption_image;
    mutable std::string cached_text;
    mutable edk::bytes cached_font;
    mutable int cached_color{};
    Frame appearance() const;
    RECT bounds() const;
    bool covers(POINT, const RECT &) const;
    void paint(HDC) const;
    void picture(edk::bytes_view, int key, int interval = 0, bool append = false);
    void init(CartoonObject &);
};
struct Canvas {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ original{};
    int width{}, height{};
    POINT cursor{};
    ~Canvas();
    bool resize(HWND, int, int);
};
struct Scene {
    CartoonBox &box;
    Canvas canvas;
    Canvas backbuffer;
    std::map<int, std::shared_ptr<Sprite>> objects;
    int next_id{1}, hover{-1}, pressed{}, keyboard_id{}, key_step{10}, key_interval{10};
    bool avoid{}, turn_on_move{};
    int keys[6]{VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 0, 0};
    ULONGLONG next_key{};
    std::map<int, std::pair<int, ULONGLONG>> watched;
    explicit Scene(CartoonBox &owner) : box(owner) {}
    void changed() const {
        InvalidateRect(box.window, nullptr, FALSE);
    }
    std::shared_ptr<Sprite> find(int id) const;
    int add(Sprite);
    void remove(int);
    void clear();
    void background(RECT);
    void paint(HDC, int background = default_color);
    void present(HDC, const RECT &);
    edk::bytes capture(int, int, int, int, int);
    int hit(POINT) const;
    int overlap(const Sprite &, int, int, std::optional<std::string_view>, bool) const;
    int border(RECT) const;
    bool move(Sprite &, double, double, bool);
    bool forward(Sprite &, int);
    void tick();
    void merge(Sprite &, const Sprite &, int, int);
    edk::bytes layout();
    bool restore(edk::bytes_view);
};
void set_route(Sprite &, edk::array_view<int>, int);
bool intersects(const Sprite &, RECT, const Sprite *, RECT);
struct Draw {
    Scene &scene;
    HDC dc;
    int saved;
    HPEN pen{};
    HBRUSH brush{};
    explicit Draw(Scene &);
    ~Draw();
};
std::wstring display(const abi::mdata_inf &);
SIZE write_text(Scene &, std::wstring_view, int, int, bool, bool);
} // namespace iext2
