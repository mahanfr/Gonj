#ifndef HIVE_COMPAT_HEAP_H
#define HIVE_COMPAT_HEAP_H
#include "../gonj.h"

#define MEM_Malloc(n) malloc(n)
#define MEM_Free(p)   free(p)

#endif
