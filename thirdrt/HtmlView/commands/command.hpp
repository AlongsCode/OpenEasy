#pragma once

#include "../units/viewer.hpp"
#include "arguments.hpp"

#define HTMLVIEW_COMMAND(INDEX, SYMBOL) \
    EDK_DEFINE_NAMED_RAW_CMD(HtmlView, INDEX, SYMBOL, ::htmlview::run_command<implement>, command)
