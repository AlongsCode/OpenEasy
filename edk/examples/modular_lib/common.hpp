#pragma once
#include "../../include/edk.hpp"

// 库名标识 & 共享分类/类型号约定（新增命令完全不需要改此文件！）
#define MODLIB_STEM modlib

enum : std::int16_t {
    CAT_MATH = 1,
    CAT_TEXT = 2,
};

enum : std::int32_t {
    TYPE_COUNTER = 0,
    TYPE_LOG_LVL = 1,
};

struct Counter {
    std::int32_t value = 0;
};
