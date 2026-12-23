// types/counter.cpp — 定义自定义对象类 + 构造/复制/析构 + 递增方法
#include "../common.hpp"

EDK_DEFINE_CLASS(modlib, TYPE_COUNTER, /*ctor,copy,dtor=*/5, 6, 7,
    counter, Counter, "计数器", "跨文件自动收集成员方法的 C++ 对象示例");

std::int32_t counter_inc(edk::self<Counter> me, std::optional<std::int32_t> step) {
    me->value += step.value_or(1);
    return me->value;
}

EDK_DEFINE_METHOD(modlib, /*id=*/8, TYPE_COUNTER, counter_inc, "递增", "增加步长并返回新值",
    edk::arg("步长", "省略默认加 1"));
