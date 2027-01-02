#pragma once

#include "ide_app.hpp"

#include <cstdint>

namespace easycore_ide::dialogs_ide_detail {

// 读取数字框的真实数值：优先解析内嵌编辑框文本（用户直接键入后未失焦也能拿到），否则回退控件内部值。
int32_t dialog_number_value(alg_widget w);

} // namespace easycore_ide::dialogs_ide_detail
