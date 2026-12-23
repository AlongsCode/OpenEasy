// types/counter_ext.cpp — 独立新文件给 `计数器` 追加成员方法，完全不改 counter.cpp 或 library.cpp！
#include "../common.hpp"

std::int32_t counter_get(edk::self<Counter> me) {
    return me->value;
}

EDK_DEFINE_METHOD(modlib, /*id=*/9, TYPE_COUNTER, counter_get, "取值", "读取计数器当前值");
