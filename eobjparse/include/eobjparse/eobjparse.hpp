#pragma once

// 跨平台易语言 .e / .ec 全段解析前端库（eobjparse）总头文件。

#include "edk/form_layout.hpp"
#include "edk/ids.hpp"

#include "eobjparse/types.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/binary_io.hpp"

#include "eobjparse/archive/records.hpp"
#include "eobjparse/archive/format.hpp"
#include "eobjparse/archive/reader.hpp"
#include "eobjparse/archive/writer.hpp"
#include "eobjparse/archive/loader.hpp"

#include "eobjparse/crypto/md5.hpp"
#include "eobjparse/crypto/wtle.hpp"

#include "eobjparse/program/handler_blocks.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/form_serializer.hpp"

#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/edit_info.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/aux_info1.hpp"
#include "eobjparse/sections/aux_info2.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/package_info.hpp"
#include "eobjparse/sections/edit_filter.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include "eobjparse/project.hpp"
