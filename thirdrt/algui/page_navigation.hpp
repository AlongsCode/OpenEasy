#pragma once

#include "algui_internal.hpp"

#include <yyjson.h>

#include <string_view>

namespace algui_lib::detail {

bool read_page_configs(yyjson_val* node, bool page, PageConfigs& configs);
bool install_pages(Session& s, alg_window win, alg_decl_doc* doc, const char* owner,
                   const PageConfigs& configs, PageHost* parent = nullptr, PageInstance* container = nullptr);
void remember_event_host(Session& session, alg_widget host);
void release_pages(Session& s, alg_window window = 0);
bool allow_page_close(Session& s, alg_window win);
alg_widget page_widget(Session& s, std::string_view name, const char* key);
bool bind_design_components(Session& s, const DesignedWindow& design, alg_decl_doc* doc,
                            WidgetSlots& slots, alg_widget host = 0);

} // namespace algui_lib::detail
