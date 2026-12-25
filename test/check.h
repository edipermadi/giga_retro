#pragma once
#include <stdio.h>

static int failures = 0;
#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond);           \
            failures++;                                                         \
        }                                                                       \
    } while (0)
