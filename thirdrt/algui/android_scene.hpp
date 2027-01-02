#pragma once

#ifdef __ANDROID__

#include "algui_internal.hpp"
#include "scene.h"

namespace algui_lib::detail {

extern thread_local alg_mobile_scene* creating;
bool attach_android_scene(alg_mobile_scene& scene, Session& session);

} // namespace algui_lib::detail

#endif
