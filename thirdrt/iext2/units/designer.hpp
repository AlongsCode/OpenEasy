#pragma once
#include "controls.hpp"
namespace iext2 {
constexpr auto is_default_button = static_cast<abi::InterfaceId>(10);
abi::bool_t EDK_WINAPI default_button(abi::hunit_t);
abi::bool_t EDK_WINAPI editor_wants_key(abi::hunit_t, abi::word_t);
abi::notify_ret_t EDK_WINAPI ip_notify(abi::NotifyUnit, abi::notify_param_t, abi::notify_param_t);
abi::bool_t EDK_WINAPI choose_picture(abi::hunit_t, int, abi::bool_t *, void *);
} // namespace iext2
