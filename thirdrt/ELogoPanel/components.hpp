#pragma once

#include "library.hpp"

#include <type_traits>

namespace support_components {

enum class LogoCommand {
    drawmode = 0,
    forward = 1,
    back = 2,
    left = 3,
    right = 4,
    pendown = 5,
    penup = 6,
    clearscreen = 7,
    home = 8,
    penerase = 9,
    fill = 10,
    setheading = 11,
    setx = 12,
    sety = 13,
    setxy = 14,
    ellipse = 15,
    ellipsesolid = 16,
    rectangle = 17,
    rectanglesolid = 18,
    circle = 19,
    circlesolid = 20,
    showturtle = 21,
    hideturtle = 22,
    xcor = 23,
    ycor = 24,
    getxy = 25,
    heading = 26,
    towards = 27,
    setturtle = 28,
    setturtle2 = 29,
    turtle = 30,
    turtles = 31,
    label = 32,
    setfont = 33,
    getfont = 34,
    loadpic = 35,
    getturtleshown = 36,
    get_color = 37,
};
void execute_logo(LogoCommand command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;

template <LogoCommand Command>
void EDK_CDECL logo_command(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    execute_logo(Command, result, argc, args);
}


// 组件 0「Logo对象」
struct Type0 {
    static abi::hunit_t EDK_WINAPI ELogoPanel_logo_CreateUnit(
        abi::byte_t* propertyData, std::int32_t propertySize,
        abi::dword_t style, abi::handle_t parent, std::uint32_t id, abi::handle_t menu,
        std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
        abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t designMode);

    static_assert(std::is_same_v<decltype(&ELogoPanel_logo_CreateUnit), abi::pfn_create_unit_t>);

    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interfaceId);
};

} // namespace support_components
