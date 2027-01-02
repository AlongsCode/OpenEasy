#pragma once

#include "algui_internal.hpp"

#include <vector>

namespace algui_lib::detail {

void reset_desktop_ext_runtime();
void release_children(Session& session);
void ALG_CALL design_main_closed(alg_window window, void* user);
alg_widget session_widget(Session* session, const char* id);

#ifndef __E_STATIC_LIB
void append_desktop_ext_object_types(std::vector<abi::lib_data_type_info>& out);
#endif

} // namespace algui_lib::detail
