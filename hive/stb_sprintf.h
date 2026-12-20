#ifndef HIVE_COMPAT_STB_SPRINTF_H
#define HIVE_COMPAT_STB_SPRINTF_H
#include "gonj.h"

#define stbsp_snprintf(buf, cap, ...) gonj_snprintf((buf), (size_t)(cap), __VA_ARGS__)

#endif
